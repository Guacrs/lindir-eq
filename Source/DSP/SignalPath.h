// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "EqBank.h"
#include "OutputGain.h"

#include <cmath>

namespace lindir
{

// Realtime render path. Bands run in series, then the output trim.
// Per-band dynamic gain is applied inside the bank. Phase modes and auto
// gain belong ahead of OutputGain.
class SignalPath
{
public:
    void prepare(double sampleRate, int samplesPerBlock, float outputGainDb)
    {
        bands.prepare(sampleRate, samplesPerBlock);
        gain.setGainDecibels(outputGainDb);
        gain.prepare(sampleRate, samplesPerBlock);
        const double rate = sampleRate > 1000.0 ? sampleRate : 48000.0;
        phaseCoefficient = static_cast<float>(1.0 - std::exp(-1.0 / (0.01 * rate)));
        phase = phaseTarget;
    }

    void reset() noexcept
    {
        bands.reset();
        gain.reset();
        phase = phaseTarget;
    }

    void setBandTarget(int index, const BandTarget& target) noexcept { bands.setTarget(index, target); }

    void snapBands() noexcept { bands.snapTargets(); }

    void setGainScale(float scale) noexcept { bands.setGainScale(scale); }

    void setPhaseInvert(bool inverted) noexcept { phaseTarget = inverted ? -1.0f : 1.0f; }

    void snapPhase() noexcept { phase = phaseTarget; }

    void setOutputGainDecibels(float gainDb) noexcept { gain.setGainDecibels(gainDb); }

    void snapOutputGain() noexcept { gain.snapToTarget(); }

    float dynamicGainDb(int index) const noexcept { return bands.dynamicGainDb(index); }

    void silenceDynamicMeter() noexcept { bands.silenceDynamicMeter(); }

    void process(juce::AudioBuffer<float>& buffer, const juce::AudioBuffer<float>* sidechain = nullptr) noexcept
    {
        bands.process(buffer, sidechain);

        if (std::abs(phase - phaseTarget) > 1.0e-6f)
        {
            phase += (phaseTarget - phase) * phaseCoefficient;

            if (std::abs(phase - phaseTarget) < 1.0e-5f)
                phase = phaseTarget;
        }

        if (std::abs(phase - 1.0f) > 1.0e-6f)
        {
            for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
                juce::FloatVectorOperations::multiply(buffer.getWritePointer(channel), phase, buffer.getNumSamples());
        }

        gain.process(buffer);
    }

    const OutputGain& outputGainStage() const noexcept { return gain; }

private:
    EqBank bands;
    OutputGain gain;
    float phase = 1.0f;
    float phaseTarget = 1.0f;
    float phaseCoefficient = 1.0f;
};

} // namespace lindir
