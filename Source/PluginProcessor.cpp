// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#include "PluginProcessor.h"
#include "UI/PluginEditor.h"

namespace lindir
{

LindirEQAudioProcessor::LindirEQAudioProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withInput("Sidechain", juce::AudioChannelSet::stereo(), false)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      state(*this),
      history(state.apvts),
      compare(state.apvts, history),
      activeBand(state.apvts),
      match(state, history)
{
    activeBand.start();
    instanceId = instanceRegistry().add();
    publisher.tick = [this] { publishPicture(); };
    publisher.startTimerHz(5);
}

LindirEQAudioProcessor::~LindirEQAudioProcessor()
{
    publisher.stopTimer();
    instanceRegistry().remove(instanceId);
}

void LindirEQAudioProcessor::updateTrackProperties(const TrackProperties& properties)
{
    {
        const juce::SpinLock::ScopedLockType guard(trackLock);
        trackName = properties.name;
        trackColour = properties.colour;
    }

    publishPicture();
}

juce::String LindirEQAudioProcessor::getTrackName() const
{
    const juce::SpinLock::ScopedLockType guard(trackLock);
    return trackName;
}

void LindirEQAudioProcessor::publishPicture()
{
    InstanceRegistry::Picture picture;
    picture.id = instanceId;

    {
        const juce::SpinLock::ScopedLockType guard(trackLock);
        picture.name = trackName.isNotEmpty() ? trackName : "Lindir EQ " + juce::String(instanceId);
        picture.colour = trackColour;
    }

    for (int index = 0; index < maxBands; ++index)
        picture.bands[static_cast<size_t>(index)] = state.bandTarget(index);

    picture.gainScale = state.getGainScale();
    picture.sampleRate = getSampleRate() > 1000.0 ? getSampleRate() : 48000.0;

    // The spectrum is only live while this instance is capturing, which is
    // while its editor shows the analyzer or listens for a match.
    if (spectrum.isCapturing())
    {
        const float* post = spectrum.postDecibels();

        for (int bin = 0; bin < InstanceRegistry::spectrumBins && bin < SpectrumTap::displayBins; ++bin)
            picture.spectrumDb[static_cast<size_t>(bin)] = post[bin];

        picture.hasSpectrum = true;
    }

    instanceRegistry().publish(picture);
}

void LindirEQAudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    // One SignalPath per channel group of the current layout. First, so the
    // settings below reach every group.
    signalPath.configure(getBusesLayout().getMainOutputChannelSet());

    signalPath.setGainScale(state.getGainScale());
    signalPath.setPhaseInvert(state.isPhaseInverted());
    signalPath.setProcessingMode(state.getProcessingMode(), true);
    signalPath.setLinearQuality(state.getLinearQuality(), true);
    signalPath.setAutoGainEnabled(state.isAutoGainEnabled());
    signalPath.setCharacter(state.getCharacter());
    syncBands(false);
    signalPath.prepare(sampleRate, samplesPerBlock, state.getOutputGainDb(), state.getProcessingMode());
    signalPath.snapPhase();
    spectrum.prepare(sampleRate);
    setLatencySamples(signalPath.latencySamples());
}

void LindirEQAudioProcessor::releaseResources()
{
    signalPath.reset();
    spectrum.reset();
}

bool LindirEQAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    if (layouts.getMainInputChannelSet() != layouts.getMainOutputChannelSet())
        return false;

    // Mono, stereo, and surround up to 7.1.4, named or discrete.
    if (! isSupportedMainLayout(layouts.getMainOutputChannelSet()))
        return false;

    if (layouts.inputBuses.size() <= 1)
        return true;

    const auto& sidechain = layouts.getChannelSet(true, 1);
    return sidechain.isDisabled()
        || sidechain == juce::AudioChannelSet::mono()
        || sidechain == juce::AudioChannelSet::stereo();
}

bool LindirEQAudioProcessor::isSidechainConnected() const noexcept
{
    if (getBusCount(true) < 2)
        return false;

    const auto* bus = getBus(true, 1);
    return bus != nullptr && bus->isEnabled() && bus->getNumberOfChannels() > 0;
}

void LindirEQAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ignoreUnused(midi);
    juce::ScopedNoDenormals noDenormals;

    bool playing = false;

    if (auto* head = getPlayHead())
        if (const auto position = head->getPosition())
            playing = position->getIsPlaying();

    hostPlaying.store(playing, std::memory_order_relaxed);

    const int numSamples = buffer.getNumSamples();
    auto main = getBusBuffer(buffer, true, 0);
    auto output = getBusBuffer(buffer, false, 0);

    for (int channel = main.getNumChannels(); channel < output.getNumChannels(); ++channel)
        output.clear(channel, 0, numSamples);

    juce::AudioBuffer<float> sidechain;
    const bool sidechainOn = isSidechainConnected();

    if (sidechainOn)
    {
        const int offset = getChannelIndexInProcessBlockBuffer(true, 1, 0);
        const int count = getChannelCountOfBus(true, 1);

        if (offset >= 0 && count > 0 && buffer.getNumChannels() >= offset + count)
            sidechain = getBusBuffer(buffer, true, 1);
    }

    const juce::AudioBuffer<float>* sidechainBuffer = sidechain.getNumChannels() > 0 ? &sidechain : nullptr;

    signalPath.setGainScale(state.getGainScale());
    signalPath.setPhaseInvert(state.isPhaseInverted());
    signalPath.setProcessingMode(state.getProcessingMode(), false);
    signalPath.setLinearQuality(state.getLinearQuality(), false);
    signalPath.setCharacter(state.getCharacter());
    signalPath.setAutoGainEnabled(state.isAutoGainEnabled());
    syncOutputGain(false);
    syncBands(false);

    if (getLatencySamples() != signalPath.latencySamples())
        setLatencySamples(signalPath.latencySamples());

    const bool capture = spectrum.isCapturing();

    if (state.isBypassed())
    {
        // Zero Latency leaves the buffer untouched. Natural Phase and Linear
        // Phase delay the dry signal by the latency the host is compensating.
        signalPath.snapOutputGain();
        signalPath.snapAutoGain();

        if (capture)
            spectrum.pushDry(main);

        signalPath.silenceDynamicMeter();
        signalPath.processBypassed(main);
        meter.process(main);
        return;
    }

    if (capture)
    {
        spectrum.pushPre(main);

        if (sidechainBuffer != nullptr)
            spectrum.pushSidechain(*sidechainBuffer);
    }

    signalPath.process(main, sidechainBuffer);
    meter.process(main);

    if (capture)
        spectrum.pushPost(main);
}

