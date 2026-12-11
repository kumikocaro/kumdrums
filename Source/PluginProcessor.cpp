#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace kumdrums
{

static const juce::Identifier kitPathProperty ("kitPath");
static const juce::Identifier stateVersionProperty ("stateVersion");
static const juce::Identifier kitPiecesType ("KitPieces");   // kit builder: slot id -> kit file

// 2: the MIDI map defaults to Superior Drummer 3 (version 1 saved "Kit", which leaves
//    most Superior Drummer notes silent); older states are moved to the new default.
static constexpr int currentStateVersion = 2;

juce::AudioProcessor::BusesProperties KumDrumsAudioProcessor::makeBuses()
{
    return BusesProperties()
        .withOutput (getBusName (kumdrums::Bus::Direct),    juce::AudioChannelSet::stereo(), true)
        .withOutput (getBusName (kumdrums::Bus::Overheads), juce::AudioChannelSet::stereo(), false)
        .withOutput (getBusName (kumdrums::Bus::Room),      juce::AudioChannelSet::stereo(), false);
}

juce::AudioProcessorValueTreeState::ParameterLayout KumDrumsAudioProcessor::createParameterLayout()
{
    using namespace juce;

    auto gain = [] (const char* id, const char* name, float defaultDb = 0.0f)
    {
        NormalisableRange<float> range (-60.0f, 12.0f, 0.1f);
        range.setSkewForCentre (-12.0f);

        return std::make_unique<AudioParameterFloat> (
            ParameterID { id, 1 }, name, range, defaultDb,
            AudioParameterFloatAttributes()
                .withLabel ("dB")
                .withStringFromValueFunction ([] (float v, int) { return v <= -60.0f ? String ("-inf") : String (v, 1); }));
    };

    AudioProcessorValueTreeState::ParameterLayout layout;
    // -6 dB: multi-mic kits summed into one stereo pair peak above 0 dBFS at unity
    layout.add (gain (ParamID::master, "Master", -6.0f));
    layout.add (gain (ParamID::direct, "Direct"));
    layout.add (gain (ParamID::overheads, "Overheads"));
    layout.add (gain (ParamID::room, "Room"));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { ParamID::mixToMain, 1 }, "Mix to main", false));
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { ParamID::midiMap, 1 }, "MIDI map",
                                                        StringArray { getMidiMapPresetName (MidiMapPreset::Kit),
                                                                      getMidiMapPresetName (MidiMapPreset::GeneralMidi),
                                                                      getMidiMapPresetName (MidiMapPreset::SuperiorDrummer3) },
                                                        (int) MidiMapPreset::SuperiorDrummer3));

    PieceControls::addParameters (layout);
    MasterBus::addParameters (layout);
    ChannelMixer::addParameters (layout);
    return layout;
}

KumDrumsAudioProcessor::KumDrumsAudioProcessor()
    : AudioProcessor (makeBuses()),
      parameters (*this, nullptr, "KumDrumsState", createParameterLayout()),
      loader ([this] (std::unique_ptr<KitModel> kit) { installKit (std::move (kit)); })
{
    masterParam    = parameters.getRawParameterValue (ParamID::master);
    mixToMainParam = parameters.getRawParameterValue (ParamID::mixToMain);
    midiMapParam   = parameters.getRawParameterValue (ParamID::midiMap);
    channelMixer.bindParameters (parameters);
    pieceControls.bind (parameters);
    masterBus.bindParameters (parameters);
    parameters.state.setProperty (stateVersionProperty, currentStateVersion, nullptr);

    // A freshly installed kit is loaded right away (on the message thread: it touches the state)
    installer.onInstalled = [this] (const juce::File& kit)
    {
        if (kit.existsAsFile())
            juce::MessageManager::callAsync ([this, kit] { loadKit (kit); });
    };

    // Give the host a moment to restore a saved session before falling back to the default kit
    if (autoLoadDefaultKit)
        autoLoader.startTimer (500);
    busGainParams  = { parameters.getRawParameterValue (ParamID::direct),
                       parameters.getRawParameterValue (ParamID::overheads),
                       parameters.getRawParameterValue (ParamID::room) };
}

