// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#include "CharacterStage.h"

#include <cmath>

namespace lindir
{

namespace
{
constexpr double pi = 3.14159265358979323846;
}

CharacterStage::CharacterStage() = default;
CharacterStage::~CharacterStage() = default;

float CharacterStage::gentleCurve(float x) noexcept
{
    return std::tanh(gentleDrive * x) / gentleDrive;
}

float CharacterStage::warmCurve(float x) noexcept
{
    // Offset the tanh so its two halves bend differently, take the offset
    // back out, and scale so the slope at zero is one.
    const float offset = std::tanh(warmDrive * warmBias);
    const float slope = warmDrive * (1.0f - offset * offset);
    return (std::tanh(warmDrive * (x + warmBias)) - offset) / slope;
}

void CharacterStage::prepare(double newSampleRate, int maximumBlock, int channels)
{
    sampleRate = newSampleRate > 1000.0 ? newSampleRate : 48000.0;
    capacity = std::max(1, maximumBlock);
    oversampling = std::make_unique<juce::dsp::Oversampling<float>>(
        static_cast<size_t>(juce::jlimit(1, maxChannels, channels)),
        1,
        juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR,
        true,
        true);
    oversampling->initProcessing(static_cast<size_t>(capacity));
    latency = static_cast<int>(std::lround(oversampling->getLatencyInSamples()));

    dcCoefficient = static_cast<float>(1.0 - 2.0 * pi * 5.0 / sampleRate);
    topCoefficient = static_cast<float>(1.0 - std::exp(-2.0 * pi * warmTopHz / sampleRate));
    topGain = juce::Decibels::decibelsToGain(warmTopDb);

    for (auto& line : delayLine)
        line.assign(static_cast<size_t>(std::max(1, latency)), 0.0f);

    prepared = true;
    reset();
}

void CharacterStage::reset() noexcept
{
    if (oversampling != nullptr)
        oversampling->reset();

    for (int channel = 0; channel < maxChannels; ++channel)
    {
        dcIn[channel] = 0.0f;
        dcOut[channel] = 0.0f;
        topState[channel] = 0.0f;
        std::fill(delayLine[channel].begin(), delayLine[channel].end(), 0.0f);
    }

    delayWrite = 0;
}

void CharacterStage::setCharacter(Character newCharacter) noexcept
{
    if (newCharacter == current)
        return;

    // Coming from Clean, the filters and the delay hold nothing current.
    if (current == Character::clean)
        reset();

    current = newCharacter;
}

void CharacterStage::delayOnly(juce::AudioBuffer<float>& buffer) noexcept
{
    if (latency <= 0)
        return;

    const int channels = std::min(maxChannels, buffer.getNumChannels());
    const int samples = buffer.getNumSamples();
    int write = delayWrite;

    for (int sample = 0; sample < samples; ++sample)
    {
        for (int channel = 0; channel < channels; ++channel)
        {
            float* data = buffer.getWritePointer(channel);
            const float out = delayLine[channel][static_cast<size_t>(write)];
            delayLine[channel][static_cast<size_t>(write)] = data[sample];
            data[sample] = out;
        }

        write = (write + 1) % latency;
    }

    delayWrite = write;
}

void CharacterStage::processBypassed(juce::AudioBuffer<float>& buffer) noexcept
{
    if (current == Character::clean || ! prepared)
        return;

    delayOnly(buffer);
}

void CharacterStage::process(juce::AudioBuffer<float>& buffer) noexcept
{
    if (current == Character::clean || ! prepared || oversampling == nullptr)
        return;

    const int channels = std::min(maxChannels, buffer.getNumChannels());
    const int total = buffer.getNumSamples();

    if (channels <= 0 || total <= 0)
        return;

    const bool warm = current == Character::warm;
    int offset = 0;

    while (offset < total)
    {
        const int count = std::min(capacity, total - offset);
        juce::dsp::AudioBlock<float> block(buffer.getArrayOfWritePointers(), static_cast<size_t>(channels),
                                           static_cast<size_t>(offset), static_cast<size_t>(count));
        auto up = oversampling->processSamplesUp(block);

        for (size_t channel = 0; channel < up.getNumChannels(); ++channel)
        {
            float* data = up.getChannelPointer(channel);

            for (size_t i = 0; i < up.getNumSamples(); ++i)
                data[i] = warm ? warmCurve(data[i]) : gentleCurve(data[i]);
        }

        oversampling->processSamplesDown(block);

        if (warm)
        {
            for (int channel = 0; channel < channels; ++channel)
            {
                float* data = buffer.getWritePointer(channel, offset);

                for (int i = 0; i < count; ++i)
                {
                    // DC blocker for the offset curve.
                    const float x = data[i];
                    const float y = x - dcIn[channel] + dcCoefficient * dcOut[channel];
                    dcIn[channel] = x;
                    dcOut[channel] = y;

                    // A first-order shelf: the part above the corner is
                    // brought down a little.
                    topState[channel] += topCoefficient * (y - topState[channel]);
                    data[i] = topState[channel] + topGain * (y - topState[channel]);
                }
            }
        }

        offset += count;
    }
}

} // namespace lindir
