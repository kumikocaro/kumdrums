#pragma once

#include "Core/KitModel.h"

namespace kumdrums
{

/**
    Picks what to play for a note-on: velocity layer, SFZ sequence
    (seq_length / seq_position), SFZ random range (lorand / hirand) and the
    variant inside the layer (cycle or random without repeats).

    Several zones may match at once (multi-mic SFZ kits); all of them are
    returned and the voice plays them together.

    prepare() allocates; select() is realtime-safe.
*/
class LayerSelector
{
public:
    struct Selection
    {
        int zoneIndex = -1;
        int variantIndex = -1;
        float gain = 1.0f;     // zone velocity gain * variant gain
    };

    static constexpr int maxSelections = 16;

    /** Non-realtime: sizes the round-robin state for this kit and resets it. */
    void prepare (const KitModel& kit, uint32_t randomSeed = 0x9E3779B9u);

    /** Resets all round-robin counters (e.g. on transport start). */
    void reset() noexcept;

    /**
        Fills `out` (capacity maxSelections) and returns how many zones play.
        velocity: 1..127.
    */
    int select (const KitModel& kit, int instrumentIndex, int velocity, Selection* out) noexcept;

    /** Uniform float in [0, 1). */
    float nextRandom() noexcept;

private:
    struct ZoneState
    {
        uint32_t seqCounter = 0;
        uint32_t cycleCounter = 0;
        int lastVariant = -1;
    };

    std::vector<std::vector<ZoneState>> state;   // [instrument][zone]
    uint32_t seed = 1, rng = 1;
};

} // namespace kumdrums
