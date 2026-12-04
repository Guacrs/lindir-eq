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
    analyzer = apvts.getRawParameterValue(ParameterIDs::analyzer);
    phaseInvert = apvts.getRawParameterValue(ParameterIDs::phaseInvert);
    gainScale = apvts.getRawParameterValue(ParameterIDs::gainScale);
    displayRange = apvts.getRawParameterValue(ParameterIDs::displayRange);
    noteSnap = apvts.getRawParameterValue(ParameterIDs::noteSnap);
    uiScale = apvts.getRawParameterValue(ParameterIDs::uiScale);
    fullScreen = apvts.getRawParameterValue(ParameterIDs::fullScreen);

    for (int index = 0; index < maxBands; ++index)
    {
        bands[index].enabled = apvts.getRawParameterValue(ParameterIDs::bandId(index, ParameterIDs::enabled));
        bands[index].type = apvts.getRawParameterValue(ParameterIDs::bandId(index, ParameterIDs::type));
        bands[index].frequency = apvts.getRawParameterValue(ParameterIDs::bandId(index, ParameterIDs::frequency));
        bands[index].gain = apvts.getRawParameterValue(ParameterIDs::bandId(index, ParameterIDs::gain));
        bands[index].q = apvts.getRawParameterValue(ParameterIDs::bandId(index, ParameterIDs::q));
        bands[index].slope = apvts.getRawParameterValue(ParameterIDs::bandId(index, ParameterIDs::slope));
        bands[index].solo = apvts.getRawParameterValue(ParameterIDs::bandId(index, ParameterIDs::solo));
        bands[index].placement = apvts.getRawParameterValue(ParameterIDs::bandId(index, ParameterIDs::stereo));
    }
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

    juce::StringArray analyzerNames;

    for (int index = 0; index < analyzerModeCount; ++index)
        analyzerNames.add(analyzerModeNames[index]);

    parameters.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID { ParameterIDs::analyzer, 1 },
        "Analyzer",
        analyzerNames,
        static_cast<int>(AnalyzerMode::both)));

    parameters.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID { ParameterIDs::phaseInvert, 1 },
        "Phase Invert",
        false));

    parameters.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { ParameterIDs::gainScale, 1 },
        "Gain Scale",
        juce::NormalisableRange<float> { gainScaleMin, gainScaleMax },
        gainScaleDefault,
        juce::AudioParameterFloatAttributes().withLabel("%")));

    juce::StringArray rangeNames;
    juce::StringArray scaleNames;

    for (const int range : displayRangeDb)
        rangeNames.add(juce::String(range) + " dB");

    for (const int percent : uiScalePercent)
        scaleNames.add(juce::String(percent) + "%");

    parameters.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID { ParameterIDs::displayRange, 1 },
        "Display Range",
        rangeNames,
        displayRangeDefaultIndex));

    parameters.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID { ParameterIDs::noteSnap, 1 },
        "Note Snap",
        false));

    parameters.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID { ParameterIDs::uiScale, 1 },
        "UI Scale",
        scaleNames,
        0));

    parameters.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID { ParameterIDs::fullScreen, 1 },
        "Full Screen",
        false));

    const auto frequencyRange = juce::NormalisableRange<float> {
        minimumFrequencyHz,
        maximumFrequencyHz,
        [] (float start, float end, float normalised)
        {
            return start * std::pow(end / start, normalised);
        },
        [] (float start, float end, float value)
        {
            return std::log(value / start) / std::log(end / start);
        },
        [] (float start, float end, float value)
        {
            return juce::jlimit(start, end, value);
        }
    };

    const auto qRange = juce::NormalisableRange<float> {
        minimumQ,
        maximumQ,
        [] (float start, float end, float normalised)
        {
            return start * std::pow(end / start, normalised);
        },
        [] (float start, float end, float value)
        {
            return std::log(value / start) / std::log(end / start);
        },
        [] (float start, float end, float value)
        {
            return juce::jlimit(start, end, value);
        }
    };

    const auto typeNames = eqTypeNameList();
    const auto slopeNames = slopeNameList();

    for (int index = 0; index < maxBands; ++index)
    {
        const juce::String label = "Band " + juce::String(index + 1) + " ";

        parameters.push_back(std::make_unique<juce::AudioParameterBool>(
            juce::ParameterID { ParameterIDs::bandId(index, ParameterIDs::enabled), 1 },
            label + "Enabled",
            false));

        parameters.push_back(std::make_unique<juce::AudioParameterChoice>(
            juce::ParameterID { ParameterIDs::bandId(index, ParameterIDs::type), 1 },
            label + "Type",
            typeNames,
            static_cast<int>(EqType::bell)));

        parameters.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID { ParameterIDs::bandId(index, ParameterIDs::frequency), 1 },
            label + "Frequency",
            frequencyRange,
            1000.0f,
            juce::AudioParameterFloatAttributes().withLabel("Hz")));

        parameters.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID { ParameterIDs::bandId(index, ParameterIDs::gain), 1 },
            label + "Gain",
            juce::NormalisableRange<float> { minimumGainDb, maximumGainDb },
            0.0f,
            juce::AudioParameterFloatAttributes().withLabel("dB")));

        parameters.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID { ParameterIDs::bandId(index, ParameterIDs::q), 1 },
            label + "Q",
            qRange,
            1.0f));

        parameters.push_back(std::make_unique<juce::AudioParameterChoice>(
            juce::ParameterID { ParameterIDs::bandId(index, ParameterIDs::slope), 1 },
            label + "Slope",
            slopeNames,
            slopeIndexForDb(12)));

        parameters.push_back(std::make_unique<juce::AudioParameterBool>(
            juce::ParameterID { ParameterIDs::bandId(index, ParameterIDs::solo), 1 },
            label + "Solo",
            false));

        parameters.push_back(std::make_unique<juce::AudioParameterChoice>(
            juce::ParameterID { ParameterIDs::bandId(index, ParameterIDs::stereo), 1 },
            label + "Placement",
            stereoPlacementNameList(),
            static_cast<int>(StereoPlacement::stereo)));
    }

    return { parameters.begin(), parameters.end() };
}

