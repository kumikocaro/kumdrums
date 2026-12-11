#include "BrutalistLookAndFeel.h"

namespace kumdrums
{

BrutalistLookAndFeel::BrutalistLookAndFeel()
{
    using namespace theme;

    setColour (juce::ResizableWindow::backgroundColourId, background);
    setColour (juce::Label::textColourId, ink);
    setColour (juce::TextButton::buttonColourId, background);
    setColour (juce::TextButton::textColourOffId, ink);
    setColour (juce::TextButton::textColourOnId, background);
    setColour (juce::ToggleButton::textColourId, ink);
    setColour (juce::Slider::textBoxTextColourId, ink);
    setColour (juce::Slider::textBoxOutlineColourId, inkFaint());
    setColour (juce::Slider::textBoxBackgroundColourId, background);
    setColour (juce::Slider::textBoxHighlightColourId, accent.withAlpha (0.4f));
    setColour (juce::TextEditor::focusedOutlineColourId, accent);
    setColour (juce::PopupMenu::backgroundColourId, background);
    setColour (juce::PopupMenu::textColourId, ink);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, accent);
    setColour (juce::PopupMenu::highlightedTextColourId, background);
    setColour (juce::ComboBox::textColourId, ink);
    setColour (juce::Slider::rotarySliderFillColourId, ink);
    setColour (juce::ComboBox::backgroundColourId, background);
}

void BrutalistLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& button, const juce::Colour&,
                                                 bool isHighlighted, bool isDown)
{
    const auto r = button.getLocalBounds().toFloat();

    if (isDown || button.getToggleState())
    {
        g.setColour (theme::accent);
        g.fillRect (r);
        return;
    }

    g.setColour (theme::background);
    g.fillRect (r);
    g.setColour (isHighlighted ? theme::accent : theme::ink);
    g.drawRect (r, isHighlighted ? theme::lineHeavy : theme::line);
}

void BrutalistLookAndFeel::drawButtonText (juce::Graphics& g, juce::TextButton& button, bool isHighlighted, bool isDown)
{
    g.setFont (getTextButtonFont (button, button.getHeight()));
    const bool filled = isDown || button.getToggleState();
    g.setColour (filled ? theme::background : (isHighlighted ? theme::accent : theme::ink));
    g.drawText (button.getButtonText().toUpperCase(), button.getLocalBounds(), juce::Justification::centred, false);
}

void BrutalistLookAndFeel::drawToggleButton (juce::Graphics& g, juce::ToggleButton& button, bool isHighlighted, bool isDown)
{
    const auto box = juce::Rectangle<float> (0.0f, ((float) button.getHeight() - 14.0f) * 0.5f, 14.0f, 14.0f);
    const bool on = button.getToggleState();

    if (on || isDown)
    {
        g.setColour (isDown ? theme::accentDeep : theme::accent);
        g.fillRect (box);
    }

    g.setColour (isHighlighted || on ? theme::accent : theme::ink);
    g.drawRect (box, theme::line);

    g.setFont (theme::mono (12.0f));
    g.setColour (on ? theme::ink : theme::inkMuted());
    g.drawText (button.getButtonText().toUpperCase(),
                button.getLocalBounds().withTrimmedLeft (22), juce::Justification::centredLeft, false);
}

void BrutalistLookAndFeel::drawLinearSlider (juce::Graphics& g, int x, int y, int width, int height,
                                             float sliderPos, float, float, juce::Slider::SliderStyle style,
                                             juce::Slider& slider)
{
    const auto r = juce::Rectangle<int> (x, y, width, height).toFloat();
    const bool hot = slider.isMouseOverOrDragging();

    if (style != juce::Slider::LinearVertical)
    {
        g.setColour (theme::inkFaint());
        g.drawRect (r, theme::line);
    }

    if (style == juce::Slider::LinearVertical)
    {
        // Thin slot, filled from the bottom, square cap as the handle
        const float cx = r.getCentreX();
        g.setColour (theme::inkFaint());
        g.fillRect (cx - 1.0f, r.getY(), 2.0f, r.getHeight());

        g.setColour (hot ? theme::accent : theme::ink);
        g.fillRect (juce::Rectangle<float> (cx - 3.0f, sliderPos, 6.0f, r.getBottom() - sliderPos));

        // 0 dB reference ticks
        const auto zero = (float) slider.valueToProportionOfLength (0.0);
        const float zeroY = r.getBottom() - zero * r.getHeight();
        g.setColour (theme::ochre);
        g.fillRect (r.getX(), zeroY - 0.5f, 6.0f, 1.0f);
        g.fillRect (r.getRight() - 6.0f, zeroY - 0.5f, 6.0f, 1.0f);

        const auto cap = juce::Rectangle<float> (juce::jmin (r.getWidth(), 34.0f), 10.0f).withCentre ({ cx, sliderPos });
        g.setColour (theme::background);
        g.fillRect (cap);
        g.setColour (hot ? theme::accent : theme::ink);
        g.fillRect (cap.reduced (0.0f, 2.0f));
        return;
    }
    else
    {
        const auto fill = r.withRight (sliderPos).reduced (0.0f, 3.0f).withTrimmedLeft (3.0f);
        g.setColour (hot ? theme::accent : theme::ink);
        g.fillRect (fill);
    }
}

