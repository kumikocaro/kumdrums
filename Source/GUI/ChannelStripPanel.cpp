#include "ChannelStripPanel.h"
#include "Engine/ChannelMixer.h"

namespace kumdrums
{

namespace
{
    enum KnobIndex { kGateThr, kGateRel, kTrAtk, kTrSus, kCompThr, kCompRatio, kCompAtk, kCompRel, kCompGain,
                     kSatDrive, kSatMix, kSend, kPan };
}

ChannelStripPanel::ChannelStripPanel (juce::AudioProcessorValueTreeState& s, EqProvider eqFor)
    : state (s), eqProvider (std::move (eqFor)), eqView (s)
{
    const char* params[] = { ChannelParamIds::gateThreshold, ChannelParamIds::gateRelease,
                             ChannelParamIds::transAttack, ChannelParamIds::transSustain,
                             ChannelParamIds::compThreshold, ChannelParamIds::compRatio, ChannelParamIds::compAttack,
                             ChannelParamIds::compRelease, ChannelParamIds::compMakeup,
                             ChannelParamIds::satDrive, ChannelParamIds::satMix,
                             ChannelParamIds::send, ChannelParamIds::pan };
    const char* labels[] = { "THRESH", "RELEASE", "ATTACK", "SUSTAIN", "THRESH", "RATIO", "ATTACK", "RELEASE", "GAIN",
                             "DRIVE", "MIX", "REVERB", "PAN" };
    static_assert (std::size (params) == std::tuple_size_v<decltype (knobs)>);

    for (size_t i = 0; i < knobs.size(); ++i)
    {
        auto& k = knobs[i];
        k.param = params[i];
        k.label = labels[i];
        k.slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        k.slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 56, 14);
        k.slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        addAndMakeVisible (k.slider);
    }

    modules[0] = { "GATE",        &gateOn,  { kGateThr, kGateRel }, {}, {}, {} };
    modules[1] = { "TRANSIENT",   nullptr,  { kTrAtk, kTrSus }, {}, {}, {} };
    modules[2] = { "COMPRESSOR",  &compOn,  { kCompThr, kCompRatio, kCompAtk, kCompRel, kCompGain }, {}, {}, {} };
    modules[3] = { "SATURATION",  &satOn,   { kSatDrive, kSatMix }, {}, {}, {} };
    modules[4] = { "OUTPUT",      nullptr,  { kSend, kPan }, {}, {}, {} };

    level.setSliderStyle (juce::Slider::LinearVertical);
    level.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 56, 16);
    addAndMakeVisible (level);
    addAndMakeVisible (meter);
    addAndMakeVisible (eqView);

    for (auto* b : { &compOn, &satOn, &gateOn, &mute, &solo })
    {
        b->setClickingTogglesState (true);
        addAndMakeVisible (*b);
    }
    for (auto* b : { &compOn, &satOn, &gateOn })
        b->onClick = [this] { repaint(); };

    setChannel (SnareChannel, "SNARE");
}

void ChannelStripPanel::setChannel (int newChannel, const juce::String& pieceLabel)
{
    title = pieceLabel;

    if (newChannel == channel || ! juce::isPositiveAndBelow (newChannel, (int) numChannels))
    {
        repaint();
        return;
    }

    channel = newChannel;
    auto id = [this] (const char* p) { return ChannelParamIds::id (channel, p); };

    for (auto& k : knobs)
    {
        k.attachment.reset();
        k.attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (state, id (k.param), k.slider);
        if (auto* p = state.getParameter (id (k.param)))
            k.slider.setDoubleClickReturnValue (true, (double) p->convertFrom0to1 (p->getDefaultValue()));
    }

    levelAttachment.reset();
    levelAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (state, id (ChannelParamIds::level), level);

    using BA = juce::AudioProcessorValueTreeState::ButtonAttachment;
    compAttachment.reset(); satAttachment.reset(); gateAttachment.reset(); muteAttachment.reset(); soloAttachment.reset();
    gateAttachment = std::make_unique<BA> (state, id (ChannelParamIds::gateOn), gateOn);
    compAttachment = std::make_unique<BA> (state, id (ChannelParamIds::compOn), compOn);
    satAttachment  = std::make_unique<BA> (state, id (ChannelParamIds::satOn), satOn);
    muteAttachment = std::make_unique<BA> (state, id (ChannelParamIds::mute), mute);
    soloAttachment = std::make_unique<BA> (state, id (ChannelParamIds::solo), solo);

    eqView.setChannel (eqProvider != nullptr ? eqProvider (channel) : nullptr, channel);
    repaint();
}

void ChannelStripPanel::update (float peak, float gainReductionDb, float newGateGain, double seconds)
{
    meter.pushPeak (peak);
    if (meter.tick (seconds))
        meter.repaint();

    if (std::abs (gainReductionDb - gainReduction) > 0.05f)
    {
        gainReduction = gainReductionDb;
        repaint (modules[2].meterArea);
    }
    if (std::abs (newGateGain - gateGain) > 0.02f)
    {
        gateGain = newGateGain;
        repaint (modules[0].meterArea);
    }
}