BandTarget PluginState::bandTarget(int index) const noexcept
{
    BandTarget target;

    if (index < 0 || index >= maxBands)
        return target;

    const auto& band = bands[index];

    if (band.enabled != nullptr)
        target.enabled = band.enabled->load() >= 0.5f;

    if (band.type != nullptr)
    {
        const int typeIndex = juce::roundToInt(band.type->load());
        target.type = static_cast<EqType>(juce::jlimit(0, static_cast<int>(EqType::count) - 1, typeIndex));
    }

    if (band.frequency != nullptr)
        target.frequencyHz = band.frequency->load();

    if (band.gain != nullptr)
        target.gainDb = band.gain->load();

    if (band.q != nullptr)
        target.q = band.q->load();

    if (band.slope != nullptr)
        target.slopeIndex = juce::jlimit(0, slopeChoiceCount - 1, juce::roundToInt(band.slope->load()));

    if (band.solo != nullptr)
        target.solo = band.solo->load() >= 0.5f;

    if (band.placement != nullptr)
    {
        const int placementIndex = juce::jlimit(0, stereoPlacementCount - 1, juce::roundToInt(band.placement->load()));
        target.placement = static_cast<StereoPlacement>(placementIndex);
    }

    return target;
}

AnalyzerMode PluginState::getAnalyzerMode() const noexcept
{
    if (analyzer == nullptr)
        return AnalyzerMode::both;

    const int index = juce::jlimit(0, analyzerModeCount - 1, juce::roundToInt(analyzer->load()));
    return static_cast<AnalyzerMode>(index);
}

float PluginState::getOutputGainDb() const noexcept
{
    return outputGainDb != nullptr ? outputGainDb->load() : 0.0f;
}

bool PluginState::isPhaseInverted() const noexcept
{
    return phaseInvert != nullptr && phaseInvert->load() >= 0.5f;
}

float PluginState::getGainScale() const noexcept
{
    const float percent = gainScale != nullptr ? gainScale->load() : gainScaleDefault;
    return percent / 100.0f;
}

int PluginState::getDisplayRangeDb() const noexcept
{
    if (displayRange == nullptr)
        return displayRangeDb[displayRangeDefaultIndex];

    const int index = juce::jlimit(0, displayRangeCount - 1, juce::roundToInt(displayRange->load()));
    return displayRangeDb[index];
}

bool PluginState::isNoteSnapEnabled() const noexcept
{
    return noteSnap != nullptr && noteSnap->load() >= 0.5f;
}

float PluginState::getUiScale() const noexcept
{
    if (uiScale == nullptr)
        return 1.0f;

    const int index = juce::jlimit(0, uiScaleCount - 1, juce::roundToInt(uiScale->load()));
    return static_cast<float>(uiScalePercent[index]) / 100.0f;
}

bool PluginState::isFullScreen() const noexcept
{
    return fullScreen != nullptr && fullScreen->load() >= 0.5f;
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
