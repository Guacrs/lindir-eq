// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#include "AutoGain.h"

namespace lindir
{

float AutoGain::unityOrGain(float decibels) noexcept
{
    if (std::abs(decibels) <= 1.0e-6f)
        return 1.0f;

    return juce::Decibels::decibelsToGain(decibels);
}

bool AutoGain::sameCurve(const BandTarget& left, const BandTarget& right) noexcept
{
    return left.enabled == right.enabled
        && left.type == right.type
        && left.slopeIndex == right.slopeIndex
        && std::abs(left.frequencyHz - right.frequencyHz) <= 1.0e-3f
        && std::abs(left.gainDb - right.gainDb) <= 1.0e-4f
        && std::abs(left.q - right.q) <= 1.0e-5f;
}

void AutoGain::prepare(double newSampleRate, int samplesPerBlock) noexcept
{
    juce::ignoreUnused(samplesPerBlock);
    sampleRate = newSampleRate > 1000.0 ? newSampleRate : 48000.0;
    gainLinear.reset(sampleRate, rampSeconds);
    dirty = true;
    updateTarget();
    snapToTarget();
}

void AutoGain::reset() noexcept
{
    snapToTarget();
}

void AutoGain::setEnabled(bool shouldEnable) noexcept
{
    if (enabled == shouldEnable)
        return;

    enabled = shouldEnable;
    dirty = true;
}

void AutoGain::setGainScale(float scale) noexcept
{
    if (std::abs(scale - gainScale) <= 1.0e-5f)
        return;

    gainScale = scale;
    dirty = true;
}

void AutoGain::setBandTarget(int index, const BandTarget& target) noexcept
{
    if (index < 0 || index >= maxBands || sameCurve(targets[index], target))
        return;

    targets[index].enabled = target.enabled;
    targets[index].type = target.type;
    targets[index].frequencyHz = target.frequencyHz;
    targets[index].gainDb = target.gainDb;
    targets[index].q = target.q;
    targets[index].slopeIndex = target.slopeIndex;
    dirty = true;
}

void AutoGain::updateTarget() noexcept
{
    if (! dirty)
        return;

    const float makeup = enabled ? autoGainMakeupDb(targets, maxBands, sampleRate, gainScale) : 0.0f;
    targetDb = makeup;
    gainLinear.setTargetValue(unityOrGain(makeup));
    dirty = false;
}

void AutoGain::snapToTarget() noexcept
{
    updateTarget();
    gainLinear.setCurrentAndTargetValue(unityOrGain(targetDb));
}

void AutoGain::process(juce::AudioBuffer<float>& buffer) noexcept
{
    const int numChannels = buffer.getNumChannels();
    const int numSamples = buffer.getNumSamples();

    if (numChannels == 0 || numSamples == 0)
        return;

    if (! gainLinear.isSmoothing() && std::abs(gainLinear.getCurrentValue() - 1.0f) <= 1.0e-7f)
        return;

    if (! gainLinear.isSmoothing())
    {
        const float gain = gainLinear.getCurrentValue();

        for (int channel = 0; channel < numChannels; ++channel)
            juce::FloatVectorOperations::multiply(buffer.getWritePointer(channel), gain, numSamples);

        return;
    }

    for (int sample = 0; sample < numSamples; ++sample)
    {
        const float gain = gainLinear.getNextValue();

        for (int channel = 0; channel < numChannels; ++channel)
            buffer.getWritePointer(channel)[sample] *= gain;
    }
}

} // namespace lindir
