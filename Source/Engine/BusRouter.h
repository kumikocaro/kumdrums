#pragma once

#include "Core/Channels.h"
#include "Core/OutputBus.h"

#include <array>

namespace kumdrums
{

/**
    Where voices write: one stereo pair per bus. Pointers are already offset
    to the first sample of the block being rendered.

    When the DAW has a bus disabled, the processor points it at Direct, so
    nothing is lost in a stereo-only setup.
*/
struct BusOutputs
{
    std::array<float*, numBuses> left {};
    std::array<float*, numBuses> right {};

    // Per-piece channel buffers for the close mics. nullptr = straight to Direct.
    std::array<float*, numChannels> channelLeft {};
    std::array<float*, numChannels> channelRight {};

    // Per-piece overhead / room buffers ([channel][bus], Direct unused), so the mixer can
    // mute or solo a drum in every mic. nullptr = straight to the bus.
    std::array<std::array<float*, numBuses>, numChannels> pieceLeft {};
    std::array<std::array<float*, numBuses>, numChannels> pieceRight {};

    /** Missing buses fall back to Direct. */
    void foldMissingToDirect() noexcept
    {
        for (int b = 1; b < numBuses; ++b)
        {
            if (left[(size_t) b] == nullptr || right[(size_t) b] == nullptr)
            {
                left[(size_t) b]  = left[0];
                right[(size_t) b] = right[0];
            }
        }
    }

    BusOutputs offsetBy (int numSamples) const noexcept
    {
        BusOutputs o;
        for (size_t b = 0; b < (size_t) numBuses; ++b)
        {
            o.left[b]  = left[b]  != nullptr ? left[b]  + numSamples : nullptr;
            o.right[b] = right[b] != nullptr ? right[b] + numSamples : nullptr;
        }
        for (size_t c = 0; c < (size_t) numChannels; ++c)
        {
            o.channelLeft[c]  = channelLeft[c]  != nullptr ? channelLeft[c]  + numSamples : nullptr;
            o.channelRight[c] = channelRight[c] != nullptr ? channelRight[c] + numSamples : nullptr;

            for (size_t b = 0; b < (size_t) numBuses; ++b)
            {
                o.pieceLeft[c][b]  = pieceLeft[c][b]  != nullptr ? pieceLeft[c][b]  + numSamples : nullptr;
                o.pieceRight[c][b] = pieceRight[c][b] != nullptr ? pieceRight[c][b] + numSamples : nullptr;
            }
        }
        return o;
    }
};

} // namespace kumdrums
