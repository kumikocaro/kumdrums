#include "DrumVoice.h"

#include <cmath>

namespace kumdrums
{

bool DrumVoice::start (DiskStreamer& streamer, const StartParams& p) noexcept
{
    kill();

    if (p.kit == nullptr || p.kit->samples == nullptr
        || ! juce::isPositiveAndBelow (p.instrument, (int) p.kit->instruments.size()))
        return false;

    const auto& inst = p.kit->instruments[(size_t) p.instrument];

    if (! juce::isPositiveAndBelow (p.zone, (int) inst.zones.size()))
        return false;

    const auto& z = inst.zones[(size_t) p.zone];

    if (! juce::isPositiveAndBelow (p.variant, (int) z.variants.size()))
        return false;

    const auto& variant = z.variants[(size_t) p.variant];

    zone       = &z;
    instrument = p.instrument;
    zoneIndex  = p.zone;
    note       = p.note;
    channel    = p.channel;
    age        = p.age;
    sampleRate = p.sampleRate;
    numSources = numRoutes = 0;
    int scratchUsed = 0;

    for (auto& mic : variant.mics)
    {
        const auto* src = p.kit->samples->get (mic.sourceId);

        if (src == nullptr || ! src->isLoaded() || numRoutes >= maxRoutes)
            continue;

        // One reader per file, shared by every mic that uses it.
        Source* source = nullptr;
        for (int s = 0; s < numSources; ++s)
            if (sources[(size_t) s].sourceId == mic.sourceId)
                source = &sources[(size_t) s];

        if (source == nullptr)
        {
            const int chans = juce::jmin (src->getNumChannels(), ResamplingReader::maxChannels);

            if (numSources >= maxSources || scratchUsed + chans > VoiceScratch::maxChannels)
                continue;

            source = &sources[(size_t) numSources++];
            source->sourceId = mic.sourceId;
            source->scratchChannel = scratchUsed;
            source->reader.start (streamer, *src, z.sampleOffset, p.sampleRate, p.pitchRatio);
            scratchUsed += source->reader.getNumChannels();
        }

        const int available = source->reader.getNumChannels() - mic.sourceChannel;
        if (available <= 0)
            continue;

        const int wanted = mic.numChannels > 0 ? mic.numChannels : juce::jmin (2, available);
        const float gain = p.gain * variant.gain * mic.gain;

        Route r;
        r.scratchChannel = source->scratchChannel + mic.sourceChannel;
        r.bus = mic.bus;
        r.stereo = wanted >= 2 && available >= 2;

        if (r.stereo)
        {
            // Balance
            r.gainL = gain * juce::jmin (1.0f, 1.0f - mic.pan);
            r.gainR = gain * juce::jmin (1.0f, 1.0f + mic.pan);
        }
        else
        {
            // Equal-power pan (-3 dB in the centre)
            const float angle = (mic.pan + 1.0f) * juce::MathConstants<float>::pi * 0.25f;
            r.gainL = gain * std::cos (angle);
            r.gainR = gain * std::sin (angle);
        }

        routes[(size_t) numRoutes++] = r;
    }

    if (numRoutes == 0)
    {
        kill();
        return false;
    }

    active = true;
    releasing = false;
    envelope = 1.0f;
    envelopeStep = 0.0f;
    decayGain = 1.0f;
    decayCoeff = 1.0f;
    holdSamples = 0;

    if (p.decaySeconds > 0.0f && p.sampleRate > 0.0)
    {
        // -60 dB after decaySeconds, starting after a 10 ms hold so the attack keeps its punch
        decayCoeff = (float) std::pow (0.001, 1.0 / ((double) p.decaySeconds * p.sampleRate));
        holdSamples = (int) (0.010 * p.sampleRate);
    }
    return true;
}

void DrumVoice::choke (float fadeMs) noexcept
{
    if (! active)
        return;

    const auto samples = (float) juce::jmax (1.0, (double) fadeMs * 0.001 * sampleRate);
    const float step = envelope / samples;

    if (! releasing || step > envelopeStep)
        envelopeStep = step;

    releasing = true;
}

void DrumVoice::kill() noexcept
{
    for (int s = 0; s < numSources; ++s)
        sources[(size_t) s].reader.stop();

    numSources = numRoutes = 0;
    active = releasing = false;
    zone = nullptr;
    instrument = zoneIndex = note = -1;
}

bool DrumVoice::isChokedBy (int group) const noexcept
{
    if (zone == nullptr || group == 0)
        return false;

    for (auto g : zone->offBy)
        if (g == group)
            return true;

    return false;
}

void DrumVoice::render (const BusOutputs& out, int numSamples, VoiceScratch& scratch) noexcept
{
    int offset = 0;

    while (active && offset < numSamples)
    {
        const int n = juce::jmin (numSamples - offset, VoiceScratch::blockFrames);
        bool anyPlaying = false;

        for (int s = 0; s < numSources; ++s)
        {
            auto& src = sources[(size_t) s];
            float* ptrs[ResamplingReader::maxChannels];

            for (int ch = 0; ch < src.reader.getNumChannels(); ++ch)
                ptrs[ch] = scratch.channels[src.scratchChannel + ch];

            src.reader.read (ptrs, n);
            anyPlaying |= ! src.reader.isFinished();
        }

        // Envelope: 1 while playing, linear ramp to 0 when choked.
        for (int i = 0; i < n; ++i)
        {
            scratch.envelope[i] = envelope * decayGain;
            if (releasing)
                envelope = juce::jmax (0.0f, envelope - envelopeStep);

            if (holdSamples > 0)
                --holdSamples;
            else
                decayGain *= decayCoeff;
        }

        for (int r = 0; r < numRoutes; ++r)
        {
            const auto& route = routes[(size_t) r];
            const auto b = (size_t) route.bus;
            float* L = out.left[b] + offset;
            float* R = out.right[b] + offset;

            // Through the piece's own buffers when the mixer provides them: close mics into its
            // channel strip, overheads / room into its per-piece bus feeds (mute / solo, sends)
            if (juce::isPositiveAndBelow (channel, (int) numChannels))
            {
                const auto c = (size_t) channel;

                if (route.bus == Bus::Direct && out.channelLeft[c] != nullptr)
                {
                    L = out.channelLeft[c] + offset;
                    R = out.channelRight[c] + offset;
                }
                else if (route.bus != Bus::Direct && out.pieceLeft[c][b] != nullptr)
                {
                    L = out.pieceLeft[c][b] + offset;
                    R = out.pieceRight[c][b] + offset;
                }
            }
            const float* inL = scratch.channels[route.scratchChannel];
            const float* inR = route.stereo ? scratch.channels[route.scratchChannel + 1] : inL;

            for (int i = 0; i < n; ++i)
            {
                const float e = scratch.envelope[i];
                L[i] += inL[i] * route.gainL * e;
                R[i] += inR[i] * route.gainR * e;
            }
        }

        offset += n;

        if (! anyPlaying || (releasing && envelope <= 0.0f) || decayGain < 1.0e-4f)
            kill();
    }
}

} // namespace kumdrums
