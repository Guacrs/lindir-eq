// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "EqBank.h"
#include "OutputGain.h"

namespace lindir
{

// Realtime render path. Bands run in series, then the output trim.
// Phase modes, dynamic EQ, and auto gain belong ahead of OutputGain.
class SignalPath
{
public:
    void prepare(double sampleRate, int samplesPerBlock, float outputGainDb)
    {
        bands.prepare(sampleRate, samplesPerBlock);
        gain.setGainDecibels(outputGainDb);
        gain.prepare(sampleRate, samplesPerBlock);
    }

    void reset() noexcept
    {
        bands.reset();
        gain.reset();
    }

    void setBandTarget(int index, const BandTarget& target) noexcept { bands.setTarget(index, target); }

    void snapBands() noexcept { bands.snapTargets(); }

    void setOutputGainDecibels(float gainDb) noexcept { gain.setGainDecibels(gainDb); }

    void snapOutputGain() noexcept { gain.snapToTarget(); }

    void process(juce::AudioBuffer<float>& buffer) noexcept
    {
        bands.process(buffer);
        gain.process(buffer);
    }

    const OutputGain& outputGainStage() const noexcept { return gain; }

private:
    EqBank bands;
    OutputGain gain;
};

} // namespace lindir