void LindirEQAudioProcessor::reset()
{
    signalPath.reset();
    spectrum.reset();
}

juce::AudioProcessorEditor* LindirEQAudioProcessor::createEditor()
{
    return new PluginEditor(*this);
}

bool LindirEQAudioProcessor::hasEditor() const
{
    return true;
}

const juce::String LindirEQAudioProcessor::getName() const
{
    return "Lindir EQ";
}

bool LindirEQAudioProcessor::acceptsMidi() const { return false; }
bool LindirEQAudioProcessor::producesMidi() const { return false; }
bool LindirEQAudioProcessor::isMidiEffect() const { return false; }
double LindirEQAudioProcessor::getTailLengthSeconds() const
{
    const double rate = getSampleRate();
    const int latency = getLatencySamples();

    if (rate < 1000.0 || latency <= 0)
        return 0.0;

    // The symmetric FIR rings for as long as the reported delay after the
    // host has already accounted for that delay.
    return static_cast<double>(latency) / rate;
}

int LindirEQAudioProcessor::getNumPrograms() { return 1; }
int LindirEQAudioProcessor::getCurrentProgram() { return 0; }
void LindirEQAudioProcessor::setCurrentProgram(int) {}
const juce::String LindirEQAudioProcessor::getProgramName(int) { return "Default"; }
void LindirEQAudioProcessor::changeProgramName(int, const juce::String&) {}

void LindirEQAudioProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    if (auto xml = state.copyState().createXml())
        copyXmlToBinary(*xml, destData);
}

void LindirEQAudioProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    if (data == nullptr || sizeInBytes <= 0)
        return;

    const std::unique_ptr<juce::XmlElement> xml(getXmlFromBinary(data, sizeInBytes));

    if (xml == nullptr || ! xml->hasTagName(state.apvts.state.getType()))
        return;

    state.replaceState(juce::ValueTree::fromXml(*xml));
    signalPath.setGainScale(state.getGainScale());
    signalPath.setPhaseInvert(state.isPhaseInverted());
    signalPath.setProcessingMode(state.getProcessingMode(), true);
    signalPath.setLinearQuality(state.getLinearQuality(), true);
    signalPath.setAutoGainEnabled(state.isAutoGainEnabled());
    signalPath.setCharacter(state.getCharacter());
    signalPath.snapPhase();
    syncOutputGain(true);
    syncBands(true);
    signalPath.snapAutoGain();
    history.requestReset();
    activeBand.relink();

    if (getLatencySamples() != signalPath.latencySamples())
        setLatencySamples(signalPath.latencySamples());

    if (auto* editor = dynamic_cast<PluginEditor*>(getActiveEditor()))
        editor->applySavedSize();
}

namespace
{
const juce::Identifier presetNameProperty { "presetName" };
}

bool LindirEQAudioProcessor::loadPreset(const juce::String& name)
{
    const auto snapshot = presets.load(name);

    if (! snapshot.isValid())
        return false;

    history.commitNow();
    StateSnapshot::apply(state.apvts, snapshot);
    history.commitNow();
    state.apvts.state.setProperty(presetNameProperty, name.trim(), nullptr);
    return true;
}

bool LindirEQAudioProcessor::savePreset(const juce::String& name)
{
    if (! presets.save(name, StateSnapshot::capture(state.apvts)))
        return false;

    state.apvts.state.setProperty(presetNameProperty, name.trim(), nullptr);
    return true;
}

void LindirEQAudioProcessor::loadDefaultState()
{
    history.commitNow();
    StateSnapshot::apply(state.apvts, juce::ValueTree(StateSnapshot::type));
    history.commitNow();
    state.apvts.state.removeProperty(presetNameProperty, nullptr);
}

juce::String LindirEQAudioProcessor::getPresetName() const
{
    return state.apvts.state.getProperty(presetNameProperty).toString();
}

juce::AudioProcessorParameter* LindirEQAudioProcessor::getBypassParameter() const
{
    return state.apvts.getParameter(ParameterIDs::bypass);
}

void LindirEQAudioProcessor::syncOutputGain(bool snap) noexcept
{
    signalPath.setOutputGainDecibels(state.getOutputGainDb());

    if (snap)
        signalPath.snapOutputGain();
}

void LindirEQAudioProcessor::syncBands(bool snap) noexcept
{
    for (int index = 0; index < maxBands; ++index)
        signalPath.setBandTarget(index, state.bandTarget(index));

    if (snap)
        signalPath.snapBands();
}

} // namespace lindir
