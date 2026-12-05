// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "ParameterIDs.h"
#include "DSP/CharacterStage.h"

#include <juce_audio_processors/juce_audio_processors.h>

namespace lindir
{

// Parameter and session state. A/B and undo land here later: APVTS already
// owns the ValueTree that those features swap and diff.
class PluginState
{
public:
    explicit PluginState(juce::AudioProcessor& processor);

    juce::AudioProcessorValueTreeState apvts;

    float getOutputGainDb() const noexcept;
    bool isAutoGainEnabled() const noexcept;
    bool isBypassed() const noexcept;
    bool isPhaseInverted() const noexcept;
    float getGainScale() const noexcept;
    int getDisplayRangeDb() const noexcept;
    bool isNoteSnapEnabled() const noexcept;
    float getUiScale() const noexcept;
    bool isFullScreen() const noexcept;
    AnalyzerMode getAnalyzerMode() const noexcept;
    bool isSidechainTraceEnabled() const noexcept;
    ProcessingMode getProcessingMode() const noexcept;
    LinearQuality getLinearQuality() const noexcept;
    Character getCharacter() const noexcept;
    BandTarget bandTarget(int index) const noexcept;

    juce::ValueTree copyState();
    void replaceState(const juce::ValueTree& state);

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

    struct BandParameters
    {
        std::atomic<float>* enabled = nullptr;
        std::atomic<float>* type = nullptr;
        std::atomic<float>* frequency = nullptr;
        std::atomic<float>* gain = nullptr;
        std::atomic<float>* q = nullptr;
        std::atomic<float>* slope = nullptr;
        std::atomic<float>* solo = nullptr;
        std::atomic<float>* placement = nullptr;
        std::atomic<float>* dynamicEnabled = nullptr;
        std::atomic<float>* threshold = nullptr;
        std::atomic<float>* range = nullptr;
        std::atomic<float>* attack = nullptr;
        std::atomic<float>* release = nullptr;
        std::atomic<float>* trigger = nullptr;
        std::atomic<float>* spectral = nullptr;
        std::atomic<float>* channels = nullptr;
    };

    std::atomic<float>* outputGainDb = nullptr;
    std::atomic<float>* autoGain = nullptr;
    std::atomic<float>* bypass = nullptr;
    std::atomic<float>* analyzer = nullptr;
    std::atomic<float>* sidechainTrace = nullptr;
    std::atomic<float>* phaseInvert = nullptr;
    std::atomic<float>* gainScale = nullptr;
    std::atomic<float>* displayRange = nullptr;
    std::atomic<float>* noteSnap = nullptr;
    std::atomic<float>* uiScale = nullptr;
    std::atomic<float>* fullScreen = nullptr;
    std::atomic<float>* processingMode = nullptr;
    std::atomic<float>* linearQuality = nullptr;
    std::atomic<float>* character = nullptr;
    BandParameters bands[maxBands] {};
};

} // namespace lindir
