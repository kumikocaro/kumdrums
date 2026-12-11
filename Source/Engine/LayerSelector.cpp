#include "LayerSelector.h"

namespace kumdrums
{

void LayerSelector::prepare (const KitModel& kit, uint32_t randomSeed)
{
    state.clear();
    state.resize (kit.instruments.size());

    for (size_t i = 0; i < kit.instruments.size(); ++i)
        state[i].resize (kit.instruments[i].zones.size());

    seed = randomSeed != 0 ? randomSeed : 1;
    reset();
}

void LayerSelector::reset() noexcept
{
    for (auto& inst : state)
        for (auto& z : inst)
            z = {};

    rng = seed;
}

float LayerSelector::nextRandom() noexcept
{
    // xorshift32
    rng ^= rng << 13;
    rng ^= rng >> 17;
    rng ^= rng << 5;
    return (float) (rng >> 8) * (1.0f / 16777216.0f);
}

int LayerSelector::select (const KitModel& kit, int instrumentIndex, int velocity, Selection* out) noexcept
{
    if (! juce::isPositiveAndBelow (instrumentIndex, (int) kit.instruments.size())
        || (size_t) instrumentIndex >= state.size())
        return 0;

    const auto& inst = kit.instruments[(size_t) instrumentIndex];
    auto& zoneStates = state[(size_t) instrumentIndex];

    if (zoneStates.size() != inst.zones.size())
        return 0;   // prepare() was not called for this kit

    // SFZ: one random value per note-on, shared by every region.
    const float random = nextRandom();
    int count = 0;

    for (size_t z = 0; z < inst.zones.size() && count < maxSelections; ++z)
    {
        const auto& zone = inst.zones[z];
        auto& zs = zoneStates[z];

        if (! zone.matchesVelocity (velocity))
            continue;

        // Sequence counters advance for every matching zone, so all the
        // zones of one layer stay in step.
        const auto step = zs.seqCounter++;
        if ((int) (step % (uint32_t) zone.seqLength) != zone.seqPosition - 1)
            continue;

        const bool inRandomRange = random >= zone.loRand
                                && (random < zone.hiRand || zone.hiRand >= 1.0f);
        if (! inRandomRange)
            continue;

        const int numVariants = (int) zone.variants.size();

        if (numVariants == 0)
        {
            // Choke-only zone (SFZ *silence with a group): chokes, plays nothing
            out[count++] = { (int) z, -1, 0.0f };
            continue;
        }

        int variant = 0;

        if (numVariants > 1)
        {
            if (zone.variantMode == VariantMode::Cycle)
            {
                variant = (int) (zs.cycleCounter++ % (uint32_t) numVariants);
            }
            else
            {
                // Random among the others, so the same hit never plays twice in a row.
                const int pool = zs.lastVariant >= 0 ? numVariants - 1 : numVariants;
                variant = juce::jmin (pool - 1, (int) (nextRandom() * (float) pool));

                if (zs.lastVariant >= 0 && variant >= zs.lastVariant)
                    ++variant;
            }
        }

        zs.lastVariant = variant;
        out[count++] = { (int) z, variant, zone.velocityGain (velocity) * zone.variants[(size_t) variant].gain };
    }

    return count;
}

} // namespace kumdrums
