#pragma once

#include "DiskStreamer.h"

namespace kumdrums
{

/**
    Audio-thread playhead over one SampleSource.

    Reads the RAM head first, then the slot's ring once the head runs out.
    A DrumVoice owns one cursor per sample file it plays (one for a stereo
    WAV, several for multi-mic kits that store each mic in its own file).

    Realtime-safe: no locks, no allocations.
*/
class StreamCursor
{
public:
    static constexpr int maxChannels = 64;

    StreamCursor() = default;
    ~StreamCursor() { stop(); }

    StreamCursor (const StreamCursor&) = delete;
    StreamCursor& operator= (const StreamCursor&) = delete;

    /** Starts at startFrame (SFZ offset). Returns false if the file needs
        streaming but no slot was free; it then plays the head only (the voice
        manager should steal voices before this happens).
        A startFrame beyond the head has no preloaded audio, so the first
        frames arrive late (silence) until the disk catches up. */
    bool start (DiskStreamer& streamer, const SampleSource& source, int64_t startFrame = 0) noexcept;

    /** Releases the stream slot. Safe to call twice. */
    void stop() noexcept;

    /**
        Overwrites dest[0..numDestChannels) with the next numFrames.
        Source channel i goes to dest[i]; extra dest channels are cleared and
        nullptr entries are skipped.

        If the disk is late (underrun) the missing frames are silence and the
        playhead waits, so the sample resumes where it stopped.

        Returns the number of frames produced. Fewer than numFrames means the
        sample ended inside this block (the rest is cleared).
    */
    int read (float* const* dest, int numDestChannels, int numFrames) noexcept;

    bool isPlaying() const noexcept           { return source != nullptr; }
    int64_t getPosition() const noexcept      { return position; }
    int64_t getLength() const noexcept        { return length; }   // end frame (exclusive)
    const SampleSource* getSource() const noexcept { return source; }

private:
    DiskStreamer* streamer = nullptr;
    const SampleSource* source = nullptr;
    StreamHandle handle;
    int64_t position = 0;
    int64_t length = 0;
};

} // namespace kumdrums
