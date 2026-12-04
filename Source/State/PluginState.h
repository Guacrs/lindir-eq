// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "ParameterIDs.h"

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
    bool isBypassed() const noexcept;

    juce::ValueTree copyState();
    void replaceState(const juce::ValueTree& state);

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

    std::atomic<float>* outputGainDb = nullptr;
    std::atomic<float>* bypass = nullptr;
};

} // namespace lindir
