#include "SampleSource.h"

namespace kumdrums
{

SampleSource::SampleSource (int sourceId, juce::File f)
    : id (sourceId), file (std::move (f))
{
}

static std::unique_ptr<juce::AudioFormatReader> openReader (juce::AudioFormatManager& formats, const juce::File& file,
                                                           juce::String& error)
{
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));

    if (reader == nullptr)
        error = "Cannot open audio file: " + file.getFullPathName();
    else if (reader->numChannels == 0 || reader->lengthInSamples <= 0)
    {
        error = "Empty audio file: " + file.getFullPathName();
        reader.reset();
    }

    return reader;
}

bool SampleSource::probe (juce::AudioFormatManager& formats, juce::String& error)
{
    auto reader = openReader (formats, file, error);

    if (reader == nullptr)
        return false;

    numChannels    = (int) reader->numChannels;
    lengthInFrames = reader->lengthInSamples;
    sampleRate     = reader->sampleRate;
    probed = true;
    return true;
}

bool SampleSource::load (juce::AudioFormatManager& formats, int preloadFrames, juce::String& error)
{
    loaded = false;

    auto reader = openReader (formats, file, error);

    if (reader == nullptr)
        return false;

    numChannels    = (int) reader->numChannels;
    lengthInFrames = reader->lengthInSamples;
    sampleRate     = reader->sampleRate;
    probed = true;

    const int headLength = (int) std::min<int64_t> (lengthInFrames, (int64_t) juce::jmax (0, preloadFrames));
    head.setSize (numChannels, headLength, false, true, false);

    if (headLength > 0
        && ! reader->read (head.getArrayOfWritePointers(), numChannels, 0, headLength))
    {
        error = "Read error in: " + file.getFullPathName();
        return false;
    }

    loaded = true;
    return true;
}

} // namespace kumdrums
