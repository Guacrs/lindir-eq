// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "AutoGain.h"
#include "CharacterStage.h"
#include "EqBank.h"
#include "LinearPhase.h"
#include "NaturalPhase.h"
#include "OutputGain.h"
#include "SpectralDynamics.h"

#include <cmath>

namespace lindir
{

// Realtime render path. Bands run in series, then the global phase mode,
// then polarity, auto gain, and the output trim. Auto gain is a makeup
// derived from the static curve and does not include the output trim.
class SignalPath
{
public:
    void prepare(double sampleRate, int samplesPerBlock, float outputGainDb, ProcessingMode initialMode)
    {
        bands.prepare(sampleRate, samplesPerBlock);
        autoGain.prepare(sampleRate, samplesPerBlock);
        gain.setGainDecibels(outputGainDb);
        gain.prepare(sampleRate, samplesPerBlock);
        const double rate = sampleRate > 1000.0 ? sampleRate : 48000.0;
        phaseCoefficient = static_cast<float>(1.0 - std::exp(-1.0 / (0.01 * rate)));
        phase = phaseTarget;
        blockCapacity = renderChunkSamples(samplesPerBlock);
        // The spectral detector listens to the EQ input, so each slice keeps
        // a copy of it. Sized here so the audio thread never allocates.
        detectorCopy.setSize(2, std::max(1, blockCapacity > 0 ? blockCapacity : samplesPerBlock), false, true, false);
        spectral.prepare(rate, samplesPerBlock);
        character.prepare(rate, std::max(1, blockCapacity > 0 ? blockCapacity : samplesPerBlock));
        // Natural Phase must not be handed Linear Phase: that mode's latency
        // belongs to the FIR, and the all-pass delay line is only a few samples.
        const ProcessingMode shaped = initialMode == ProcessingMode::linearPhase ? ProcessingMode::zeroLatency : initialMode;
        natural.prepare(sampleRate, shaped);
        linear.prepare(sampleRate, samplesPerBlock, initialMode, quality);
        mode = initialMode;
    }

    void reset() noexcept
    {
        bands.reset();
        autoGain.reset();
        gain.reset();
        phase = phaseTarget;
        natural.reset();
        linear.reset();
        spectral.reset();
        character.reset();
    }

    void setBandTarget(int index, const BandTarget& target) noexcept
    {
        bands.setTarget(index, target);
        spectral.setBand(index, target);
        natural.setBandTarget(index, target);
        linear.setBandTarget(index, target);
        autoGain.setBandTarget(index, target);
    }

    void snapBands() noexcept { bands.snapTargets(); }

    void setGainScale(float scale) noexcept
    {
        bands.setGainScale(scale);
        spectral.setGainScale(scale);
        natural.setGainScale(scale);
        linear.setGainScale(scale);
        autoGain.setGainScale(scale);
    }

    void setProcessingMode(ProcessingMode newMode, bool snap) noexcept
    {
        mode = newMode;
        natural.setMode(newMode, snap);
        linear.setMode(newMode, snap);
    }

    void setLinearQuality(LinearQuality newQuality, bool snap) noexcept
    {
        quality = newQuality;
        linear.setQuality(newQuality, snap);
    }

    int latencySamples() const noexcept
    {
        const int spectralDelay = spectral.latencySamples() + character.latencySamples();

        if (mode == ProcessingMode::linearPhase)
            return linear.latencySamples() + spectralDelay;

        return natural.latencySamples() + spectralDelay;
    }

    bool spectralActive() const noexcept { return spectral.isActive(); }
    void setSpectralForced(bool force) noexcept { spectral.setForceActive(force); }

    void setCharacter(Character newCharacter) noexcept { character.setCharacter(newCharacter); }

    void setPhaseInvert(bool inverted) noexcept { phaseTarget = inverted ? -1.0f : 1.0f; }

    void snapPhase() noexcept { phase = phaseTarget; }

    void setOutputGainDecibels(float gainDb) noexcept { gain.setGainDecibels(gainDb); }

    void snapOutputGain() noexcept { gain.snapToTarget(); }

    void setAutoGainEnabled(bool enabled) noexcept { autoGain.setEnabled(enabled); }

    void snapAutoGain() noexcept { autoGain.snapToTarget(); }

    float autoGainDecibels() const noexcept { return autoGain.targetDecibels(); }

