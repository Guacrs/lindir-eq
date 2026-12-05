// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#include "PluginState.h"

#include "DSP/ChannelGroups.h"

namespace lindir
{

PluginState::PluginState(juce::AudioProcessor& processor)
    : apvts(processor, nullptr, "LindirEQ", createParameterLayout())
{
    outputGainDb = apvts.getRawParameterValue(ParameterIDs::outputGain);
    autoGain = apvts.getRawParameterValue(ParameterIDs::autoGain);
    bypass = apvts.getRawParameterValue(ParameterIDs::bypass);
    analyzer = apvts.getRawParameterValue(ParameterIDs::analyzer);
    sidechainTrace = apvts.getRawParameterValue(ParameterIDs::sidechainTrace);
    phaseInvert = apvts.getRawParameterValue(ParameterIDs::phaseInvert);
    gainScale = apvts.getRawParameterValue(ParameterIDs::gainScale);
    displayRange = apvts.getRawParameterValue(ParameterIDs::displayRange);
    noteSnap = apvts.getRawParameterValue(ParameterIDs::noteSnap);
    uiScale = apvts.getRawParameterValue(ParameterIDs::uiScale);
    fullScreen = apvts.getRawParameterValue(ParameterIDs::fullScreen);
    processingMode = apvts.getRawParameterValue(ParameterIDs::processingMode);
    linearQuality = apvts.getRawParameterValue(ParameterIDs::linearQuality);
    character = apvts.getRawParameterValue(ParameterIDs::character);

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
        bands[index].dynamicEnabled = apvts.getRawParameterValue(ParameterIDs::bandId(index, ParameterIDs::dynamics));
        bands[index].threshold = apvts.getRawParameterValue(ParameterIDs::bandId(index, ParameterIDs::threshold));
        bands[index].range = apvts.getRawParameterValue(ParameterIDs::bandId(index, ParameterIDs::range));
        bands[index].attack = apvts.getRawParameterValue(ParameterIDs::bandId(index, ParameterIDs::attack));
        bands[index].release = apvts.getRawParameterValue(ParameterIDs::bandId(index, ParameterIDs::release));
        bands[index].trigger = apvts.getRawParameterValue(ParameterIDs::bandId(index, ParameterIDs::trigger));
        bands[index].spectral = apvts.getRawParameterValue(ParameterIDs::bandId(index, ParameterIDs::spectral));
        bands[index].channels = apvts.getRawParameterValue(ParameterIDs::bandId(index, ParameterIDs::channels));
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
        juce::ParameterID { ParameterIDs::autoGain, 1 },
        "Auto Gain",
        false));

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
        juce::ParameterID { ParameterIDs::sidechainTrace, 1 },
        "Sidechain Spectrum",
        false));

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

    juce::StringArray processingNames;

    for (int index = 0; index < selectableProcessingModeCount; ++index)
        processingNames.add(processingModeNames[index]);

    parameters.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID { ParameterIDs::processingMode, 2 },
        "Processing Mode",
        processingNames,
        static_cast<int>(ProcessingMode::zeroLatency)));

    juce::StringArray qualityNames;

    for (int index = 0; index < linearQualityCount; ++index)
        qualityNames.add(linearQualityNames[index]);

    parameters.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID { ParameterIDs::linearQuality, 1 },
        "Linear Quality",
        qualityNames,
        static_cast<int>(linearQualityDefault)));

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

        parameters.push_back(std::make_unique<juce::AudioParameterBool>(
            juce::ParameterID { ParameterIDs::bandId(index, ParameterIDs::dynamics), 1 },
            label + "Dynamics",
            false));

        parameters.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID { ParameterIDs::bandId(index, ParameterIDs::threshold), 1 },
            label + "Threshold",
            juce::NormalisableRange<float> { dynamicThresholdMinDb, dynamicThresholdMaxDb },
            dynamicThresholdDefaultDb,
            juce::AudioParameterFloatAttributes().withLabel("dB")));

        parameters.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID { ParameterIDs::bandId(index, ParameterIDs::range), 1 },
            label + "Range",
            juce::NormalisableRange<float> { dynamicRangeMinDb, dynamicRangeMaxDb },
            dynamicRangeDefaultDb,
            juce::AudioParameterFloatAttributes().withLabel("dB")));

        parameters.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID { ParameterIDs::bandId(index, ParameterIDs::attack), 1 },
            label + "Attack",
            logarithmicMsRange(dynamicAttackMinMs, dynamicAttackMaxMs),
            dynamicAttackDefaultMs,
            juce::AudioParameterFloatAttributes().withLabel("ms")));

        parameters.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID { ParameterIDs::bandId(index, ParameterIDs::release), 1 },
            label + "Release",
            logarithmicMsRange(dynamicReleaseMinMs, dynamicReleaseMaxMs),
            dynamicReleaseDefaultMs,
            juce::AudioParameterFloatAttributes().withLabel("ms")));

        juce::StringArray triggerChoices;

        for (int choice = 0; choice < triggerChoiceCount; ++choice)
            triggerChoices.add(triggerNames[choice]);

        parameters.push_back(std::make_unique<juce::AudioParameterChoice>(
            juce::ParameterID { ParameterIDs::bandId(index, ParameterIDs::trigger), 1 },
            label + "Trigger",
            triggerChoices,
            0));
    }

    // Active-band controls go last so the existing parameter order is unchanged.
    parameters.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { ParameterIDs::activeFrequency, 1 },
        "Active Band Frequency",
        frequencyRange,
        1000.0f,
        juce::AudioParameterFloatAttributes().withLabel("Hz")));

    parameters.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { ParameterIDs::activeGain, 1 },
        "Active Band Gain",
        juce::NormalisableRange<float> { minimumGainDb, maximumGainDb },
        0.0f,
        juce::AudioParameterFloatAttributes().withLabel("dB")));

    parameters.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { ParameterIDs::activeQ, 1 },
        "Active Band Q",
        qRange,
        1.0f));

    // Spectral mode per band. Appended last so the earlier order is unchanged.
    for (int index = 0; index < maxBands; ++index)
        parameters.push_back(std::make_unique<juce::AudioParameterBool>(
            juce::ParameterID { ParameterIDs::bandId(index, ParameterIDs::spectral), 1 },
            "Band " + juce::String(index + 1) + " Spectral",
            false));

    // Character after the EQ. Appended after spectral; Clean by default, which is the
    // sound every earlier version had.
    juce::StringArray characterChoices;

    for (int index = 0; index < characterCount; ++index)
        characterChoices.add(characterNames[index]);

    parameters.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID { ParameterIDs::character, 1 },
        "Character",
        characterChoices,
        static_cast<int>(Character::clean)));

    // Surround routing per band. Appended after the character, last; All
    // by default, which is what every earlier version did.
    juce::StringArray routeChoices;

    for (int index = 0; index < channelRouteCount; ++index)
        routeChoices.add(channelRouteNames[index]);

    for (int index = 0; index < maxBands; ++index)
        parameters.push_back(std::make_unique<juce::AudioParameterChoice>(
            juce::ParameterID { ParameterIDs::bandId(index, ParameterIDs::channels), 1 },
            "Band " + juce::String(index + 1) + " Channels",
            routeChoices,
            static_cast<int>(ChannelRoute::all)));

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

    if (band.dynamicEnabled != nullptr)
        target.dynamic.enabled = band.dynamicEnabled->load() >= 0.5f;

    if (band.threshold != nullptr)
        target.dynamic.thresholdDb = band.threshold->load();

    if (band.range != nullptr)
        target.dynamic.rangeDb = band.range->load();

    if (band.attack != nullptr)
        target.dynamic.attackMs = band.attack->load();

    if (band.release != nullptr)
        target.dynamic.releaseMs = band.release->load();

    if (band.trigger != nullptr)
        target.dynamic.external = juce::roundToInt(band.trigger->load()) >= 1;

    if (band.spectral != nullptr)
        target.dynamic.spectral = band.spectral->load() >= 0.5f;

    if (band.channels != nullptr)
        target.channelRoute = juce::jlimit(0, channelRouteCount - 1, juce::roundToInt(band.channels->load()));

    return target;
}

