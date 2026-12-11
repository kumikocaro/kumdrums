#include "Theme.h"

#include <KumDrumsFontData.h>

namespace kumdrums::theme
{

Typefaces::Typefaces()
{
    using namespace KumDrumsFontData;
    const auto load = [] (const char* data, int size) { return juce::Typeface::createSystemTypefaceFor (data, (size_t) size); };
    regular    = load (JostRegular_ttf, JostRegular_ttfSize);
    semiBold   = load (JostSemiBold_ttf, JostSemiBold_ttfSize);
    black      = load (JostBlack_ttf, JostBlack_ttfSize);
    mono       = load (IBMPlexMonoRegular_ttf, IBMPlexMonoRegular_ttfSize);
    monoMedium = load (IBMPlexMonoMedium_ttf, IBMPlexMonoMedium_ttfSize);
}

namespace
{
/** Loaded once and never freed while the plugin is loaded: macOS draws text later, on its own
    render thread, from the font data. If the typefaces were released when the last Font
    using them goes away (as a SharedResourcePointer does), that thread reads freed memory
    and the host crashes. */
const Typefaces& typefaces()
{
    static const Typefaces* const instance = new Typefaces();
    return *instance;
}
} // namespace

juce::Font display (float height)
{
    return juce::Font (juce::FontOptions (typefaces().black).withHeight (height)
                                                          .withHorizontalScale (0.86f)
                                                          .withKerningFactor (-0.02f));
}

juce::Font heading (float height)
{
    return juce::Font (juce::FontOptions (typefaces().semiBold).withHeight (height));
}

juce::Font mono (float height, bool bold)
{
    return juce::Font (juce::FontOptions (bold ? typefaces().monoMedium : typefaces().mono).withHeight (height));
}

} // namespace kumdrums::theme
