// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "OutputGain.h"

namespace lindir
{

// Realtime render path. Stage 1 is output gain only. Per-band filters
// (bell, shelf, cut, notch, tilt, band-pass), phase modes, dynamic EQ,
// and auto gain should be inserted here, ahead of OutputGain.
class SignalPath
{
public:
    void prepare(double sampleRate, int samplesPerBlock, float outputGainDb)
    {
        gain.setGainDecibels(outputGainDb);
        gain.prepare(sampleRate, samplesPerBlock);
    }

    void reset() noexcept { gain.reset(); }

    void setOutputGainDecibels(float gainDb) noexcept { gain.setGainDecibels(gainDb); }

    void snapOutputGain() noexcept { gain.snapToTarget(); }

    void process(juce::AudioBuffer<float>& buffer) noexcept { gain.process(buffer); }

    const OutputGain& outputGainStage() const noexcept { return gain; }

private:
    OutputGain gain;
};

} // namespace lindir
