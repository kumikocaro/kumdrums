// Disk streaming tests: ring correctness under threads, then end-to-end
// playback of real WAV files with sample-exact verification.

#include "Streaming/DiskStreamer.h"
#include "Streaming/SamplePool.h"
#include "Streaming/StreamCursor.h"

#include "TestHarness.h"

#include <random>
#include <thread>

using namespace kumdrums;

/** Deterministic, exactly representable test signal. */
static float expectedSample (int fileIndex, int channel, int64_t frame)
{
    const auto v = (frame * 7 + channel * 1013 + fileIndex * 101) % 65536;
    return (float) v / 65536.0f - 0.5f;
}

//==============================================================================
static void testRingThreaded()
{
    std::printf ("[ring] SPSC under two threads\n");

    StreamRing ring;
    ring.allocate (2, 1000);   // rounds up to 1024
    CHECK (ring.getCapacity() == 1024, "capacity %d", ring.getCapacity());

    constexpr int64_t total = 5'000'000;
    ring.reset (0);

    std::thread producer ([&]
    {
        std::mt19937 rng (1);
        int64_t written = 0;

        while (written < total)
        {
            const int want = (int) std::min<int64_t> (1 + (int) (rng() % 700), total - written);

            if (ring.getFreeSpace() < want)
            {
                std::this_thread::yield();
                continue;
            }

            const auto region = ring.prepareWrite (want);
            int64_t pos = written;

            for (auto span : { region.first, region.second })
                for (int i = 0; i < span.length; ++i, ++pos)
                    for (int ch = 0; ch < 2; ++ch)
                        ring.getChannelStorage (ch)[span.offset + i] = expectedSample (0, ch, pos);

            ring.commitWrite (want);
            written += want;
        }
    });

    std::mt19937 rng (2);
    std::vector<float> a (512), b (512);
    float* dest[2] = { a.data(), b.data() };
    int64_t readTotal = 0, errors = 0;

    while (readTotal < total)
    {
        const int got = ring.read (dest, 2, 1 + (int) (rng() % 512));

        for (int i = 0; i < got; ++i)
            for (int ch = 0; ch < 2; ++ch)
                if (dest[ch][i] != expectedSample (0, ch, readTotal + i))
                    ++errors;

        readTotal += got;
    }

    producer.join();
    CHECK (errors == 0, "%lld mismatched samples", (long long) errors);
    CHECK (ring.getNumReadable() == 0, "ring not drained");
}

//==============================================================================
static juce::File writeTestWav (const juce::File& dir, int fileIndex, int numChannels, int numFrames)
{
    auto file = dir.getChildFile ("sample_" + juce::String (fileIndex) + ".wav");
    file.deleteFile();

    juce::AudioBuffer<float> buffer (numChannels, numFrames);

    for (int ch = 0; ch < numChannels; ++ch)
        for (int i = 0; i < numFrames; ++i)
            buffer.setSample (ch, i, expectedSample (fileIndex, ch, i));

    juce::WavAudioFormat wav;
    std::unique_ptr<juce::OutputStream> stream (file.createOutputStream().release());
    const auto options = juce::AudioFormatWriterOptions {}
                             .withSampleRate (48000.0)
                             .withNumChannels (numChannels)
                             .withBitsPerSample (32)
                             .withSampleFormat (juce::AudioFormatWriterOptions::SampleFormat::floatingPoint);   // bit-exact round trip
    auto writer = wav.createWriterFor (stream, options);

    if (writer == nullptr || ! writer->writeFromAudioSampleBuffer (buffer, 0, numFrames))
        std::printf ("  could not write %s\n", file.getFullPathName().toRawUTF8());

    return file;
}

struct Voice
{
    StreamCursor cursor;
    int fileIndex = -1;
    int64_t frame = 0;
};