KumDrumsAudioProcessor::~KumDrumsAudioProcessor()
{
    autoLoader.stopTimer();
    installer.onInstalled = nullptr;
}

//==============================================================================
void KumDrumsAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    const juce::ScopedLock sl (engineLock);

    maxBlockSize = juce::jmax (32, samplesPerBlock);
    engine.prepare (sampleRate, maxBlockSize, engineConfig);

    mixBuffer.setSize (2 * numBuses, maxBlockSize);
    channelMixer.prepare (sampleRate, maxBlockSize);
    masterBus.prepare (sampleRate, maxBlockSize);
    chunkMidi.ensureSize (4096);
    combinedMidi.ensureSize (8192);

    // Start at the current settings (no fade-in from silence on the first block)
    const float master = juce::Decibels::decibelsToGain (masterParam->load(), -60.0f);
    for (size_t b = 0; b < (size_t) numBuses; ++b)
    {
        busGains[b].reset (sampleRate, 0.02);
        busGains[b].setCurrentAndTargetValue ((b == 0 ? 1.0f : master) * juce::Decibels::decibelsToGain (busGainParams[b]->load(), -60.0f));
    }
}

void KumDrumsAudioProcessor::releaseResources()
{
    const juce::ScopedLock sl (engineLock);
    engine.releaseResources();
}

bool KumDrumsAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    for (auto& in : layouts.inputBuses)
        if (! in.isDisabled())
            return false;

    if (layouts.outputBuses.isEmpty() || layouts.getMainOutputChannelSet() != juce::AudioChannelSet::stereo())
        return false;

    for (int i = 1; i < layouts.outputBuses.size(); ++i)
    {
        const auto& set = layouts.outputBuses.getReference (i);
        if (! set.isDisabled() && set != juce::AudioChannelSet::stereo())
            return false;
    }

    return true;
}

int KumDrumsAudioProcessor::getBusChannel (int bus) const noexcept
{
    if (bus >= getBusCount (false))
        return -1;

    const auto* b = getBus (false, bus);
    if (b == nullptr || ! b->isEnabled() || b->getNumberOfChannels() < 2)
        return -1;

    return getChannelIndexInProcessBlockBuffer (false, bus, 0);
}

void KumDrumsAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;

    const int numSamples = buffer.getNumSamples();
    buffer.clear();

    if (maxBlockSize == 0 || mixBuffer.getNumSamples() == 0)
        return;

    const float master = juce::Decibels::decibelsToGain (masterParam->load(), -60.0f);

    // Where each bus lands in the host buffer (missing -> Direct)
    const bool mixToMain = mixToMainParam->load() >= 0.5f;
    std::array<int, numBuses> destination {};
    const int mainChannel = getBusChannel (0);

    for (int b = 0; b < numBuses; ++b)
    {
        const int ch = mixToMain ? -1 : getBusChannel (b);
        destination[(size_t) b] = (ch >= 0 && ch + 1 < buffer.getNumChannels()) ? ch : mainChannel;
    }

    // Bus gain targets. What lands on the main output gets the master fader in the master
    // bus (after its EQ / comp / sat); buses on their own outputs get it here.
    for (size_t b = 0; b < (size_t) numBuses; ++b)
        busGains[b].setTargetValue ((destination[b] == mainChannel ? 1.0f : master)
                                    * juce::Decibels::decibelsToGain (busGainParams[b]->load(), -60.0f));

    if (mainChannel < 0 || mainChannel + 1 >= buffer.getNumChannels())
        return;

    engine.getVoices().setMidiMapPreset ((int) midiMapParam->load());
    pieceControls.apply (engine.getVoices());

    // Hits played on the GUI go straight to their instrument, at the start of the block
    uiHitFifo.read (uiHitFifo.getNumReady()).forEach ([this] (int index)
    {
        const auto [instrument, velocity] = uiHits[(size_t) index];
        engine.getVoices().playInstrument (instrument, velocity);
    });

    combinedMidi.clear();
    combinedMidi.addEvents (midi, 0, numSamples, 0);

    // Render in chunks that fit the mix buffer (hosts may exceed the prepared size)
    for (int pos = 0; pos < numSamples;)
    {
        const int n = juce::jmin (maxBlockSize, numSamples - pos);
        const juce::MidiBuffer* chunk = &combinedMidi;

        if (pos != 0 || n != numSamples)
        {
            chunkMidi.clear();
            chunkMidi.addEvents (combinedMidi, pos, n, -pos);
            chunk = &chunkMidi;
        }

        mixBuffer.clear (0, n);
        channelMixer.clear (n);

        BusOutputs outputs;
        for (int b = 0; b < numBuses; ++b)
        {
            outputs.left[(size_t) b]  = mixBuffer.getWritePointer (2 * b);
            outputs.right[(size_t) b] = mixBuffer.getWritePointer (2 * b + 1);
        }
        for (int c = 0; c < numChannels; ++c)
        {
            outputs.channelLeft[(size_t) c]  = channelMixer.getChannelLeft (c);
            outputs.channelRight[(size_t) c] = channelMixer.getChannelRight (c);

            for (auto bus : { kumdrums::Bus::Overheads, kumdrums::Bus::Room })
            {
                outputs.pieceLeft[(size_t) c][(size_t) bus]  = channelMixer.getPieceBusLeft (c, bus);
                outputs.pieceRight[(size_t) c][(size_t) bus] = channelMixer.getPieceBusRight (c, bus);
            }
        }

        engine.process (outputs, *chunk, n);

        // Per-piece strips (EQ, comp, sat, send) into Direct; each piece's overheads / room into
        // their buses (mute / solo act on every mic of the drum); reverb
        float* busLeft[numBuses];
        float* busRight[numBuses];
        for (int b = 0; b < numBuses; ++b)
        {
            busLeft[b]  = mixBuffer.getWritePointer (2 * b);
            busRight[b] = mixBuffer.getWritePointer (2 * b + 1);
        }
        channelMixer.process (busLeft, busRight, n);

        for (int b = 0; b < numBuses; ++b)
        {
            auto& g = busGains[(size_t) b];
            const float start = g.getCurrentValue();
            const float end = g.skip (n);
            const int dest = destination[(size_t) b];

            for (int side = 0; side < 2; ++side)
                buffer.addFromWithRamp (dest + side, pos, mixBuffer.getReadPointer (2 * b + side), n, start, end);

            // Meter (single writer; the GUI resets it)
            // Main-bound buses get the master fader later, in the master bus: show them with it
            const float peak = juce::jmax (mixBuffer.getMagnitude (2 * b, 0, n), mixBuffer.getMagnitude (2 * b + 1, 0, n))
                             * juce::jmax (start, end) * (dest == mainChannel ? master : 1.0f);
            if (peak > busPeaks[(size_t) b].load (std::memory_order_relaxed))
                busPeaks[(size_t) b].store (peak, std::memory_order_relaxed);
        }

        // Master bus on the main output
        if (mainChannel >= 0)
            masterBus.process (buffer.getWritePointer (mainChannel) + pos, buffer.getWritePointer (mainChannel + 1) + pos, n, master);

        pos += n;
    }
}

//==============================================================================
void KumDrumsAudioProcessor::loadKit (const juce::File& file)
{
    parameters.state.setProperty (kitPathProperty, file.getFullPathName(), nullptr);
    parameters.state.removeChild (parameters.state.getChildWithName (kitPiecesType), nullptr);
    loader.load (getKitRecipe());
}

KitRecipe KumDrumsAudioProcessor::getKitRecipe() const
{
    KitRecipe recipe;
    recipe.base = getKitFile();

    const auto pieces = parameters.state.getChildWithName (kitPiecesType);
    for (int slot = 0; slot < numKitSlots; ++slot)
    {
        const auto path = pieces.getProperty (getKitSlotId (slot)).toString();
        if (juce::File::isAbsolutePath (path))
            recipe.pieces[(size_t) slot] = juce::File (path);
    }
    return recipe;
}

