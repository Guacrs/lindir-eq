// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#include "EqBank.h"

#include <cmath>

namespace lindir
{

void EqBank::Band::clearState() noexcept
{
    for (int channel = 0; channel < maxChannels; ++channel)
    {
        for (int section = 0; section < maxSvfSections; ++section)
        {
            svf1[channel][section] = 0.0f;
            svf2[channel][section] = 0.0f;
        }

        for (int section = 0; section < maxPoleSections; ++section)
            pole[channel][section] = 0.0f;
    }

    stateSilent = true;
}

void EqBank::Band::redesign(double sampleRate) noexcept
{
    designed = designBand(target.type,
                          frequency.value,
                          gain.value,
                          q.value,
                          target.slopeIndex,
                          sampleRate);
    const bool unityBell = target.type == EqType::bell && std::abs(gain.value) < 1.0e-6f;
    const bool unityShelf = (target.type == EqType::lowShelf || target.type == EqType::highShelf
                             || target.type == EqType::tilt || target.type == EqType::flatTilt)
                            && std::abs(gain.value) < 1.0e-6f;
    transparent = unityBell || unityShelf;
    designDirty = false;
    stateSilent = false;
}

float EqBank::Band::processSample(float input, int channel) noexcept
{
    if (transparent || (designed.svfCount == 0 && designed.poleCount == 0))
        return input;

    float output = input;

    for (int section = 0; section < designed.svfCount; ++section)
    {
        const auto& coeff = designed.svf[section];
        output = tickSvf(svf1[channel][section],
                         svf2[channel][section],
                         output,
                         coeff.g,
                         coeff.k,
                         coeff.m0,
                         coeff.m1,
                         coeff.m2);
    }

    for (int section = 0; section < designed.poleCount; ++section)
    {
        const auto& coeff = designed.pole[section];
        const float lowpass = tickPole(pole[channel][section], output, coeff.g);

        switch (coeff.kind)
        {
            case PoleKind::lowpass:
                output = lowpass;
                break;
            case PoleKind::highpass:
                output = output - lowpass;
                break;
            case PoleKind::lowShelf:
                output = output + (coeff.linearGain - 1.0f) * lowpass;
                break;
            case PoleKind::highShelf:
                output = output + (coeff.linearGain - 1.0f) * (output - lowpass);
                break;
        }
    }

    return output * designed.makeup;
}

void EqBank::prepare(double newSampleRate, int)
{
    sampleRate = newSampleRate > 1000.0 ? newSampleRate : 48000.0;
    const float coefficient = static_cast<float>(1.0 - std::exp(-1.0 / (smoothSeconds * sampleRate)));

    for (auto& band : bands)
    {
        band.frequency.setCoefficient(coefficient);
        band.gain.setCoefficient(coefficient);
        band.q.setCoefficient(coefficient);
        band.mix.setCoefficient(coefficient);
        band.frequency.snap();
        band.gain.snap();
        band.q.snap();
        band.mix.snap();
        band.clearState();
        band.redesign(sampleRate);
    }

    prepared = true;
}

void EqBank::reset() noexcept
{
    for (auto& band : bands)
    {
        band.frequency.snap();
        band.gain.snap();
        band.q.snap();
        band.mix.snap();
        band.clearState();
        band.redesign(sampleRate);
    }
}

void EqBank::setTarget(int index, const BandTarget& target) noexcept
{
    if (index < 0 || index >= maxBands)
        return;

    auto& band = bands[index];
    band.target.type = target.type;
    band.target.slopeIndex = target.slopeIndex;
    band.target.enabled = target.enabled;
    band.target.solo = target.solo;
    band.frequency.assign(std::max(minimumFrequencyHz, std::min(maximumFrequencyHz, target.frequencyHz)));
    band.gain.assign(scaledGainDb(target.gainDb, gainScale));
    band.q.assign(clampQ(target.q));
    band.mix.assign(target.enabled ? 1.0f : 0.0f);
    band.designDirty = true;
    auditionDirty = true;
}

void EqBank::snapTargets() noexcept
{
    for (auto& band : bands)
    {
        band.frequency.snap();
        band.gain.snap();
        band.q.snap();
        band.mix.snap();
        band.clearState();
        band.redesign(sampleRate);
    }
}

void EqBank::process(juce::AudioBuffer<float>& buffer) noexcept
{
    if (! prepared)
        return;

    const int channels = std::min(buffer.getNumChannels(), maxChannels);
    const int numSamples = buffer.getNumSamples();

    if (channels <= 0 || numSamples <= 0)
        return;

    float* channelData[maxChannels] {};

    for (int channel = 0; channel < channels; ++channel)
        channelData[channel] = buffer.getWritePointer(channel);

    int soloIndex = -1;

    for (int index = 0; index < maxBands; ++index)
    {
        if (bands[index].target.solo)
        {
            soloIndex = index;
            break;
        }
    }

    if (soloIndex != activeSolo)
    {
        activeSolo = soloIndex;
        auditionDirty = true;

        for (int channel = 0; channel < maxChannels; ++channel)
        {
            audition1[channel] = 0.0f;
            audition2[channel] = 0.0f;
        }
    }

    for (int sample = 0; sample < numSamples; ++sample)
    {
        bool anyActive = false;

        for (auto& band : bands)
        {
            band.frequency.next();
            band.gain.next();
            band.q.next();
            band.mix.next();

            const bool restingBypass = (! band.target.enabled) && (! band.mix.moving)
                                       && band.mix.value < 1.0e-6f;

            if (restingBypass)
            {
                if (! band.stateSilent)
                    band.clearState();

                continue;
            }

            band.stateSilent = false;

            // Rebuild from the smoothed controls, and only while they are
            // moving. A settled coefficient set is already the one those
            // controls describe, so a static mix does not pay for tan().
            if (band.designDirty || band.frequency.moving || band.gain.moving || band.q.moving)
                band.redesign(sampleRate);

            anyActive = true;
        }

        if (activeSolo >= 0)
        {
            auto& soloBand = bands[activeSolo];

            if (auditionDirty || soloBand.frequency.moving || soloBand.q.moving)
            {
                const DesignedBand designed = designBand(EqType::bandPass,
                                                        soloBand.frequency.value,
                                                        0.0f,
                                                        auditionQ(soloBand.q.value),
                                                        1,
                                                        sampleRate);

                if (designed.svfCount > 0)
                    audition = designed.svf[0];

                auditionDirty = false;
            }

            for (int channel = 0; channel < channels; ++channel)
            {
                channelData[channel][sample] = tickSvf(audition1[channel],
                                                       audition2[channel],
                                                       channelData[channel][sample],
                                                       audition.g,
                                                       audition.k,
                                                       audition.m0,
                                                       audition.m1,
                                                       audition.m2);
            }

            continue;
        }

        if (! anyActive)
            continue;

        for (int channel = 0; channel < channels; ++channel)
        {
            float sampleValue = channelData[channel][sample];

            for (auto& band : bands)
            {
                const bool restingBypass = (! band.target.enabled) && (! band.mix.moving)
                                           && band.mix.value < 1.0e-6f;

                if (restingBypass)
                    continue;

                const float wet = band.processSample(sampleValue, channel);
                const float mix = band.mix.value;
                sampleValue += (wet - sampleValue) * mix;
            }

            channelData[channel][sample] = sampleValue;
        }
    }
}

} // namespace lindir
