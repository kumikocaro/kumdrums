#include "EqView.h"

namespace kumdrums
{

namespace
{
    constexpr float minHz = 10.0f, maxHz = 30000.0f;
    constexpr float nodeRadius = 7.0f;
    constexpr float analyserFloorDb = -84.0f;
    constexpr int stripHeight = 74;
    using EQ = ParametricEq;
    using dsp::EqBandType;

    juce::String formatHz (float hz)
    {
        return hz >= 1000.0f ? juce::String (hz / 1000.0f, hz >= 10000.0f ? 1 : 2) + " kHz" : juce::String (juce::roundToInt (hz)) + " Hz";
    }
}

juce::Colour EqView::bandColour (int band)
{
    static const juce::Colour colours[] = {
        juce::Colour (0xff7fb2b0), juce::Colour (0xffa8b45a), juce::Colour (0xffe0a93b), juce::Colour (0xffed6243),
        juce::Colour (0xffe59a8c), juce::Colour (0xffb58aa5), juce::Colour (0xff8e95b8), juce::Colour (0xff6f9fb5),
    };
    return colours[(size_t) juce::jlimit (0, 7, band)];
}

EqView::EqView (juce::AudioProcessorValueTreeState& s)
    : state (s)
{
    typeBox.addItemList ({ "BELL", "LOW SHELF", "HIGH SHELF", "LOW CUT", "HIGH CUT", "NOTCH", "BAND PASS" }, 1);
    slopeBox.addItemList ({ "12 DB/OCT", "24 DB/OCT", "36 DB/OCT", "48 DB/OCT" }, 1);
    typeBox.onChange = [this] { repaint(); resized(); };

    for (auto* k : { &freqKnob, &gainKnob, &qKnob, &outputKnob })
    {
        k->setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        k->setTextBoxStyle (juce::Slider::TextBoxBelow, false, 70, 14);
        k->setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        k->onValueChange = [this] { repaint(); };
    }

    listenButton.setClickingTogglesState (true);
    listenButton.setTooltip ("Hear only the region this band works on, on this drum alone (also: the speaker square on the node, or Alt + hold the node)");
    listenButton.onClick = [this] { listenLatched = listenButton.getToggleState(); updateListen(); repaint(); };
    removeButton.onClick = [this]
    {
        if (selectedBand >= 0)
        {
            setBandParam (selectedBand, EQ::BandOn, 0.0f);
            selectBand (-1);
        }
    };

    for (juce::Component* c : { (juce::Component*) &typeBox, (juce::Component*) &slopeBox, (juce::Component*) &freqKnob,
                                (juce::Component*) &gainKnob, (juce::Component*) &qKnob, (juce::Component*) &listenButton,
                                (juce::Component*) &removeButton })
        addChildComponent (c);
    addAndMakeVisible (outputKnob);

    setTooltip ("Double-click: new band  |  drag: freq / gain  |  wheel: Q  |  Shift: fine  |  speaker square: listen  |  right-click: type");
}

EqView::~EqView()
{
    stopTimer();
    releaseListen();
    if (eq != nullptr)
        eq->setAnalyserEnabled (false);
}

void EqView::setChannel (ParametricEq* newEq, int newChannel)
{
    if (newEq == eq && newChannel == channel)
        return;

    if (eq != nullptr)
        eq->setAnalyserEnabled (false);
    releaseListen();
    heldListenBand = -1;
    listenLatched = false;

    eq = newEq;
    channel = newChannel;
    preSpectrum.fill (analyserFloorDb);
    postSpectrum.fill (analyserFloorDb);

    outputAttachment.reset();
    if (eq != nullptr)
    {
        outputAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (state, EQ::outputId (channel), outputKnob);
        outputKnob.setDoubleClickReturnValue (true, 0.0);
    }

    selectBand (-1);
}

void EqView::visibilityChanged()
{
    if (isVisible())
    {
        startTimerHz (30);
        return;
    }

    stopTimer();
    if (eq != nullptr)
        eq->setAnalyserEnabled (false);
    heldListenBand = -1;
    listenLatched = false;
    listenButton.setToggleState (false, juce::dontSendNotification);
    releaseListen();
}

//==============================================================================
juce::RangedAudioParameter* EqView::param (int band, EQ::BandParam p) const
{
    return channel >= 0 ? state.getParameter (EQ::paramId (channel, band, p)) : nullptr;
}

void EqView::setBandParam (int band, EQ::BandParam p, float value)
{
    if (auto* prm = param (band, p))
    {
        const bool inGesture = dragBand == band && (p == EQ::BandFreq || p == EQ::BandGain || p == EQ::BandQ);
        if (! inGesture) prm->beginChangeGesture();
        prm->setValueNotifyingHost (prm->convertTo0to1 (value));
        if (! inGesture) prm->endChangeGesture();
    }
    repaint();
}

void EqView::beginDragGesture (int band)
{
    for (auto p : { EQ::BandFreq, EQ::BandGain, EQ::BandQ })
        if (auto* prm = param (band, p))
            prm->beginChangeGesture();
}

void EqView::endDragGesture()
{
    if (dragBand < 0)
        return;
    for (auto p : { EQ::BandFreq, EQ::BandGain, EQ::BandQ })
        if (auto* prm = param (dragBand, p))
            prm->endChangeGesture();
}

void EqView::updateListen()
{
    if (eq == nullptr)
        return;
    const int band = heldListenBand >= 0 ? heldListenBand : (listenLatched ? selectedBand : -1);
    if (band >= 0 || ownsListen)
        eq->setListenBand (band);
    ownsListen = band >= 0;
    listenButton.setToggleState (band >= 0 && band == selectedBand, juce::dontSendNotification);
}

void EqView::releaseListen()
{
    if (ownsListen && eq != nullptr)
        eq->setListenBand (-1);
    ownsListen = false;
}

void EqView::selectBand (int band)
{
    selectedBand = band;
    const bool show = band >= 0;
    if (! show)
        listenLatched = false;   // nothing selected: stop listening
    updateListen();

    freqAttachment.reset(); gainAttachment.reset(); qAttachment.reset();
    typeAttachment.reset(); slopeAttachment.reset();

    if (show && channel >= 0)
    {
        using SA = juce::AudioProcessorValueTreeState::SliderAttachment;
        using CA = juce::AudioProcessorValueTreeState::ComboBoxAttachment;
        freqAttachment  = std::make_unique<SA> (state, EQ::paramId (channel, band, EQ::BandFreq), freqKnob);
        gainAttachment  = std::make_unique<SA> (state, EQ::paramId (channel, band, EQ::BandGain), gainKnob);
        qAttachment     = std::make_unique<SA> (state, EQ::paramId (channel, band, EQ::BandQ), qKnob);
        typeAttachment  = std::make_unique<CA> (state, EQ::paramId (channel, band, EQ::BandType), typeBox);
        slopeAttachment = std::make_unique<CA> (state, EQ::paramId (channel, band, EQ::BandSlope), slopeBox);
        gainKnob.setDoubleClickReturnValue (true, 0.0);
        for (auto* k : { &freqKnob, &gainKnob, &qKnob })
            k->setColour (juce::Slider::rotarySliderFillColourId, bandColour (band));
    }

    for (juce::Component* c : { (juce::Component*) &typeBox, (juce::Component*) &freqKnob, (juce::Component*) &gainKnob,
                                (juce::Component*) &qKnob, (juce::Component*) &listenButton, (juce::Component*) &removeButton })
        c->setVisible (show);

    resized();
    repaint();
}

void EqView::selectBandAndListen (int band, bool listen)
{
    selectBand (band);
    listenLatched = listen && band >= 0;
    updateListen();
    repaint();
}

//==============================================================================
juce::Rectangle<float> EqView::plotArea() const
{
    auto area = getLocalBounds().toFloat().reduced (1.0f);
    area.removeFromBottom ((float) stripHeight + 6.0f);
    return area;
}

float EqView::freqToX (float hz) const
{
    const auto a = plotArea();
    return a.getX() + a.getWidth() * std::log (hz / minHz) / std::log (maxHz / minHz);
}

float EqView::xToFreq (float x) const
{
    const auto a = plotArea();
    return minHz * std::pow (maxHz / minHz, juce::jlimit (0.0f, 1.0f, (x - a.getX()) / a.getWidth()));
}

float EqView::gainToY (float db) const
{
    const auto a = plotArea().reduced (0.0f, 14.0f);
    return a.getCentreY() - db / dbRange * a.getHeight() * 0.5f;
}

float EqView::yToGain (float y) const
{
    const auto a = plotArea().reduced (0.0f, 14.0f);
    return (a.getCentreY() - y) / (a.getHeight() * 0.5f) * dbRange;
}

juce::Point<float> EqView::nodePosition (int b) const
{
    const auto band = eq->getBand (b);
    return { freqToX (band.frequency), gainToY (juce::jlimit (-dbRange, dbRange, dsp::eqBandHasGain (band.type) ? band.gainDb : 0.0f)) };
}

juce::Rectangle<float> EqView::speakerArea() const
{
    if (eq == nullptr || selectedBand < 0 || ! eq->getBand (selectedBand).on)
        return {};

    // Above-right of the node; flipped to stay inside the plot
    const auto p = nodePosition (selectedBand);
    auto box = juce::Rectangle<float> (22.0f, 22.0f).withCentre ({ p.x + 22.0f, p.y - 22.0f });
    const auto area = plotArea().reduced (2.0f);
    if (box.getRight() > area.getRight()) box.setX (p.x - 22.0f - 11.0f);
    if (box.getY() < area.getY())         box.setY (p.y + 11.0f);
    return box;
}

int EqView::bandAt (juce::Point<float> position) const
{
    if (eq == nullptr)
        return -1;
    int best = -1;
    float bestDistance = nodeRadius + 7.0f;
    for (int b = 0; b < EQ::numBands; ++b)
        if (eq->getBand (b).on)
            if (const float d = nodePosition (b).getDistanceFrom (position); d < bestDistance)
            {
                bestDistance = d;
                best = b;
            }
    return best;
}

//==============================================================================
void EqView::updateSpectrum (const ParametricEq::Ring& ring, Spectrum& smoothed)
{
    std::fill (fftBuffer.begin(), fftBuffer.end(), 0.0f);
    ring.readLatest (fftBuffer.data(), fftSize);
    window.multiplyWithWindowingTable (fftBuffer.data(), (size_t) fftSize);
    fft.performFrequencyOnlyForwardTransform (fftBuffer.data(), true);

    const float norm = 4.0f / (float) fftSize;   // Hann coherent gain + one-sided spectrum
    for (int bin = 0; bin <= fftSize / 2; ++bin)
    {
        const float db = juce::Decibels::gainToDecibels (fftBuffer[(size_t) bin] * norm, -120.0f);
        auto& s = smoothed[(size_t) bin];
        s = db > s ? db : s + 0.25f * (db - s);   // fast attack, smooth release
    }
}

juce::Path EqView::spectrumPath (const Spectrum& spectrum, bool closed) const
{
    const auto area = plotArea();
    const double sr = eq != nullptr ? eq->getSampleRate() : 48000.0;
    const float binHz = (float) sr / (float) fftSize;
    juce::Path p;

    for (float x = area.getX(); x <= area.getRight(); x += 2.0f)
    {
        const float hz = xToFreq (x);
        const float position = hz / binHz;
        const int bin = juce::jlimit (1, fftSize / 2 - 1, (int) position);
        const float t = juce::jlimit (0.0f, 1.0f, position - (float) bin);
        float db = spectrum[(size_t) bin] + t * (spectrum[(size_t) bin + 1] - spectrum[(size_t) bin]);
        db += 3.0f * std::log2 (hz / 1000.0f);   // +3 dB/oct display tilt: drum spectra look flatter
        const float y = area.getBottom() - area.getHeight() * juce::jlimit (0.0f, 1.0f, (db - analyserFloorDb) / -analyserFloorDb);
        if (x <= area.getX()) p.startNewSubPath (x, y);
        else                  p.lineTo (x, y);
    }

    if (closed)
    {
        p.lineTo (area.getRight(), area.getBottom());
        p.lineTo (area.getX(), area.getBottom());
        p.closeSubPath();
    }
    return p;
}

void EqView::timerCallback()
{
    if (eq != nullptr)
    {
        eq->setAnalyserEnabled (true);
        updateSpectrum (eq->getPreAnalyser(), preSpectrum);
        updateSpectrum (eq->getPostAnalyser(), postSpectrum);

        // The band may have been switched off elsewhere (host automation, preset)
        if (selectedBand >= 0 && ! eq->getBand (selectedBand).on)
            selectBand (-1);
        slopeBox.setVisible (selectedBand >= 0 && (typeBox.getSelectedItemIndex() == (int) EqBandType::LowCut
                                                   || typeBox.getSelectedItemIndex() == (int) EqBandType::HighCut));
        if (selectedBand >= 0)
        {
            const bool hasGain = dsp::eqBandHasGain (eq->getBand (selectedBand).type);
            gainKnob.setEnabled (hasGain);
            gainKnob.setAlpha (hasGain ? 1.0f : 0.35f);
        }
        listenButton.setToggleState (eq->getListenBand() >= 0 && eq->getListenBand() == selectedBand, juce::dontSendNotification);
    }
    repaint();
}

//==============================================================================
void EqView::drawSpeaker (juce::Graphics& g, juce::Rectangle<float> box, bool on, juce::Colour colour)
{
    using namespace theme;

    g.setColour (on ? colour : background);
    g.fillRect (box);
    g.setColour (on ? colour : ink);
    g.drawRect (box, 1.5f);

    // Speaker: magnet + cone, then two sound waves
    const auto r = box.reduced (box.getWidth() * 0.2f);
    const juce::Colour iconColour = on ? background : ink;
    juce::Path speaker;
    const float x = r.getX(), y = r.getY(), w = r.getWidth(), h = r.getHeight();
    speaker.startNewSubPath (x, y + h * 0.35f);
    speaker.lineTo (x + w * 0.22f, y + h * 0.35f);
    speaker.lineTo (x + w * 0.5f, y + h * 0.08f);
    speaker.lineTo (x + w * 0.5f, y + h * 0.92f);
    speaker.lineTo (x + w * 0.22f, y + h * 0.65f);
    speaker.lineTo (x, y + h * 0.65f);
    speaker.closeSubPath();
    g.setColour (iconColour);
    g.fillPath (speaker);

    for (int wave = 0; wave < 2; ++wave)
    {
        const float radius = w * (0.18f + 0.17f * (float) wave);
        juce::Path arc;
        arc.addCentredArc (x + w * 0.55f, y + h * 0.5f, radius, radius, 0.0f,
                           juce::MathConstants<float>::pi * 0.22f, juce::MathConstants<float>::pi * 0.78f, true);
        g.strokePath (arc, juce::PathStrokeType (1.4f));
    }
}

void EqView::paint (juce::Graphics& g)
{
    using namespace theme;

    const auto area = plotArea();
    g.setColour (background);
    g.fillRect (getLocalBounds());
    g.setColour (inkFaint());
    g.drawRect (area, 1.0f);

    if (eq == nullptr)
        return;

    g.saveState();
    g.reduceClipRegion (area.toNearestInt());

    // Spectrum: pre (outline) and post (filled)
    g.setColour (ink.withAlpha (0.16f));
    g.strokePath (spectrumPath (preSpectrum, false), juce::PathStrokeType (1.0f));
    g.setColour (ink.withAlpha (0.10f));
    g.fillPath (spectrumPath (postSpectrum, true));

    // Grid
    g.setFont (mono (9.0f));
    for (int ihz : { 20, 30, 40, 50, 60, 70, 80, 90, 100, 200, 300, 400, 500, 600, 700, 800, 900,
                     1000, 2000, 3000, 4000, 5000, 6000, 7000, 8000, 9000, 10000, 20000 })
    {
        const float hz = (float) ihz;
        const bool major = ihz == 20 || ihz == 50 || ihz == 100 || ihz == 200 || ihz == 500 || ihz == 1000
                        || ihz == 2000 || ihz == 5000 || ihz == 10000 || ihz == 20000;
        const float x = freqToX (hz);
        g.setColour (ink.withAlpha (major ? 0.09f : 0.035f));
        g.drawVerticalLine (juce::roundToInt (x), area.getY(), area.getBottom());
        if (major)
        {
            g.setColour (inkMuted());
            const juce::String label = hz >= 1000.0f ? juce::String (juce::roundToInt (hz / 1000.0f)) + "K" : juce::String (juce::roundToInt (hz));
            g.drawText (label, juce::Rectangle<float> (x - 20.0f, area.getBottom() - 14.0f, 40.0f, 12.0f), juce::Justification::centred);
        }
    }
    for (int db = -18; db <= 18; db += 6)
    {
        const float y = gainToY ((float) db);
        g.setColour (ink.withAlpha (db == 0 ? 0.16f : 0.06f));
        g.drawHorizontalLine (juce::roundToInt (y), area.getX(), area.getRight());
        if (std::abs (db) != 18)
        {
            g.setColour (db == 0 ? ink : inkMuted());
            g.drawText ((db > 0 ? "+" : "") + juce::String (db), juce::Rectangle<float> (area.getRight() - 30.0f, y - 7.0f, 26.0f, 14.0f),
                        juce::Justification::centredRight);
        }
    }

    // Response curves
    const double sr = eq->getSampleRate();
    std::array<dsp::EqBand, EQ::numBands> bands;
    bool anyOn = false;
    for (int b = 0; b < EQ::numBands; ++b)
    {
        bands[(size_t) b] = eq->getBand (b);
        anyOn |= bands[(size_t) b].on;
    }
    const float outputDb = eq->getOutputDb();
    const float zeroY = gainToY (0.0f);

    juce::Path total, totalFill, selected, selectedCurve;
    bool first = true;
    for (float x = area.getX(); x <= area.getRight() + 1.0f; x += 2.0f)
    {
        const float hz = xToFreq (x);
        float sum = outputDb;
        for (int b = 0; b < EQ::numBands; ++b)
            if (bands[(size_t) b].on)
            {
                const float db = dsp::eqBandMagnitudeDb (bands[(size_t) b], sr, hz);
                sum += db;
                if (b == selectedBand)
                {
                    const float by = gainToY (std::max (db, -dbRange * 1.5f));
                    if (first) { selected.startNewSubPath (x, zeroY); selectedCurve.startNewSubPath (x, by); }
                    else       selectedCurve.lineTo (x, by);
                    selected.lineTo (x, by);
                }
            }
        const float y = gainToY (juce::jlimit (-dbRange * 1.5f, dbRange * 1.5f, sum));
        if (first) { total.startNewSubPath (x, y); totalFill.startNewSubPath (x, zeroY); }
        else       total.lineTo (x, y);
        totalFill.lineTo (x, y);
        first = false;
    }
    totalFill.lineTo (area.getRight() + 1.0f, zeroY);
    totalFill.closeSubPath();

    if (! selected.isEmpty())
    {
        selected.lineTo (area.getRight() + 1.0f, zeroY);
        selected.closeSubPath();
        g.setColour (bandColour (selectedBand).withAlpha (0.22f));
        g.fillPath (selected);
        g.setColour (bandColour (selectedBand).withAlpha (0.8f));
        g.strokePath (selectedCurve, juce::PathStrokeType (1.2f));
    }

    g.setColour (ink.withAlpha (0.07f));
    g.fillPath (totalFill);
    g.setColour (ink);
    g.strokePath (total, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // Band listen: shade what is not heard and say so
    const int listening = eq->getListenBand();
    if (listening >= 0 && bands[(size_t) listening].on)
    {
        const auto& band = bands[(size_t) listening];
        float lo = area.getX(), hi = area.getRight();
        switch (band.type)
        {
            case EqBandType::LowShelf:
            case EqBandType::LowCut:    hi = freqToX (band.frequency); break;
            case EqBandType::HighShelf:
            case EqBandType::HighCut:   lo = freqToX (band.frequency); break;
            case EqBandType::Bell:
            case EqBandType::Notch:
            case EqBandType::BandPass:
            case EqBandType::NumTypes:
            {
                // -3 dB edges of the band pass: f * 2^(+-bandwidth / 2)
                const float q = juce::jlimit (0.5f, 18.0f, band.q);
                const float halfOctaves = std::asinh (1.0f / (2.0f * q)) / std::log (2.0f);
                lo = freqToX (band.frequency * std::exp2 (-halfOctaves));
                hi = freqToX (band.frequency * std::exp2 (halfOctaves));
                break;
            }
        }
        const auto colour = bandColour (listening);
        g.setColour (juce::Colours::black.withAlpha (0.5f));
        g.fillRect (juce::Rectangle<float> (area.getX(), area.getY(), std::max (0.0f, lo - area.getX()), area.getHeight()));
        g.fillRect (juce::Rectangle<float> (hi, area.getY(), std::max (0.0f, area.getRight() - hi), area.getHeight()));
        g.setColour (colour.withAlpha (0.10f));
        g.fillRect (juce::Rectangle<float> (lo, area.getY(), hi - lo, area.getHeight()));

        const auto badge = juce::Rectangle<float> (area.getX() + 10.0f, area.getY() + 8.0f, 230.0f, 20.0f);
        g.setColour (colour);
        g.fillRect (badge);
        g.setColour (background);
        g.setFont (mono (10.0f, true));
        g.drawText ("LISTENING: BAND " + juce::String (listening + 1) + " ON THIS DRUM ONLY", badge, juce::Justification::centred);
    }
    g.restoreState();

    // Nodes
    for (int b = 0; b < EQ::numBands; ++b)
    {
        if (! bands[(size_t) b].on)
            continue;
        const auto p = nodePosition (b);
        const auto colour = bandColour (b);
        if (b == selectedBand || b == hoverBand)
        {
            g.setColour (colour.withAlpha (0.25f));
            g.fillEllipse (p.x - 15.0f, p.y - 15.0f, 30.0f, 30.0f);
        }
        g.setColour (colour);
        g.fillEllipse (p.x - nodeRadius, p.y - nodeRadius, 2 * nodeRadius, 2 * nodeRadius);
        g.setColour (b == selectedBand ? ink : juce::Colours::black.withAlpha (0.5f));
        g.drawEllipse (p.x - nodeRadius, p.y - nodeRadius, 2 * nodeRadius, 2 * nodeRadius, b == selectedBand ? 2.0f : 1.0f);
        g.setColour (juce::Colours::black.withAlpha (0.8f));
        g.setFont (mono (9.0f, true));
        g.drawText (juce::String (b + 1), juce::Rectangle<float> (p.x - nodeRadius, p.y - nodeRadius, 2 * nodeRadius, 2 * nodeRadius),
                    juce::Justification::centred);
    }

    // Speaker square on the selected node
    if (const auto speaker = speakerArea(); ! speaker.isEmpty())
        drawSpeaker (g, speaker, listening >= 0 && listening == selectedBand, bandColour (selectedBand));

    // Readout for the hovered / dragged band
    const int readoutBand = dragBand >= 0 ? dragBand : hoverBand;
    if (readoutBand >= 0 && bands[(size_t) readoutBand].on)
    {
        const auto& band = bands[(size_t) readoutBand];
        juce::String text = formatHz (band.frequency);
        if (dsp::eqBandHasGain (band.type)) text << "   " << (band.gainDb > 0 ? "+" : "") << juce::String (band.gainDb, 1) << " dB";
        text << "   Q " << juce::String (band.q, 2);
        const auto p = nodePosition (readoutBand);
        auto box = juce::Rectangle<float> (180.0f, 20.0f).withCentre ({ p.x, p.y + 28.0f });
        box = box.constrainedWithin (area.reduced (4.0f));
        g.setColour (background);
        g.fillRect (box);
        g.setColour (bandColour (readoutBand));
        g.drawRect (box, 1.0f);
        g.setColour (ink);
        g.setFont (mono (10.0f));
        g.drawText (text.toUpperCase(), box, juce::Justification::centred);
    }

    if (! anyOn)
    {
        g.setColour (inkMuted());
        g.setFont (mono (11.0f));
        g.drawText ("DOUBLE-CLICK THE CURVE TO ADD A BAND", area, juce::Justification::centred);
    }

    // Strip
    g.setColour (inkFaint());
    g.drawRect (stripArea.toFloat(), 1.0f);
    g.setFont (mono (9.0f));
    if (selectedBand < 0)
    {
        g.setColour (inkMuted());
        g.drawText ("SELECT A BAND TO EDIT IT", stripArea.withTrimmedRight (90).reduced (10, 0), juce::Justification::centredLeft);
    }
    else
    {
        g.setColour (bandColour (selectedBand));
        g.fillRect (stripArea.withWidth (4));
        g.setFont (mono (11.0f, true));
        g.drawText ("BAND " + juce::String (selectedBand + 1), bandLabel, juce::Justification::centredLeft);
        g.setColour (inkMuted());
        g.setFont (mono (9.0f));
        g.drawText ("FREQ", freqLabel, juce::Justification::centred);
        g.drawText ("GAIN", gainLabel, juce::Justification::centred);
        g.drawText ("Q", qLabel, juce::Justification::centred);
    }
    g.setColour (inkMuted());
    g.setFont (mono (9.0f));
    g.drawText ("OUTPUT", outputLabel, juce::Justification::centred);
}

void EqView::resized()
{
    const auto area = plotArea().toNearestInt();
    stripArea = juce::Rectangle<int> (area.getX(), area.getBottom() + 6, area.getWidth(), stripHeight);

    auto s = stripArea.reduced (10, 4);
    auto out = s.removeFromRight (76);
    outputLabel = out.removeFromTop (12);
    outputKnob.setBounds (out);

    bandLabel = s.removeFromLeft (64);
    auto typeColumn = s.removeFromLeft (118);
    typeBox.setBounds (typeColumn.removeFromTop (typeColumn.getHeight() / 2).reduced (0, 3));
    slopeBox.setBounds (typeColumn.reduced (0, 3));
    s.removeFromLeft (8);

    for (auto [k, l] : { std::pair<juce::Slider*, juce::Rectangle<int>*> { &freqKnob, &freqLabel }, { &gainKnob, &gainLabel }, { &qKnob, &qLabel } })
    {
        auto c = s.removeFromLeft (70);
        *l = c.removeFromTop (12);
        k->setBounds (c);
    }
    s.removeFromLeft (8);
    listenButton.setBounds (s.removeFromLeft (76).withSizeKeepingCentre (76, 26));
    s.removeFromLeft (6);
    removeButton.setBounds (s.removeFromLeft (76).withSizeKeepingCentre (76, 26));
}

//==============================================================================
void EqView::mouseDown (const juce::MouseEvent& e)
{
    // Speaker square: toggle listening on the selected band
    if (speakerArea().contains (e.position))
    {
        listenLatched = ! (eq != nullptr && eq->getListenBand() == selectedBand);
        updateListen();
        repaint();
        return;
    }

    const int band = bandAt (e.position);
    if (e.mods.isPopupMenu())
    {
        if (band >= 0)
        {
            selectBand (band);
            showBandMenu (band);
        }
        return;
    }

    if (band != selectedBand)
    {
        // Listening follows the selection when it was latched
        const bool keepListening = listenLatched;
        selectBand (band);
        listenLatched = keepListening && band >= 0;
        updateListen();
    }

    if (band >= 0 && e.mods.isAltDown())
    {
        heldListenBand = band;   // Alt + hold: listen while the button is down
        updateListen();
    }
    if (band >= 0)
    {
        dragBand = band;
        dragStart = e.position;
        dragStartBand = eq->getBand (band);
        beginDragGesture (band);
    }
}

void EqView::mouseDrag (const juce::MouseEvent& e)
{
    if (dragBand < 0 || eq == nullptr)
        return;

    // Shift = fine adjustment (a quarter of the movement)
    const float scale = e.mods.isShiftDown() ? 0.25f : 1.0f;
    const auto delta = (e.position - dragStart) * scale;
    const float startX = freqToX (dragStartBand.frequency);
    setBandParam (dragBand, EQ::BandFreq, juce::jlimit (20.0f, 20000.0f, xToFreq (startX + delta.x)));

    if (dsp::eqBandHasGain (dragStartBand.type))
        setBandParam (dragBand, EQ::BandGain, juce::jlimit (-24.0f, 24.0f, yToGain (gainToY (dragStartBand.gainDb) + delta.y)));
    else
        setBandParam (dragBand, EQ::BandQ, juce::jlimit (0.1f, 18.0f, dragStartBand.q * std::exp2 (-delta.y / 40.0f)));
}

void EqView::mouseUp (const juce::MouseEvent&)
{
    endDragGesture();
    dragBand = -1;
    if (heldListenBand >= 0)
    {
        heldListenBand = -1;
        updateListen();
    }
    repaint();
}

void EqView::mouseMove (const juce::MouseEvent& e)
{
    const int band = bandAt (e.position);
    const bool overSpeaker = speakerArea().contains (e.position);
    if (band != hoverBand)
    {
        hoverBand = band;
        repaint();
    }
    setMouseCursor (overSpeaker ? juce::MouseCursor::PointingHandCursor
                                : (band >= 0 ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::CrosshairCursor));
}

void EqView::mouseExit (const juce::MouseEvent&)
{
    hoverBand = -1;
    repaint();
}

void EqView::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (eq == nullptr || ! plotArea().contains (e.position) || speakerArea().contains (e.position))
        return;

    if (const int band = bandAt (e.position); band >= 0)
    {
        setBandParam (band, EQ::BandOn, 0.0f);   // double-click a node: remove it
        selectBand (-1);
        return;
    }

    for (int b = 0; b < EQ::numBands; ++b)
    {
        if (eq->getBand (b).on)
            continue;

        // New band where the user clicked: cuts at the extremes, bells elsewhere
        const float hz = juce::jlimit (20.0f, 20000.0f, xToFreq (e.position.x));
        const auto type = hz < 35.0f ? EqBandType::LowCut : (hz > 16000.0f ? EqBandType::HighCut : EqBandType::Bell);
        setBandParam (b, EQ::BandType, (float) type);
        setBandParam (b, EQ::BandFreq, hz);
        setBandParam (b, EQ::BandGain, type == EqBandType::Bell ? juce::jlimit (-24.0f, 24.0f, yToGain (e.position.y)) : 0.0f);
        setBandParam (b, EQ::BandQ, type == EqBandType::Bell ? 1.0f : 0.7071f);
        setBandParam (b, EQ::BandOn, 1.0f);
        selectBand (b);
        return;
    }
}

void EqView::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    const int band = bandAt (e.position) >= 0 ? bandAt (e.position) : selectedBand;
    if (band < 0 || eq == nullptr)
        return;
    const float q = eq->getBand (band).q * std::exp2 (wheel.deltaY * (e.mods.isShiftDown() ? 0.5f : 2.0f));
    setBandParam (band, EQ::BandQ, juce::jlimit (0.1f, 18.0f, q));
}