    float dynamicGainDb(int index) const noexcept
    {
        const float spectralDb = spectral.bandGainDb(index);
        return std::abs(spectralDb) > 1.0e-6f ? spectralDb : bands.dynamicGainDb(index);
    }

    void silenceDynamicMeter() noexcept { bands.silenceDynamicMeter(); }

    void processBypassed(juce::AudioBuffer<float>& buffer) noexcept
    {
        // captureInput keeps the FIR history current and, in Linear Phase,
        // delays the dry signal. Other modes leave the buffer untouched here.
        const int total = buffer.getNumSamples();

        if (total <= 0 || buffer.getNumChannels() <= 0)
            return;

        auto run = [this] (juce::AudioBuffer<float>& slice)
        {
            linear.processBypassed(slice);

            if (mode != ProcessingMode::linearPhase)
                natural.processBypassed(slice);

            spectral.processBypassed(slice);
            character.processBypassed(slice);
        };

        if (blockCapacity <= 0 || total <= blockCapacity)
        {
            run(buffer);
            return;
        }

        int offset = 0;

        while (offset < total)
        {
            const int count = std::min(blockCapacity, total - offset);
            juce::AudioBuffer<float> slice(buffer.getArrayOfWritePointers(), buffer.getNumChannels(), offset, count);
            run(slice);
            offset += count;
        }
    }

    void process(juce::AudioBuffer<float>& buffer, const juce::AudioBuffer<float>* sidechain = nullptr) noexcept
    {
        const int total = buffer.getNumSamples();

        autoGain.updateTarget();

        if (total <= 0 || buffer.getNumChannels() <= 0)
            return;

        if (blockCapacity <= 0 || total <= blockCapacity)
        {
            processSlice(buffer, sidechain);
            return;
        }

        int offset = 0;

        while (offset < total)
        {
            const int count = std::min(blockCapacity, total - offset);
            juce::AudioBuffer<float> slice(buffer.getArrayOfWritePointers(), buffer.getNumChannels(), offset, count);

            if (sidechain == nullptr || sidechain->getNumChannels() <= 0 || sidechain->getNumSamples() < offset + count)
            {
                processSlice(slice, nullptr);
            }
            else
            {
                const float* const* reads = sidechain->getArrayOfReadPointers();
                float* sidePointers[2] = {
                    const_cast<float*>(reads[0] + offset),
                    sidechain->getNumChannels() > 1 ? const_cast<float*>(reads[1] + offset) : nullptr
                };
                juce::AudioBuffer<float> sideSlice(sidePointers, sidechain->getNumChannels(), count);
                processSlice(slice, &sideSlice);
            }

            offset += count;
        }
    }

    const OutputGain& outputGainStage() const noexcept { return gain; }

private:
    void processSlice(juce::AudioBuffer<float>& buffer, const juce::AudioBuffer<float>* sidechain) noexcept
    {
        const bool spectralOn = spectral.isActive();
        const int samples = buffer.getNumSamples();
        const int copyChannels = std::min(buffer.getNumChannels(), detectorCopy.getNumChannels());
        juce::AudioBuffer<float> detector(detectorCopy.getArrayOfWritePointers(), copyChannels,
                                          std::min(samples, detectorCopy.getNumSamples()));

        if (spectralOn && detectorCopy.getNumSamples() >= samples)
            for (int channel = 0; channel < copyChannels; ++channel)
                detector.copyFrom(channel, 0, buffer, channel, 0, samples);

        linear.captureInput(buffer);
        linear.clockBypass(buffer);
        natural.clockBypassDelay(buffer);
        bands.process(buffer, sidechain);
        natural.process(buffer);

        for (int index = 0; index < maxBands; ++index)
            linear.setDynamicGain(index, bands.dynamicGainDb(index));

        linear.apply(buffer);
        spectral.process(buffer, detector, sidechain);
        character.process(buffer);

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

        autoGain.process(buffer);
        gain.process(buffer);
    }

    EqBank bands;
    NaturalPhaseStage natural;
    LinearPhaseStage linear;
    AutoGain autoGain;
    OutputGain gain;
    SpectralDynamics spectral;
    CharacterStage character;
    juce::AudioBuffer<float> detectorCopy;
    ProcessingMode mode = ProcessingMode::zeroLatency;
    LinearQuality quality = linearQualityDefault;
    int blockCapacity = 0;
    float phase = 1.0f;
    float phaseTarget = 1.0f;
    float phaseCoefficient = 1.0f;
};

} // namespace lindir
