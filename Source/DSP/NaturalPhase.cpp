// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#include "NaturalPhase.h"

namespace lindir
{
namespace
{
constexpr int maxChannels = 2;
constexpr double fadeSeconds = 0.010;

bool samePhaseTarget(const BandTarget& left, const BandTarget& right) noexcept
{
    return left.enabled == right.enabled
        && left.solo == right.solo
        && left.type == right.type
        && left.slopeIndex == right.slopeIndex
        && std::abs(left.frequencyHz - right.frequencyHz) < 0.05f
        && std::abs(left.gainDb - right.gainDb) < 0.01f
        && std::abs(left.q - right.q) < 0.001f;
}
} // namespace

void NaturalPhaseStage::slew(float& value, float target, float step) noexcept
{
    if (value < target)
        value = std::min(target, value + step);
    else if (value > target)
        value = std::max(target, value - step);
}

void NaturalPhaseStage::clearProcessing() noexcept
{
    for (int channel = 0; channel < maxChannels; ++channel)
    {
        pureLine[channel].clear();
        shapedLine[channel].clear();
        allpass[channel].clear();
    }

    processingCleared = true;
}

void NaturalPhaseStage::prepare(double newSampleRate, ProcessingMode initialMode) noexcept
{
    sampleRate = newSampleRate > 1000.0 ? newSampleRate : 48000.0;
    const int fadeSamples = std::max(1, static_cast<int>(std::lround(fadeSeconds * sampleRate)));
    mixStep = 1.0f / static_cast<float>(fadeSamples);
    coefficientStep = 2.0f / static_cast<float>(fadeSamples);
    mode = initialMode;
    reportedLatency = latencySamplesForMode(mode, sampleRate);
    modeTarget = mode == ProcessingMode::naturalPhase ? 1.0f : 0.0f;
    modeMix = modeTarget;
    dirty = true;
    refit();
    shapeMix = shapeTarget;
    coefficient = coefficientTarget;
    delayMix = 1.0f;
    shapedDelayFrom = shapedDelay;
    clearProcessing();

    for (auto& line : bypassLine)
        line.clear();
}

void NaturalPhaseStage::reset() noexcept
{
    clearProcessing();

    for (auto& line : bypassLine)
        line.clear();
}

void NaturalPhaseStage::setMode(ProcessingMode newMode, bool snap) noexcept
{
    // Linear phase is not implemented. Keep it from pretending to be natural.
    if (newMode == ProcessingMode::linearPhase || newMode == ProcessingMode::count)
        newMode = ProcessingMode::zeroLatency;

    if (mode != newMode)
        dirty = true;

    mode = newMode;
    const int nextLatency = latencySamplesForMode(mode, sampleRate);

    if (nextLatency != reportedLatency)
    {
        reportedLatency = nextLatency;

        for (auto& line : bypassLine)
            line.clear();
    }

    modeTarget = mode == ProcessingMode::naturalPhase ? 1.0f : 0.0f;

    if (snap)
    {
        modeMix = modeTarget;
        refit();
        shapeMix = shapeTarget;
        coefficient = coefficientTarget;
        delayMix = 1.0f;
        shapedDelayFrom = shapedDelay;

        if (modeMix <= 0.0f)
            clearProcessing();
    }
}

void NaturalPhaseStage::setGainScale(float scale) noexcept
{
    if (std::abs(scale - gainScale) > 1.0e-4f)
    {
        gainScale = scale;
        dirty = true;
    }
}

void NaturalPhaseStage::setBandTarget(int index, const BandTarget& target) noexcept
{
    if (index < 0 || index >= maxBands)
        return;

    if (! samePhaseTarget(targets[index], target))
    {
        targets[index] = target;
        dirty = true;
    }
}

void NaturalPhaseStage::refit() noexcept
{
    dirty = false;
    const AnalogPhaseMatch match = measureAnalogPhaseMatch(targets, maxBands, gainScale, sampleRate);
    const float nextCoefficient = match.allpassApplied
                                      ? std::max(-0.58f, std::min(0.90f, match.allpassA))
                                      : 0.0f;
    const float nextShape = match.allpassApplied ? 1.0f : 0.0f;
    coefficientTarget = nextCoefficient;
    shapeTarget = nextShape;

    // The all-pass and its pad always use the natural-phase budget, including
    // while a mode crossfade is running. reportedLatency is only what the host
    // is told, and it drops to zero as soon as Zero Latency is requested.
    const int budget = naturalPhaseLatencySamples(sampleRate);
    int nextDelay = budget;

    if (match.allpassApplied && budget > 0)
    {
        const double dcDelay = phaseDetail::allpassDcDelay(static_cast<double>(nextCoefficient));
        const int rounded = static_cast<int>(std::lround(dcDelay));
        nextDelay = std::max(0, budget - rounded);
    }

    if (nextDelay != shapedDelay)
    {
        shapedDelayFrom = shapedDelay;
        shapedDelay = nextDelay;
        delayMix = 0.0f;
    }
}

void NaturalPhaseStage::clockBypassDelay(const juce::AudioBuffer<float>& dry) noexcept
{
    if (reportedLatency <= 0)
        return;

    const int channels = std::min(dry.getNumChannels(), maxChannels);
    const int numSamples = dry.getNumSamples();

    for (int sample = 0; sample < numSamples; ++sample)
        for (int channel = 0; channel < channels; ++channel)
            bypassLine[channel].push(dry.getSample(channel, sample));
}

void NaturalPhaseStage::processBypassed(juce::AudioBuffer<float>& buffer) noexcept
{
    if (reportedLatency <= 0)
        return;

    const int channels = std::min(buffer.getNumChannels(), maxChannels);
    const int numSamples = buffer.getNumSamples();

    for (int sample = 0; sample < numSamples; ++sample)
    {
        for (int channel = 0; channel < channels; ++channel)
        {
            const float input = buffer.getSample(channel, sample);
            const float delayed = bypassLine[channel].read(reportedLatency);
            bypassLine[channel].push(input);
            buffer.setSample(channel, sample, delayed);
        }
    }
}

void NaturalPhaseStage::process(juce::AudioBuffer<float>& buffer) noexcept
{
    if (dirty)
        refit();

    const bool settledDry = modeMix <= 0.0f && modeTarget <= 0.0f;

    if (settledDry)
    {
        if (! processingCleared)
            clearProcessing();

        return;
    }

    processingCleared = false;
    const int channels = std::min(buffer.getNumChannels(), maxChannels);
    const int numSamples = buffer.getNumSamples();

    for (int sample = 0; sample < numSamples; ++sample)
    {
        slew(modeMix, modeTarget, mixStep);
        slew(shapeMix, shapeTarget, mixStep);
        slew(delayMix, 1.0f, mixStep);
        slew(coefficient, coefficientTarget, coefficientStep);

        if (modeMix <= 0.0f && modeTarget <= 0.0f)
            continue;

        for (int channel = 0; channel < channels; ++channel)
        {
            const float input = buffer.getSample(channel, sample);
            const int pureDelay = std::max(1, naturalPhaseLatencySamples(sampleRate));
            const float pureDelayed = pureLine[channel].read(pureDelay);
            pureLine[channel].push(input);

            allpass[channel].a = coefficient;
            const float shaped = allpass[channel].process(input);
            float shapedDelayed = 0.0f;

            if (shapedDelayFrom == shapedDelay || delayMix <= 0.0f || delayMix >= 1.0f)
            {
                const int delay = delayMix >= 1.0f ? shapedDelay : shapedDelayFrom;
                shapedDelayed = delay <= 0 ? shaped : shapedLine[channel].read(delay);
            }
            else
            {
                const float from = shapedDelayFrom <= 0 ? shaped : shapedLine[channel].read(shapedDelayFrom);
                const float to = shapedDelay <= 0 ? shaped : shapedLine[channel].read(shapedDelay);
                shapedDelayed = from + (to - from) * delayMix;
            }

            shapedLine[channel].push(shaped);

            const float natural = shapeMix <= 0.0f
                                      ? pureDelayed
                                      : (shapeMix >= 1.0f ? shapedDelayed
                                                          : pureDelayed + (shapedDelayed - pureDelayed) * shapeMix);
            const float mixed = modeMix >= 1.0f ? natural : input + (natural - input) * modeMix;
            buffer.setSample(channel, sample, mixed);
        }
    }

    if (modeMix <= 0.0f && modeTarget <= 0.0f)
        clearProcessing();
}

} // namespace lindir