void EqView::showBandMenu (int band)
{
    const auto current = eq->getBand (band);
    juce::PopupMenu menu;
    menu.addSectionHeader ("BAND " + juce::String (band + 1));
    const char* types[] = { "Bell", "Low Shelf", "High Shelf", "Low Cut", "High Cut", "Notch", "Band Pass" };
    for (int t = 0; t < 7; ++t)
        menu.addItem (100 + t, types[t], true, (int) current.type == t);
    if (current.type == EqBandType::LowCut || current.type == EqBandType::HighCut)
    {
        juce::PopupMenu slopes;
        const char* names[] = { "12 dB/oct", "24 dB/oct", "36 dB/oct", "48 dB/oct" };
        for (int sl = 0; sl < 4; ++sl)
            slopes.addItem (200 + sl, names[sl], true, current.slope == sl);
        menu.addSubMenu ("Slope", slopes);
    }
    menu.addSeparator();
    menu.addItem (2, "Listen", true, eq->getListenBand() == band);
    menu.addItem (1, "Remove band");

    menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition(),
                        [safe = juce::Component::SafePointer<EqView> (this), band] (int result)
                        {
                            if (safe == nullptr || result == 0) return;
                            if (result == 1)        { safe->setBandParam (band, EQ::BandOn, 0.0f); safe->selectBand (-1); }
                            else if (result == 2)   safe->selectBandAndListen (band, ! (safe->eq != nullptr && safe->eq->getListenBand() == band));
                            else if (result >= 200) safe->setBandParam (band, EQ::BandSlope, (float) (result - 200));
                            else if (result >= 100) safe->setBandParam (band, EQ::BandType, (float) (result - 100));
                        });
}

} // namespace kumdrums
