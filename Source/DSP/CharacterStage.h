// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <juce_dsp/juce_dsp.h>

#include <memory>
#include <vector>

namespace lindir
{

enum class Character
{
    clean = 0,
    gentle,
    warm,
    count
};

inline constexpr int characterCount = static_cast<int>(Character::count);
inline constexpr const char* characterNames[] = { "Clean", "Gentle", "Warm" };

// Character after the EQ.
//
// Clean leaves the signal alone: no processing and no latency.
// Gentle is a soft symmetric curve, tanh(d x) / d, so it adds a little odd
// harmonic content and rounds peaks while low levels pass at unity.
// Warm is an asymmetric curve, which adds low even harmonics, followed by a
// DC blocker and a slight first-order roll-off that reaches about half a dB by 16 kHz.
//
// Both curves run at twice the sample rate through JUCE's polyphase IIR
// half-band filters, with integer latency. That latency is reported, and
// bypass delays the dry signal by the same amount.
class CharacterStage
{
public:
    static constexpr float gentleDrive = 0.6f;
    static constexpr float warmDrive = 0.8f;
    static constexpr float warmBias = 0.2f;
    static constexpr float warmTopDb = -0.8f;
    static constexpr float warmTopHz = 4500.0f;

    CharacterStage();
    ~CharacterStage();

    void prepare(double sampleRate, int maximumBlock, int channels = 2);
    void reset() noexcept;

    void setCharacter(Character newCharacter) noexcept;
    Character character() const noexcept { return current; }
    int latencySamples() const noexcept { return current == Character::clean ? 0 : latency; }

    void process(juce::AudioBuffer<float>& buffer) noexcept;
    void processBypassed(juce::AudioBuffer<float>& buffer) noexcept;

    // The static curves, at the oversampled rate. Public for tests.
    static float gentleCurve(float x) noexcept;
    static float warmCurve(float x) noexcept;

private:
    static constexpr int maxChannels = 2;

    void delayOnly(juce::AudioBuffer<float>& buffer) noexcept;

    std::unique_ptr<juce::dsp::Oversampling<float>> oversampling;
    Character current = Character::clean;
    double sampleRate = 48000.0;
    int capacity = 0;
    int latency = 0;
    float dcCoefficient = 0.999f;
    float topCoefficient = 0.5f;
    float topGain = 1.0f;
    float dcIn[maxChannels] {};
    float dcOut[maxChannels] {};
    float topState[maxChannels] {};
    std::vector<float> delayLine[maxChannels];
    int delayWrite = 0;
    bool prepared = false;
};

} // namespace lindir
