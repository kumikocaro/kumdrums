#pragma once

#include "Theme.h"
#include "Engine/ParametricEq.h"

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>

namespace kumdrums
{

/**
    Graphic editor for a channel's 8-band parametric EQ (ported from KumAmp):

    - Frequency response over a live analyser (pre-EQ outline, post-EQ fill),
      log 10 Hz .. 30 kHz, +-18 dB.
    - Band nodes: drag = frequency / gain (Q for cuts, notch, band pass),
      wheel = Q, Shift = fine, double-click empty space = new band,
      double-click a node = remove, right-click = type / slope / remove.
    - Listen: the selected node gets a small speaker square; clicking it
      plays only the region that band works on, on this drum alone (the
      rest of the kit, overheads and room go silent). Alt + click-and-hold a
      node does the same while held.
    - Strip below: type, slope, FREQ / GAIN / Q, listen, remove, OUTPUT.
    The curve is computed with the same design code that runs the audio.
*/
class EqView final : public juce::Component,
                     public juce::SettableTooltipClient,
                     private juce::Timer
{
public:
    explicit EqView (juce::AudioProcessorValueTreeState& state);
    ~EqView() override;

    /** The channel to edit (eq: that channel's EQ in the processor). */
    void setChannel (ParametricEq* eq, int channel);

    static juce::Colour bandColour (int band);

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void visibilityChanged() override;

    int getSelectedBand() const noexcept { return selectedBand; }
    bool isListening() const noexcept    { return eq != nullptr && eq->getListenBand() >= 0; }

    /** Selects a band and latches listening on it (tools / tests). */
    void selectBandAndListen (int band, bool listen);

private:
    static constexpr int fftOrder = 12, fftSize = 1 << fftOrder;
    using Spectrum = std::array<float, fftSize / 2 + 1>;

    void timerCallback() override;

    juce::Rectangle<float> plotArea() const;
    float freqToX (float hz) const;
    float xToFreq (float x) const;
    float gainToY (float db) const;
    float yToGain (float y) const;
    static constexpr float dbRange = 18.0f;
    juce::Point<float> nodePosition (int band) const;
    juce::Rectangle<float> speakerArea() const;   // listen square next to the selected node
    int bandAt (juce::Point<float> position) const;

    juce::RangedAudioParameter* param (int band, ParametricEq::BandParam p) const;
    void setBandParam (int band, ParametricEq::BandParam p, float value);
    void beginDragGesture (int band);
    void endDragGesture();

    void updateListen();
    void releaseListen();
    void selectBand (int band);
    void showBandMenu (int band);
    void updateSpectrum (const ParametricEq::Ring& ring, Spectrum& smoothed);
    juce::Path spectrumPath (const Spectrum& spectrum, bool closed) const;
    static void drawSpeaker (juce::Graphics&, juce::Rectangle<float> box, bool on, juce::Colour colour);

    juce::AudioProcessorValueTreeState& state;
    ParametricEq* eq = nullptr;
    int channel = -1;

    juce::dsp::FFT fft { fftOrder };
    juce::dsp::WindowingFunction<float> window { (size_t) fftSize, juce::dsp::WindowingFunction<float>::hann };
    std::array<float, fftSize * 2> fftBuffer {};
    Spectrum preSpectrum {}, postSpectrum {};

    int selectedBand = -1, hoverBand = -1, dragBand = -1;
    int heldListenBand = -1;       // Alt + click-and-hold
    bool listenLatched = false;    // speaker square / strip button
    bool ownsListen = false;       // this view set the EQ's listen band
    juce::Point<float> dragStart;
    dsp::EqBand dragStartBand;

    // Strip for the selected band
    juce::ComboBox typeBox, slopeBox;
    juce::Slider freqKnob, gainKnob, qKnob, outputKnob;
    juce::TextButton listenButton { "LISTEN" }, removeButton { "REMOVE" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> freqAttachment, gainAttachment, qAttachment, outputAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> typeAttachment, slopeAttachment;
    juce::Rectangle<int> stripArea, freqLabel, gainLabel, qLabel, outputLabel, bandLabel;
};

} // namespace kumdrums
