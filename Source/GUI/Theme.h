#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace kumdrums::theme
{

// Same family as KumAmp: ink, bone and Bauhaus orange. Flat only:
// no gradients, no shadows, no rounded corners.
inline const juce::Colour background { 0xff0a0a0a };   // ink
inline const juce::Colour ink        { 0xffe7e1ce };   // bone: lines and text
inline const juce::Colour accent     { 0xffed6243 };   // interaction
inline const juce::Colour accentDeep { 0xffc83a2a };   // pressed / clipping
inline const juce::Colour ochre      { 0xffc5a059 };   // markers, reference lines
inline const juce::Colour panelRaised { 0xff1b1a17 };

inline juce::Colour inkMuted() { return juce::Colour (0xff938d7e); }   // KumAmp textDim
inline juce::Colour inkFaint() { return juce::Colour (0xff49473f); }   // KumAmp border

// Geometry
constexpr int grid = 8;
constexpr float line = 1.0f;
constexpr float lineHeavy = 2.0f;

/** Embedded typefaces (Jost, IBM Plex Mono) so Mac and Windows look the same. */
struct Typefaces
{
    Typefaces();
    juce::Typeface::Ptr regular, semiBold, black, mono, monoMedium;
};

/** Headlines: Jost Black, slightly condensed like KumAmp. */
juce::Font display (float height);

/** Labels and values: IBM Plex Mono (medium when `bold`). */
juce::Font mono (float height, bool bold = false);

/** Secondary titles: Jost SemiBold. */
juce::Font heading (float height);

} // namespace kumdrums::theme
