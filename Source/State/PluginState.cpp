// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#include "PluginState.h"

namespace lindir
{

PluginState::PluginState(juce::AudioProcessor& processor)
    : apvts(processor, nullptr, "LindirEQ", createParameterLayout())
{
    outputGainDb = apvts.getRawParameterValue(ParameterIDs::outputGain);
    bypass = apvts.getRawParameterValue(ParameterIDs::bypass);
}

juce::AudioProcessorValueTreeState::ParameterLayout PluginState::createParameterLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> parameters;

    parameters.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { ParameterIDs::outputGain, 1 },
        "Output Gain",
        juce::NormalisableRange<float> { -24.0f, 24.0f },
        0.0f,
        juce::AudioParameterFloatAttributes().withLabel("dB")));

    parameters.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID { ParameterIDs::bypass, 1 },
        "Bypass",
        false));

    return { parameters.begin(), parameters.end() };
}

float PluginState::getOutputGainDb() const noexcept
{
    return outputGainDb != nullptr ? outputGainDb->load() : 0.0f;
}

bool PluginState::isBypassed() const noexcept
{
    return bypass != nullptr && bypass->load() >= 0.5f;
}

juce::ValueTree PluginState::copyState()
{
    auto state = apvts.copyState();
    state.setProperty("schemaVersion", stateSchemaVersion, nullptr);
    return state;
}

void PluginState::replaceState(const juce::ValueTree& state)
{
    apvts.replaceState(state);
}

} // namespace lindir