void BrutalistLookAndFeel::drawComboBox (juce::Graphics& g, int width, int height, bool isButtonDown,
                                         int, int, int, int, juce::ComboBox& box)
{
    auto r = juce::Rectangle<float> (0.0f, 0.0f, (float) width, (float) height);
    const bool hot = box.isMouseOver (true) || isButtonDown;

    g.setColour (theme::background);
    g.fillRect (r);
    g.setColour (hot ? theme::accent : theme::ink);
    g.drawRect (r, hot ? theme::lineHeavy : theme::line);

    // Square arrow block on the right
    const auto arrow = r.removeFromRight ((float) height).reduced ((float) height * 0.34f);
    juce::Path p;
    p.addTriangle (arrow.getX(), arrow.getY() + arrow.getHeight() * 0.25f,
                   arrow.getRight(), arrow.getY() + arrow.getHeight() * 0.25f,
                   arrow.getCentreX(), arrow.getBottom() - arrow.getHeight() * 0.1f);
    g.setColour (theme::accent);
    g.fillPath (p);
}

void BrutalistLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height, float pos,
                                             float startAngle, float endAngle, juce::Slider& slider)
{
    const auto bounds = juce::Rectangle<int> (x, y, width, height).toFloat();
    const float radius = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f - 3.0f;
    const auto c = bounds.getCentre();
    const bool hot = slider.isMouseOverOrDragging();

    // Bipolar parameters (gain +/-, pan) fill from the middle
    const bool bipolar = slider.getMinimum() < 0.0 && slider.getMaximum() > 0.0 && std::abs (slider.getMinimum() + slider.getMaximum()) < 1.0e-6;
    const float from = bipolar ? (startAngle + endAngle) * 0.5f : startAngle;
    const float to = startAngle + pos * (endAngle - startAngle);

    juce::Path track;
    track.addCentredArc (c.x, c.y, radius, radius, 0.0f, startAngle, endAngle, true);
    g.setColour (theme::inkFaint());
    g.strokePath (track, juce::PathStrokeType (2.0f, juce::PathStrokeType::mitered, juce::PathStrokeType::butt));

    juce::Path value;
    value.addCentredArc (c.x, c.y, radius, radius, 0.0f, juce::jmin (from, to), juce::jmax (from, to), true);
    g.setColour (hot ? theme::accent : theme::ink);
    g.strokePath (value, juce::PathStrokeType (3.5f, juce::PathStrokeType::mitered, juce::PathStrokeType::butt));

    // Pointer: a straight bar from the centre
    const auto dir = juce::Point<float> (std::sin (to), -std::cos (to));
    g.drawLine ({ c + dir * (radius * 0.15f), c + dir * (radius * 0.78f) }, 2.0f);
    g.fillRect (juce::Rectangle<float> (3.0f, 3.0f).withCentre (c));
}

juce::Font BrutalistLookAndFeel::getComboBoxFont (juce::ComboBox&)
{
    return theme::mono (11.0f, true);
}

void BrutalistLookAndFeel::positionComboBoxText (juce::ComboBox& box, juce::Label& label)
{
    label.setBounds (8, 0, box.getWidth() - box.getHeight() - 8, box.getHeight());
    label.setFont (getComboBoxFont (box));
}

juce::Font BrutalistLookAndFeel::getPopupMenuFont()
{
    return theme::mono (12.0f);
}

juce::Font BrutalistLookAndFeel::getTextButtonFont (juce::TextButton&, int)
{
    return theme::mono (12.0f, true);
}

juce::Font BrutalistLookAndFeel::getLabelFont (juce::Label&)
{
    return theme::mono (11.0f);
}

} // namespace kumdrums
