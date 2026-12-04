// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#include "PluginProcessor.h"
#include "UI/PluginEditor.h"

namespace lindir
{

LindirEQAudioProcessor::LindirEQAudioProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      state(*this)
{
}

LindirEQAudioProcessor::~LindirEQAudioProcessor() = default;

void LindirEQAudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    signalPath.setGainScale(state.getGainScale());
    signalPath.setPhaseInvert(state.isPhaseInverted());
    syncBands(false);
    signalPath.prepare(sampleRate, samplesPerBlock, state.getOutputGainDb());
    signalPath.snapPhase();
    spectrum.prepare(sampleRate);
    setLatencySamples(0);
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

    const auto& output = layouts.getMainOutputChannelSet();
    return output == juce::AudioChannelSet::mono() || output == juce::AudioChannelSet::stereo();
}

void LindirEQAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ignoreUnused(midi);
    juce::ScopedNoDenormals noDenormals;

    const int numSamples = buffer.getNumSamples();

    for (int channel = getTotalNumInputChannels(); channel < getTotalNumOutputChannels(); ++channel)
        buffer.clear(channel, 0, numSamples);

    signalPath.setGainScale(state.getGainScale());
    signalPath.setPhaseInvert(state.isPhaseInverted());
    syncOutputGain(false);
    syncBands(false);

    const bool capture = spectrum.isCapturing();

    if (state.isBypassed())
    {
        // Reported latency is zero, so bypass leaves the input buffer untouched.
        signalPath.snapOutputGain();

        if (capture)
            spectrum.pushDry(buffer);

        return;
    }

    if (capture)
        spectrum.pushPre(buffer);

    signalPath.process(buffer);

    if (capture)
        spectrum.pushPost(buffer);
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
double LindirEQAudioProcessor::getTailLengthSeconds() const { return 0.0; }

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
    signalPath.snapPhase();
    syncOutputGain(true);
    syncBands(true);

    if (auto* editor = dynamic_cast<PluginEditor*>(getActiveEditor()))
        editor->applySavedSize();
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
