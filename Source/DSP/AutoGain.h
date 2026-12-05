// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "ResponseCurve.h"

#include <juce_audio_basics/juce_audio_basics.h>

namespace lindir
{

// Pink-weighted loudness of the static EQ curve, as a makeup in dB.
// Frequencies are spaced evenly in log Hz, which gives each octave the same
// weight as pink noise. The value is the negative of the RMS magnitude, so a
// broadband boost comes back negative and a broadband cut comes back positive.
// Dynamic gain, solo, and placement are left out: dynamics are meant to move
// the level, and solo is a monitor. Output trim is not part of this number.
inline constexpr int autoGainAnalysisPoints = 40;
inline constexpr float autoGainMakeupLimitDb = 24.0f;

inline float autoGainMakeupDb(const BandTarget* bands, int count, double sampleRate, float gainScale) noexcept
{
    if (bands == nullptr || count <= 0 || sampleRate < 1000.0)
        return 0.0f;

    const double endHz = std::min(20000.0, sampleRate * 0.45);
    constexpr double startHz = 20.0;

    if (endHz <= startHz * 1.05)
        return 0.0f;

    double powerSum = 0.0;

    for (int point = 0; point < autoGainAnalysisPoints; ++point)
    {
        const double position = static_cast<double>(point) / static_cast<double>(autoGainAnalysisPoints - 1);
        const double frequency = startHz * std::pow(endHz / startHz, position);
        float decibels = 0.0f;

        for (int index = 0; index < count; ++index)
            decibels += bandMagnitudeDb(bands[index], frequency, sampleRate, gainScale);

        const double magnitude = std::pow(10.0, static_cast<double>(decibels) / 20.0);
        powerSum += magnitude * magnitude;
    }

    const double meanPower = powerSum / static_cast<double>(autoGainAnalysisPoints);

    if (meanPower <= 1.0e-16)
        return autoGainMakeupLimitDb;

    const float makeup = static_cast<float>(-10.0 * std::log10(meanPower));
    return std::max(-autoGainMakeupLimitDb, std::min(autoGainMakeupLimitDb, makeup));
}

// Smoothed makeup placed ahead of OutputGain. Off, or a flat curve, leaves
// the samples untouched so a saved session from before this stage still nulls.
class AutoGain
{
public:
    static constexpr double rampSeconds = 0.05;

    void prepare(double newSampleRate, int samplesPerBlock) noexcept;
    void reset() noexcept;
    void setEnabled(bool shouldEnable) noexcept;
    void setGainScale(float scale) noexcept;
    void setBandTarget(int index, const BandTarget& target) noexcept;
    void updateTarget() noexcept;
    void snapToTarget() noexcept;
    void process(juce::AudioBuffer<float>& buffer) noexcept;

    bool isEnabled() const noexcept { return enabled; }
    float targetDecibels() const noexcept { return targetDb; }
    float currentLinearGain() const noexcept { return gainLinear.getCurrentValue(); }

private:
    static float unityOrGain(float decibels) noexcept;
    static bool sameCurve(const BandTarget& left, const BandTarget& right) noexcept;

    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> gainLinear { 1.0f };
    BandTarget targets[maxBands] {};
    double sampleRate = 48000.0;
    float gainScale = 1.0f;
    float targetDb = 0.0f;
    bool enabled = false;
    bool dirty = true;
};

} // namespace lindir
