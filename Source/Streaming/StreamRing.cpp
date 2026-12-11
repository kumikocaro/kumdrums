#include "StreamRing.h"

#include <algorithm>
#include <cstring>

namespace kumdrums
{

static int nextPowerOfTwo (int v) noexcept
{
    int p = 1;
    while (p < v)
        p <<= 1;
    return p;
}

void StreamRing::allocate (int newNumChannels, int minCapacityFrames)
{
    numChannels = std::max (1, newNumChannels);
    capacity    = nextPowerOfTwo (std::max (64, minCapacityFrames));
    mask        = capacity - 1;
    storage.assign ((size_t) numChannels * (size_t) capacity, 0.0f);
    reset (0);
}

void StreamRing::reset (int64_t startFrame) noexcept
{
    readPos.store (startFrame, std::memory_order_relaxed);
    writePos.store (startFrame, std::memory_order_relaxed);
}

int StreamRing::getFreeSpace() const noexcept
{
    const auto w = writePos.load (std::memory_order_relaxed);   // own position
    const auto r = readPos.load (std::memory_order_acquire);    // consumer's
    return capacity - (int) (w - r);
}

StreamRing::WriteRegion StreamRing::prepareWrite (int numFrames) const noexcept
{
    const int start = (int) (writePos.load (std::memory_order_relaxed) & mask);
    const int first = std::min (numFrames, capacity - start);

    WriteRegion region;
    region.first  = { start, first };
    region.second = { 0, numFrames - first };
    return region;
}

void StreamRing::commitWrite (int numFrames) noexcept
{
    const auto w = writePos.load (std::memory_order_relaxed);
    writePos.store (w + numFrames, std::memory_order_release);
}

int StreamRing::getNumReadable() const noexcept
{
    const auto w = writePos.load (std::memory_order_acquire);   // producer's
    const auto r = readPos.load (std::memory_order_relaxed);    // own position
    return (int) (w - r);
}

int StreamRing::read (float* const* dest, int numDestChannels, int numFrames) noexcept
{
    const auto r = readPos.load (std::memory_order_relaxed);
    const int n  = std::min (numFrames, getNumReadable());

    if (n <= 0)
        return 0;

    const int start = (int) (r & mask);
    const int first = std::min (n, capacity - start);
    const int second = n - first;
    const int chans = std::min (numDestChannels, numChannels);

    for (int ch = 0; ch < chans; ++ch)
    {
        if (auto* d = dest[ch])
        {
            const float* src = storage.data() + (size_t) ch * (size_t) capacity;
            std::memcpy (d, src + start, sizeof (float) * (size_t) first);

            if (second > 0)
                std::memcpy (d + first, src, sizeof (float) * (size_t) second);
        }
    }

    readPos.store (r + n, std::memory_order_release);
    return n;
}

} // namespace kumdrums