void ChannelStripPanel::layoutModule (Module& m, juce::Rectangle<int> area)
{
    using namespace theme;

    m.bounds = area;
    auto r = area.reduced (grid, grid / 2);
    auto top = r.removeFromTop (grid * 3);
    m.titleArea = top;
    if (m.toggle != nullptr)
        m.toggle->setBounds (top.removeFromRight (grid * 5).withSizeKeepingCentre (grid * 5, grid * 2 + 4));

    // Gate state / gain reduction bar next to the title
    m.meterArea = top.removeFromRight (grid * 16).withSizeKeepingCentre (grid * 16, grid + 4).translated (-grid, 0);

    const int n = (int) m.knobs.size();
    const int w = r.getWidth() / juce::jmax (1, n);
    for (int i = 0; i < n; ++i)
    {
        auto& k = knobs[(size_t) m.knobs[(size_t) i]];
        auto cell = r.removeFromLeft (w);
        k.labelArea = cell.removeFromTop (12);
        const int size = juce::jmin (cell.getWidth() - 4, cell.getHeight() - 16, grid * 8);
        k.slider.setBounds (cell.withSizeKeepingCentre (juce::jmax (size, 36), juce::jmin (cell.getHeight(), size + 16)));
    }
}

void ChannelStripPanel::resized()
{
    using namespace theme;

    auto r = getLocalBounds().reduced (grid * 2, grid * 2);
    headerArea = r.removeFromTop (grid * 4);

    // Right: M / S, fader, meter
    auto right = r.removeFromRight (grid * 9);
    auto ms = right.removeFromTop (grid * 3);
    mute.setBounds (ms.removeFromLeft (ms.getWidth() / 2).reduced (2, 0));
    solo.setBounds (ms.reduced (2, 0));
    right.removeFromTop (grid);
    meter.setBounds (right.removeFromRight (grid + 2).withTrimmedBottom (20));
    level.setBounds (right);
    r.removeFromRight (grid * 2);

    // Left: EQ
    auto eqArea = r.removeFromLeft (r.getWidth() * 11 / 20);
    eqTitleArea = eqArea.removeFromTop (grid * 2);
    eqView.setBounds (eqArea);
    r.removeFromLeft (grid * 2);

    // Middle: processor boxes, three rows
    const int rowH = r.getHeight() / 3;
    auto row0 = r.removeFromTop (rowH);
    auto row1 = r.removeFromTop (rowH);
    auto row2 = r;
    layoutModule (modules[0], row0.removeFromLeft (row0.getWidth() / 2).withTrimmedRight (grid / 2));
    layoutModule (modules[1], row0.withTrimmedLeft (grid / 2));
    layoutModule (modules[2], row1.withTrimmedTop (grid / 2).withTrimmedBottom (grid / 2));
    layoutModule (modules[3], row2.removeFromLeft (row2.getWidth() / 2).withTrimmedRight (grid / 2));
    layoutModule (modules[4], row2.withTrimmedLeft (grid / 2));
}

void ChannelStripPanel::paint (juce::Graphics& g)
{
    using namespace theme;

    auto h = headerArea;
    g.setColour (inkMuted());
    g.setFont (mono (10.0f));
    g.drawText ("CHANNEL " + juce::String (channel + 1), h.removeFromLeft (grid * 11), juce::Justification::centredLeft, false);
    g.setColour (ink);
    g.setFont (heading (16.0f));
    g.drawText (title.isNotEmpty() ? title : juce::String (getChannelName (channel)).toUpperCase(), h.removeFromLeft (grid * 20),
                juce::Justification::centredLeft, false);
    g.setColour (inkMuted());
    g.setFont (mono (9.0f));
    g.drawText ("CLOSE MIC  /  GATE > EQ > TRANSIENT > COMPRESSOR > SATURATION > FADER", h, juce::Justification::centredLeft, true);

    g.setColour (ink);
    g.setFont (mono (11.0f, true));
    g.drawText ("EQ", eqTitleArea, juce::Justification::centredLeft, false);
    g.setColour (inkMuted());
    g.setFont (mono (9.0f));
    g.drawText ("8 BANDS  /  SELECT A BAND, THEN THE SPEAKER SQUARE TO HEAR ONLY THAT FREQUENCY",
                eqTitleArea.withTrimmedLeft (grid * 4), juce::Justification::centredLeft, true);

    for (size_t i = 0; i < modules.size(); ++i)
    {
        const auto& m = modules[i];
        const bool on = m.toggle == nullptr || m.toggle->getToggleState();

        g.setColour (on && m.toggle != nullptr ? ink : inkFaint());
        g.drawRect (m.bounds, 1);
        g.setColour (on ? ink : inkMuted());
        g.setFont (mono (10.0f, true));
        g.drawText (m.title, m.titleArea, juce::Justification::centredLeft, false);

        g.setFont (mono (9.0f));
        for (auto index : m.knobs)
        {
            g.setColour (on ? inkMuted() : inkFaint());
            g.drawText (knobs[(size_t) index].label, knobs[(size_t) index].labelArea, juce::Justification::centred, false);
        }
    }

    // Gate: open / closed. Compressor: gain reduction.
    auto bar = [&] (juce::Rectangle<int> area, float amount, const juce::String& text, juce::Colour colour)
    {
        auto textArea = area.removeFromLeft (grid * 7);
        g.setColour (inkMuted());
        g.setFont (mono (8.0f));
        g.drawText (text, textArea, juce::Justification::centredRight, false);
        auto b = area.toFloat().withTrimmedLeft (4.0f);
        g.setColour (inkFaint());
        g.drawRect (b, line);
        if (amount > 0.0f)
        {
            g.setColour (colour);
            g.fillRect (b.reduced (2.0f).withWidth ((b.getWidth() - 4.0f) * juce::jlimit (0.0f, 1.0f, amount)));
        }
    };

    if (gateOn.getToggleState())
        bar (modules[0].meterArea, gateGain, gateGain > 0.5f ? "OPEN" : "CLOSED", ochre);
    if (compOn.getToggleState())
        bar (modules[2].meterArea, -gainReduction / 24.0f, "GR " + juce::String (gainReduction, 1), accent);
}

} // namespace kumdrums