static void testEndToEnd (const juce::File& dir)
{
    std::printf ("[e2e] WAV files -> SamplePool -> DiskStreamer -> StreamCursor\n");

    constexpr int preload = 8192;
    constexpr int blockSize = 256;

    // Mix of short (fully resident), long stereo and multichannel files.
    struct Spec { int channels, frames; };
    const std::vector<Spec> specs = {
        { 2, 4000 },   { 2, 8192 },   { 1, 60000 },  { 2, 120000 },
        { 2, 250000 }, { 4, 90000 },  { 2, 33333 },  { 8, 70000 },
        { 2, 180000 }, { 1, 9000 },   { 2, 300000 }, { 2, 150001 },
    };

    SamplePool pool (preload);

    for (int i = 0; i < (int) specs.size(); ++i)
    {
        const int id = pool.add (writeTestWav (dir, i, specs[(size_t) i].channels, specs[(size_t) i].frames));
        CHECK (id == i, "id %d", id);
    }

    CHECK (pool.add (dir.getChildFile ("sample_3.wav")) == 3, "duplicate path not de-duplicated");

    const auto load = pool.loadAll();
    CHECK (load.errors.isEmpty(), "%s", load.errors.joinIntoString ("; ").toRawUTF8());
    CHECK (pool.get (0)->isFullyResident() && ! pool.get (4)->isFullyResident(), "resident flags");

    std::printf ("  pool: %d files, %.1f MB resident\n", pool.size(), (double) pool.getResidentBytes() / (1024.0 * 1024.0));

    StreamerConfig config;
    config.numSlots    = 48;
    config.maxChannels = pool.getMaxChannels();
    config.ringFrames  = 16384;
    config.chunkFrames = 4096;
    config.numThreads  = 2;

    DiskStreamer streamer;
    streamer.prepare (config);

    constexpr int numChannels = 8;
    std::vector<std::vector<float>> scratch (numChannels, std::vector<float> (blockSize));
    float* dest[numChannels];

    for (int ch = 0; ch < numChannels; ++ch)
        dest[ch] = scratch[(size_t) ch].data();

    std::vector<Voice> voices (40);
    int64_t mismatches = 0, finished = 0, started = 0;
    const auto t0 = juce::Time::getMillisecondCounterHiRes();

    // Simulated audio thread: ~5x real time (256 frames @ 48 kHz = 5.3 ms).
    for (int block = 0; block < 3000; ++block)
    {
        if (block % 2 == 0 && block < 2400)
        {
            for (auto& v : voices)
            {
                if (v.cursor.isPlaying())
                    continue;

                v.fileIndex = (int) (started % (int64_t) specs.size());
                v.frame = 0;
                v.cursor.start (streamer, *pool.get (v.fileIndex));
                ++started;
                break;
            }
        }

        for (auto& v : voices)
        {
            if (! v.cursor.isPlaying())
                continue;

            const int srcChans = specs[(size_t) v.fileIndex].channels;
            const int produced = v.cursor.read (dest, numChannels, blockSize);

            for (int ch = 0; ch < numChannels; ++ch)
                for (int i = 0; i < blockSize; ++i)
                {
                    const float expected = (ch < srcChans && i < produced)
                                               ? expectedSample (v.fileIndex, ch, v.frame + i)
                                               : 0.0f;
                    if (dest[ch][i] != expected)
                        ++mismatches;
                }

            v.frame += produced;

            if (! v.cursor.isPlaying())
            {
                ++finished;
                CHECK (v.frame == specs[(size_t) v.fileIndex].frames,
                       "file %d ended at %lld", v.fileIndex, (long long) v.frame);
            }
        }

        juce::Thread::sleep (1);
    }

    for (auto& v : voices)
        v.cursor.stop();

    const auto seconds = (juce::Time::getMillisecondCounterHiRes() - t0) / 1000.0;

    std::printf ("  %lld voices started, %lld finished, %.2f s, %.1f MB streamed\n",
                 (long long) started, (long long) finished, seconds,
                 (double) streamer.getFramesRead() * 4.0 / (1024.0 * 1024.0));
    std::printf ("  underruns %llu, starvations %llu, read errors %llu\n",
                 (unsigned long long) streamer.getUnderrunCount(),
                 (unsigned long long) streamer.getStarvationCount(),
                 (unsigned long long) streamer.getReadErrorCount());

    CHECK (mismatches == 0, "%lld mismatched samples", (long long) mismatches);
    CHECK (streamer.getUnderrunCount() == 0, "underruns");
    CHECK (streamer.getStarvationCount() == 0, "slot starvation");
    CHECK (streamer.getReadErrorCount() == 0, "read errors");
    CHECK (streamer.getNumOpenStreams() == 0, "%d streams leaked", streamer.getNumOpenStreams());
    CHECK (started > config.numSlots, "slots were not recycled (only %lld voices)", (long long) started);

    streamer.release();
}

