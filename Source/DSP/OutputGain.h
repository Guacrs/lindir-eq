// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

namespace lindir
{

// Smoothed output trim. Band filters, phase modes, and auto gain stay ahead
// of this stage inside SignalPath.
class OutputGain
{
public:
    static constexpr double rampSeconds = 0.02;

    void prepare(double sampleRate, int samplesPerBlock);
    void reset() noexcept;
    void setGainDecibels(float gainDb) noexcept;
    void snapToTarget() noexcept;
    void process(juce::AudioBuffer<float>& buffer) noexcept;

    float targetDecibels() const noexcept { return targetDb; }
    float currentLinearGain() const noexcept { return gainLinear.getCurrentValue(); }

private:
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> gainLinear { 1.0f };
    float targetDb = 0.0f;
};

} // namespace lindir