bool PluginState::isSidechainTraceEnabled() const noexcept
{
    return sidechainTrace != nullptr && sidechainTrace->load() >= 0.5f;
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

bool PluginState::isAutoGainEnabled() const noexcept
{
    return autoGain != nullptr && autoGain->load() >= 0.5f;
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

ProcessingMode PluginState::getProcessingMode() const noexcept
{
    if (processingMode == nullptr)
        return ProcessingMode::zeroLatency;

    const int index = juce::jlimit(0, selectableProcessingModeCount - 1, juce::roundToInt(processingMode->load()));
    return static_cast<ProcessingMode>(index);
}

Character PluginState::getCharacter() const noexcept
{
    if (character == nullptr)
        return Character::clean;

    const int index = juce::roundToInt(character->load());
    return index >= 0 && index < characterCount ? static_cast<Character>(index) : Character::clean;
}

LinearQuality PluginState::getLinearQuality() const noexcept
{
    if (linearQuality == nullptr)
        return linearQualityDefault;

    const int index = juce::jlimit(0, linearQualityCount - 1, juce::roundToInt(linearQuality->load()));
    return static_cast<LinearQuality>(index);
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
    // v0.6.0-a1 stored processingMode with two choices, so Natural Phase was
    // the normalised value 1. With three choices that same number is Linear
    // Phase. Remap before the new range is applied.
    const int schema = static_cast<int>(state.getProperty("schemaVersion", 0));
    const auto legacyMode = state.getChildWithProperty("id", ParameterIDs::processingMode);
    const bool remapMode = schema < 9 && legacyMode.isValid();
    const float legacyNormalised = remapMode ? static_cast<float>(legacyMode.getProperty("value", 0.0f)) : 0.0f;

    apvts.replaceState(state);

    if (remapMode)
    {
        if (auto* parameter = apvts.getParameter(ParameterIDs::processingMode))
        {
            const int index = legacyNormalised >= 0.5f ? static_cast<int>(ProcessingMode::naturalPhase)
                                                       : static_cast<int>(ProcessingMode::zeroLatency);
            parameter->setValueNotifyingHost(normalisedIndex(index, selectableProcessingModeCount));
        }
    }

    // A session from before a parameter existed has no child for it.
    // Missing parameters go back to their defaults so a later save does not
    // keep stale values from the instance that loaded the session. Sessions
    // from before this parameter open as Zero Latency.
    if (! state.getChildWithProperty("id", ParameterIDs::processingMode).isValid())
    {
        if (auto* parameter = apvts.getParameter(ParameterIDs::processingMode))
        {
            const float fallback = parameter->getDefaultValue();

            if (std::abs(parameter->getValue() - fallback) > 1.0e-6f)
                parameter->setValueNotifyingHost(fallback);
        }
    }

    if (! state.getChildWithProperty("id", ParameterIDs::character).isValid())
    {
        if (auto* parameter = apvts.getParameter(ParameterIDs::character))
        {
            const float fallback = parameter->getDefaultValue();

            if (std::abs(parameter->getValue() - fallback) > 1.0e-6f)
                parameter->setValueNotifyingHost(fallback);
        }
    }

    if (! state.getChildWithProperty("id", ParameterIDs::linearQuality).isValid())
    {
        if (auto* parameter = apvts.getParameter(ParameterIDs::linearQuality))
        {
            const float fallback = parameter->getDefaultValue();

            if (std::abs(parameter->getValue() - fallback) > 1.0e-6f)
                parameter->setValueNotifyingHost(fallback);
        }
    }

    const char* fields[] = {
        ParameterIDs::dynamics,
        ParameterIDs::threshold,
        ParameterIDs::range,
        ParameterIDs::attack,
        ParameterIDs::release,
        ParameterIDs::trigger,
        ParameterIDs::spectral,
        ParameterIDs::channels
    };

    for (int index = 0; index < maxBands; ++index)
    {
        for (const char* field : fields)
        {
            const auto id = ParameterIDs::bandId(index, field);

            if (state.getChildWithProperty("id", id).isValid())
                continue;

            if (auto* parameter = apvts.getParameter(id))
            {
                const float fallback = parameter->getDefaultValue();

                if (std::abs(parameter->getValue() - fallback) > 1.0e-6f)
                    parameter->setValueNotifyingHost(fallback);
            }
        }
    }

    if (! state.getChildWithProperty("id", ParameterIDs::sidechainTrace).isValid())
    {
        if (auto* parameter = apvts.getParameter(ParameterIDs::sidechainTrace))
        {
            const float fallback = parameter->getDefaultValue();

            if (std::abs(parameter->getValue() - fallback) > 1.0e-6f)
                parameter->setValueNotifyingHost(fallback);
        }
    }

    // Sessions saved before auto gain have no child. Missing means off, so an
    // instance that had it enabled does not keep compensating an old curve.
    if (! state.getChildWithProperty("id", ParameterIDs::autoGain).isValid())
    {
        if (auto* parameter = apvts.getParameter(ParameterIDs::autoGain))
        {
            const float fallback = parameter->getDefaultValue();

            if (std::abs(parameter->getValue() - fallback) > 1.0e-6f)
                parameter->setValueNotifyingHost(fallback);
        }
    }
}

} // namespace lindir