//==============================================================================
static void testSlotStarvation (const juce::File& dir)
{
    std::printf ("[slots] exhaustion falls back to head-only playback\n");

    SamplePool pool (1024);
    pool.add (writeTestWav (dir, 100, 2, 50000));
    pool.loadAll();

    StreamerConfig config;
    config.numSlots = 2;
    DiskStreamer streamer;
    streamer.prepare (config);

    StreamCursor a, b, c;
    CHECK (a.start (streamer, *pool.get (0)), "first slot");
    CHECK (b.start (streamer, *pool.get (0)), "second slot");
    CHECK (! c.start (streamer, *pool.get (0)), "third should starve");
    CHECK (streamer.getStarvationCount() == 1, "starvation count");

    std::vector<float> l (2048), r (2048);
    float* dest[2] = { l.data(), r.data() };
    CHECK (c.read (dest, 2, 2048) == 1024 && ! c.isPlaying(), "starved cursor plays head only");

    // A closed slot is recycled asynchronously by its disk worker (~1 ms).
    a.stop();
    bool restarted = false;

    for (int i = 0; i < 100 && ! restarted; ++i)
    {
        juce::Thread::sleep (1);
        restarted = c.start (streamer, *pool.get (0));
    }

    CHECK (restarted, "slot reusable after stop");
}

//==============================================================================
static void testMemoryBudget (const juce::File& dir)
{
    std::printf ("[pool] preload shrinks to fit the RAM budget\n");

    // 8 stereo files of 50000 frames + 2 short ones (3000 frames, always whole)
    std::vector<juce::File> files;
    for (int i = 0; i < 8; ++i)
        files.push_back (writeTestWav (dir, 200 + i, 2, 50000));
    for (int i = 0; i < 2; ++i)
        files.push_back (writeTestWav (dir, 210 + i, 2, 3000));

    const size_t shortBytes = 2 * 2 * 3000 * sizeof (float);
    auto headsFor = [&] (int frames) { return 8 * 2 * (size_t) frames * sizeof (float) + shortBytes; };

    // Unlimited: full 32768 frames
    {
        SamplePool pool (32768);
        for (auto& f : files) pool.add (f);
        const auto r = pool.loadAll();
        CHECK (r.preloadFrames == 32768 && pool.getResidentBytes() == headsFor (32768), "unlimited");
    }

    // Budget for exactly 12000-frame heads
    {
        SamplePool pool (32768, headsFor (12000), 4096);
        for (auto& f : files) pool.add (f);
        const auto r = pool.loadAll();
        CHECK (r.preloadFrames == 12000, "preload %d", r.preloadFrames);
        CHECK (pool.getResidentBytes() <= pool.getMemoryBudget(), "within budget");
        CHECK (pool.get (8)->isFullyResident() && ! pool.get (0)->isFullyResident(), "short files stay whole");
        CHECK (! r.budgetExceeded, "not exceeded");
    }

    // Budget too small: clamps to the minimum and reports it
    {
        SamplePool pool (32768, 1000, 4096);
        for (auto& f : files) pool.add (f);
        const auto r = pool.loadAll();
        CHECK (r.preloadFrames == 4096 && r.budgetExceeded && r.numLoaded == 10, "minimum preload %d", r.preloadFrames);
    }

    // Streaming still bit-exact with a reduced head
    {
        SamplePool pool (32768, headsFor (5000), 4096);
        const int id = pool.add (files[0]);
        pool.loadAll();

        StreamerConfig config;
        config.numSlots = 4;
        DiskStreamer streamer;
        streamer.prepare (config);

        StreamCursor cursor;
        cursor.start (streamer, *pool.get (id));
        std::vector<float> l (256), r (256);
        float* dest[2] = { l.data(), r.data() };
        int64_t frame = 0, mismatches = 0;

        while (cursor.isPlaying())
        {
            const int n = cursor.read (dest, 2, 256);
            for (int i = 0; i < n; ++i)
                if (l[(size_t) i] != expectedSample (200, 0, frame + i) || r[(size_t) i] != expectedSample (200, 1, frame + i))
                    ++mismatches;
            frame += n;
            juce::Thread::sleep (1);
        }

        CHECK (frame == 50000 && mismatches == 0 && streamer.getUnderrunCount() == 0,
               "reduced head stream: %lld frames, %lld mismatches, %llu underruns",
               (long long) frame, (long long) mismatches, (unsigned long long) streamer.getUnderrunCount());
    }
}

//==============================================================================
void runStreamingTests (const juce::File& dir)
{
    dir.createDirectory();
    testRingThreaded();
    testEndToEnd (dir);
    testSlotStarvation (dir);
    testMemoryBudget (dir);
}
