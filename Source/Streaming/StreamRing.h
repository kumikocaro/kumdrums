#pragma once

#include <atomic>
#include <cstdint>
#include <vector>

namespace kumdrums
{

/**
    Multichannel single-producer / single-consumer ring buffer.

    - Producer: exactly one disk worker thread.
    - Consumer: the audio thread.

    Positions are absolute frame numbers inside the sample file, so the
    consumer always knows which frame it is reading. The storage index is
    `position & mask` (capacity is a power of two).

    No locks, no allocations after allocate().
*/
class StreamRing
{
public:
    struct Span
    {
        int offset = 0;   // index inside the storage
        int length = 0;   // frames
    };

    struct WriteRegion
    {
        Span first, second;
        int total() const noexcept { return first.length + second.length; }
    };

    StreamRing() = default;
    StreamRing (const StreamRing&) = delete;
    StreamRing& operator= (const StreamRing&) = delete;

    /** Non-realtime. Capacity is rounded up to the next power of two. */
    void allocate (int numChannels, int minCapacityFrames);

    /** Sets both positions to startFrame. Call only while no other thread
        is using the ring (the DiskStreamer slot state guarantees this). */
    void reset (int64_t startFrame) noexcept;

    int getNumChannels() const noexcept { return numChannels; }
    int getCapacity() const noexcept    { return capacity; }

    //==========================================================================
    // Producer side (disk thread)

    int64_t getWritePosition() const noexcept { return writePos.load (std::memory_order_relaxed); }
    int getFreeSpace() const noexcept;

    /** Splits the next numFrames (<= free space) into two contiguous spans. */
    WriteRegion prepareWrite (int numFrames) const noexcept;

    float* getChannelStorage (int channel) noexcept { return storage.data() + (size_t) channel * (size_t) capacity; }

    /** Publishes numFrames already written into the storage. */
    void commitWrite (int numFrames) noexcept;

    //==========================================================================
    // Consumer side (audio thread)

    int64_t getReadPosition() const noexcept { return readPos.load (std::memory_order_relaxed); }
    int getNumReadable() const noexcept;

    /** Copies up to numFrames into dest[0..numDestChannels) and consumes them.
        A nullptr in dest skips that channel (frames are still consumed).
        Returns the number of frames consumed. */
    int read (float* const* dest, int numDestChannels, int numFrames) noexcept;

private:
    std::vector<float> storage;   // planar: channel * capacity + index
    int numChannels = 0;
    int capacity = 0;
    int mask = 0;

    alignas (64) std::atomic<int64_t> writePos { 0 };
    alignas (64) std::atomic<int64_t> readPos  { 0 };

    static_assert (std::atomic<int64_t>::is_always_lock_free, "int64 atomics must be lock-free");
};

} // namespace kumdrums
