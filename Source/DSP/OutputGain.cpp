// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#include "OutputGain.h"

namespace lindir
{

void OutputGain::prepare(double sampleRate, int samplesPerBlock)
{
    juce::ignoreUnused(samplesPerBlock);
    jassert(sampleRate > 0.0);
    gainLinear.reset(sampleRate, rampSeconds);
}

void OutputGain::reset() noexcept
{
    snapToTarget();
}

void OutputGain::setGainDecibels(float gainDb) noexcept
{
    targetDb = gainDb;
    gainLinear.setTargetValue(juce::Decibels::decibelsToGain(gainDb));
}

void OutputGain::snapToTarget() noexcept
{
    gainLinear.setCurrentAndTargetValue(juce::Decibels::decibelsToGain(targetDb));
}

void OutputGain::process(juce::AudioBuffer<float>& buffer) noexcept
{
    const int numChannels = buffer.getNumChannels();
    const int numSamples = buffer.getNumSamples();

    if (numChannels == 0 || numSamples == 0)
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