void KumDrumsAudioProcessor::setKitPiece (int slot, const juce::File& kitFile)
{
    if (! juce::isPositiveAndBelow (slot, (int) numKitSlots) || getKitFile() == juce::File())
        return;

    auto pieces = parameters.state.getOrCreateChildWithName (kitPiecesType, nullptr);
    const juce::Identifier id (getKitSlotId (slot));

    if (kitFile == juce::File() || kitFile == getKitFile())
        pieces.removeProperty (id, nullptr);
    else
        pieces.setProperty (id, kitFile.getFullPathName(), nullptr);

    loader.load (getKitRecipe());
}

bool KumDrumsAudioProcessor::loadDefaultKitIfNone()
{
    if (getKitFile() != juce::File() || loader.getStatus() != KitLoader::Status::Idle)
        return true;

    const auto kit = KitLibrary::chooseDefault (KitLibrary::scan());
    if (! kit.existsAsFile())
        return false;

    loadKit (kit);
    return true;
}

juce::File KumDrumsAudioProcessor::getKitFile() const
{
    const auto path = parameters.state.getProperty (kitPathProperty).toString();
    return path.isNotEmpty() ? juce::File (path) : juce::File();
}

void KumDrumsAudioProcessor::triggerInstrument (int instrument, int velocity)
{
    if (instrument < 0)
        return;

    uiHitFifo.write (1).forEach ([&] (int index)
    {
        uiHits[(size_t) index] = { (int16_t) instrument, (uint8_t) juce::jlimit (1, 127, velocity) };
    });
}

KitInfo KumDrumsAudioProcessor::getKitInfo() const
{
    const juce::ScopedLock sl (kitInfoLock);
    return kitInfo;
}

void KumDrumsAudioProcessor::installKit (std::unique_ptr<KitModel> kit)
{
    {
        const juce::ScopedLock sl (kitInfoLock);
        kitInfo = kit != nullptr ? makeKitInfo (*kit) : KitInfo {};
    }
    kitInfoVersion.fetch_add (1);

    // Lock order: never hold engineLock while waiting for the callback lock.
    suspendProcessing (true);   // waits for the current block, then the host outputs silence

    {
        const juce::ScopedLock sl (engineLock);
        engine.setKit (std::move (kit));
    }

    suspendProcessing (false);
}

int KumDrumsAudioProcessor::getNumActiveVoices() const noexcept
{
    return engine.getVoices().getNumActiveVoices();
}

//==============================================================================
void KumDrumsAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = parameters.copyState().createXml())
        copyXmlToBinary (*xml, destData);
}

void KumDrumsAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    const auto xml = getXmlFromBinary (data, sizeInBytes);

    if (xml == nullptr || ! xml->hasTagName (parameters.state.getType()))
        return;

    const auto previousRecipe = getKitRecipe();
    parameters.replaceState (juce::ValueTree::fromXml (*xml));

    // Migrate states saved before the Superior Drummer 3 default
    if ((int) parameters.state.getProperty (stateVersionProperty, 1) < 2)
    {
        auto* map = parameters.getParameter (ParamID::midiMap);
        map->setValueNotifyingHost (map->convertTo0to1 ((float) MidiMapPreset::SuperiorDrummer3));
    }
    parameters.state.setProperty (stateVersionProperty, currentStateVersion, nullptr);

    const auto recipe = getKitRecipe();

    if (recipe.base != juce::File() && (recipe != previousRecipe || loader.getStatus() != KitLoader::Status::Ready))
        loader.load (recipe);
}

juce::AudioProcessorEditor* KumDrumsAudioProcessor::createEditor()
{
    return new KumDrumsAudioProcessorEditor (*this);
}

} // namespace kumdrums

//==============================================================================
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new kumdrums::KumDrumsAudioProcessor();
}
