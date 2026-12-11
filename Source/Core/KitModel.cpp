#include "KitModel.h"

namespace kumdrums
{

float Zone::velocityGain (int velocity) const noexcept
{
    const int vel = juce::jlimit (0, 127, velocity);
    const float v = (float) vel;
    float curve;

    if (velCurve.empty())
    {
        // SFZ default: quadratic curve.
        const float x = v / 127.0f;
        curve = x * x;
    }
    else
    {
        // Piecewise linear through (0,0), the user points, (127,1).
        VelocityPoint prev { 0, 0.0f };
        VelocityPoint next { 127, 1.0f };

        for (auto& p : velCurve)
        {
            if (p.velocity <= vel) prev = p;
            if (p.velocity >= vel) { next = p; break; }
        }

        if (next.velocity == prev.velocity)
            curve = next.gain;
        else
            curve = prev.gain + (next.gain - prev.gain) * (v - (float) prev.velocity)
                                                       / (float) (next.velocity - prev.velocity);
    }

    return gain * ((1.0f - velTrack) + velTrack * curve);
}

int KitModel::getNumZones() const noexcept
{
    int n = 0;
    for (auto& i : instruments)
        n += (int) i.zones.size();
    return n;
}

int KitModel::getNumVariants() const noexcept
{
    int n = 0;
    for (auto& i : instruments)
        for (auto& z : i.zones)
            n += (int) z.variants.size();
    return n;
}

juce::String getMidiNoteName (int note)
{
    static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    return juce::String (names[note % 12]) + juce::String (note / 12 - 1);
}

juce::String KitModel::describe() const
{
    juce::String s;
    s << "Kit \"" << name << "\" (" << (format == KitFormat::Sfz ? "SFZ" : "DrumGizmo") << "), "
      << instruments.size() << " instruments, " << getNumZones() << " zones, "
      << getNumVariants() << " variants, " << (samples != nullptr ? samples->size() : 0) << " files\n";

    for (int note = 0; note < 128; ++note)
    {
        const auto* inst = getInstrumentForNote (note);
        if (inst == nullptr)
            continue;

        s << "  " << juce::String (note).paddedLeft (' ', 3) << " " << getMidiNoteName (note).paddedRight (' ', 4)
          << inst->name << "\n";

        for (auto& z : inst->zones)
        {
            s << "      vel " << (int) z.loVel << "-" << (int) z.hiVel;
            if (z.seqLength > 1) s << "  seq " << z.seqPosition << "/" << z.seqLength;
            if (z.loRand > 0.0f || z.hiRand < 1.0f) s << "  rand " << z.loRand << "-" << z.hiRand;
            if (z.group != 0) s << "  group " << z.group;
            if (! z.offBy.empty())
            {
                s << "  off_by";
                for (auto g : z.offBy) s << " " << g;
            }
            s << "  variants " << (int) z.variants.size();
            if (! z.variants.empty())
            {
                s << "  mics";
                for (auto& m : z.variants.front().mics) s << " " << getBusName (m.bus);
            }
            s << "\n";
        }
    }

    return s;
}

} // namespace kumdrums
