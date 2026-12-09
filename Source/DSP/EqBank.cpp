// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#include "EqBank.h"

#include <cmath>

static_assert(std::atomic<float>::is_always_lock_free,
              "The dynamic-gain meter is read on the message thread and must stay lock-free.");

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
    float effectiveGain = gain.value + dynamicDb;

    if (! std::isfinite(effectiveGain))
        effectiveGain = std::isfinite(gain.value) ? gain.value : 0.0f;

    effectiveGain = std::max(-120.0f, std::min(120.0f, effectiveGain));
    designed = designBand(target.type,
                          frequency.value,
                          effectiveGain,
                          q.value,
                          target.slopeIndex,
                          sampleRate);
    const bool unityBell = target.type == EqType::bell && std::abs(effectiveGain) < 1.0e-6f;
    const bool unityShelf = (target.type == EqType::lowShelf || target.type == EqType::highShelf
                             || target.type == EqType::tilt || target.type == EqType::flatTilt)
                            && std::abs(effectiveGain) < 1.0e-6f;
    transparent = unityBell || unityShelf;
    designDirty = false;
    designStale = false;
    stateSilent = false;
}

void EqBank::Band::refreshDesign(double sampleRate, bool changing, int interval) noexcept
{
    if (designDirty)
    {
        redesign(sampleRate);
        redesignCountdown = interval;
        return;
    }

    if (changing)
    {
        if (--redesignCountdown <= 0)
        {
            redesign(sampleRate);
            redesignCountdown = interval;
        }
        else
        {
            designStale = true;
        }

        return;
    }

    if (designStale)
    {
        redesign(sampleRate);
        redesignCountdown = 0;
    }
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

        output = poleOutput(coeff, output, lowpass);
    }

    return output * designed.makeup;
}

void EqBank::Band::applyPending() noexcept
{
    if (! pending)
        return;

    pending = false;
    target.type = pendingType;
    target.slopeIndex = pendingSlope;
    target.placement = pendingPlacement;
    // The band is silent here, so its old filter memory can go.
    clearState();
    designDirty = true;
}

void EqBank::prepare(double newSampleRate, int)
{
    sampleRate = newSampleRate > 1000.0 ? newSampleRate : 48000.0;
    const float coefficient = static_cast<float>(1.0 - std::exp(-1.0 / (smoothSeconds * sampleRate)));
    duckStep = static_cast<float>(1.0 / std::max(1.0, switchFadeSeconds * sampleRate));
    redesignInterval = std::max(1, static_cast<int>(std::lround(sampleRate / 12000.0)));
    dynamics.setGainScale(gainScale);
    dynamics.prepare(sampleRate);

    for (auto& band : bands)
    {
        band.frequency.setCoefficient(coefficient);
        band.gain.setCoefficient(coefficient);
        band.q.setCoefficient(coefficient);
        band.mix.setCoefficient(coefficient);
        band.frequency.snap();
        band.gain.snap();
        band.q.snap();
        band.applyPending();
        band.mix.assign(band.target.enabled ? 1.0f : 0.0f);
        band.mix.snap();
        band.duck = 1.0f;
        band.dynamicDb = 0.0f;
        band.clearState();
        band.redesign(sampleRate);
    }

    prepared = true;
    publishDynamicGain();
}

void EqBank::reset() noexcept
{
    dynamics.reset();

    for (auto& band : bands)
    {
        band.frequency.snap();
        band.gain.snap();
        band.q.snap();
        band.applyPending();
        band.mix.assign(band.target.enabled ? 1.0f : 0.0f);
        band.mix.snap();
        band.duck = 1.0f;
        band.dynamicDb = 0.0f;
        band.clearState();
        band.redesign(sampleRate);
    }

    publishDynamicGain();
}

void EqBank::setTarget(int index, const BandTarget& target) noexcept
{
    if (index < 0 || index >= maxBands)
        return;

    auto& band = bands[index];
    const bool discreteChange = band.target.type != target.type
                             || band.target.slopeIndex != target.slopeIndex
                             || band.target.placement != target.placement;
    const bool audible = prepared && band.mix.value > 1.0e-6f && band.target.enabled;

    band.target.enabled = target.enabled;
    band.target.solo = target.solo;

    if (band.pending || (discreteChange && audible))
    {
        // Fade out first. A later change while fading just replaces what
        // will be switched in.
        band.pending = true;
        band.pendingType = target.type;
        band.pendingSlope = target.slopeIndex;
        band.pendingPlacement = target.placement;
    }
    else
    {
        band.target.type = target.type;
        band.target.slopeIndex = target.slopeIndex;

        if (band.target.placement != target.placement)
        {
            band.target.placement = target.placement;
            band.clearState();
        }
    }
    band.frequency.assign(std::max(minimumFrequencyHz, std::min(maximumFrequencyHz, target.frequencyHz)));
    band.gain.assign(scaledGainDb(target.gainDb, gainScale));
    band.q.assign(clampQ(target.q));
    band.mix.assign(target.enabled ? 1.0f : 0.0f);
    dynamics.setGainScale(gainScale);
    dynamics.setBand(index, target.dynamic);
    band.designDirty = true;
    auditionDirty = true;
}

void EqBank::snapTargets() noexcept
{
    dynamics.reset();

    for (auto& band : bands)
    {
        band.frequency.snap();
        band.gain.snap();
        band.q.snap();
        band.applyPending();
        band.mix.assign(band.target.enabled ? 1.0f : 0.0f);
        band.mix.snap();
        band.duck = 1.0f;
        band.dynamicDb = 0.0f;
        band.clearState();
        band.redesign(sampleRate);
    }

    publishDynamicGain();
}

void EqBank::publishDynamicGain() noexcept
{
    for (int index = 0; index < maxBands; ++index)
    {
        const auto& band = bands[index];
        const bool restingBypass = (! band.target.enabled) && (! band.mix.moving)
                                   && band.mix.value < 1.0e-6f;
        float shown = 0.0f;

        if (activeSolo < 0 && ! restingBypass && std::isfinite(band.dynamicDb))
            shown = band.dynamicDb;

        dynamicMeter[index].store(shown, std::memory_order_relaxed);
    }
}

void EqBank::process(juce::AudioBuffer<float>& buffer, const juce::AudioBuffer<float>* sidechain) noexcept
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

    const float* sideData[2] = { nullptr, nullptr };
    int sideChannels = 0;

    if (sidechain != nullptr && sidechain->getNumSamples() >= numSamples && sidechain->getNumChannels() > 0)
    {
        sideChannels = std::min(2, sidechain->getNumChannels());
        sideData[0] = sidechain->getReadPointer(0);

        if (sideChannels > 1)
            sideData[1] = sidechain->getReadPointer(1);
    }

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

            if (band.pending)
            {
                band.duck -= duckStep;

                if (band.duck <= 0.0f)
                {
                    band.duck = 0.0f;
                    band.applyPending();
                }
            }
            else if (band.duck < 1.0f)
            {
                band.duck = std::min(1.0f, band.duck + duckStep);
            }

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
            // controls describe, so a static mix does not pay for a design.
            // The rebuild itself happens in the band loop below, together
            // with any dynamic gain change, so the two share one countdown.
            band.controlsMoving = band.frequency.moving || band.gain.moving || band.q.moving;

            if (band.controlsMoving)
                band.designStale = true;

            anyActive = true;
        }

        auto blend = [] (float dry, float wet, float mix) noexcept
        {
            return dry + (wet - dry) * mix;
        };

        auto filtered = [&] (Band& band, float input, int channel) noexcept
        {
            return blend(input, band.processSample(input, channel), band.mix.value * band.duck);
        };

        auto auditioned = [&] (float input, int channel) noexcept
        {
            return tickSvf(audition1[channel],
                           audition2[channel],
                           input,
                           audition.g,
                           audition.k,
                           audition.m0,
                           audition.m1,
                           audition.m2);
        };

        // One channel has no left/right split and no side component, so every
        // placement processes that channel the way a stereo band would.
        auto effectivePlacement = [&] (StereoPlacement placement) noexcept
        {
            return channels < 2 ? StereoPlacement::stereo : placement;
        };

        auto applyStereo = [&] (Band* band, float& left, float& right, bool useAudition) noexcept
        {
            const auto place = effectivePlacement(band != nullptr ? band->target.placement : StereoPlacement::stereo);

            if (place == StereoPlacement::stereo || place == StereoPlacement::left || place == StereoPlacement::right)
            {
                if (place != StereoPlacement::right)
                    left = useAudition ? auditioned(left, 0) : filtered(*band, left, 0);

                if (channels > 1 && place != StereoPlacement::left)
                    right = useAudition ? auditioned(right, 1) : filtered(*band, right, 1);

                return;
            }

            const float mid = 0.5f * (left + right);
            const float side = 0.5f * (left - right);

            if (place == StereoPlacement::mid)
            {
                const float processed = useAudition ? auditioned(mid, 0) : filtered(*band, mid, 0);
                left = processed + side;
                right = processed - side;
                return;
            }

            const float processed = useAudition ? auditioned(side, 0) : filtered(*band, side, 0);
            left = mid + processed;
            right = mid - processed;
        };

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

            float left = channelData[0][sample];
            float right = channels > 1 ? channelData[1][sample] : 0.0f;
            applyStereo(&soloBand, left, right, true);
            channelData[0][sample] = left;

            if (channels > 1)
                channelData[1][sample] = right;

            continue;
        }

        if (! anyActive)
            continue;

        float left = channelData[0][sample];
        float right = channels > 1 ? channelData[1][sample] : 0.0f;

        for (auto& band : bands)
        {
            const bool restingBypass = (! band.target.enabled) && (! band.mix.moving)
                                       && band.mix.value < 1.0e-6f;

            if (restingBypass)
                continue;

            const int bandIndex = static_cast<int>(&band - bands);
            const float sideL = sideData[0] != nullptr ? sideData[0][sample] : 0.0f;
            const float sideR = sideData[1] != nullptr ? sideData[1][sample] : 0.0f;
            const float added = dynamics.tick(bandIndex,
                                               left,
                                               right,
                                               channels,
                                               band.target.type,
                                               band.target.placement,
                                               band.frequency.value,
                                               band.q.value,
                                               sideL,
                                               sideR,
                                               sideChannels);

            const bool dynamicMoved = ! std::isfinite(band.dynamicDb) || std::abs(added - band.dynamicDb) > 1.0e-6f;

            if (dynamicMoved)
                band.dynamicDb = std::isfinite(added) ? added : 0.0f;

            band.refreshDesign(sampleRate, dynamicMoved || band.controlsMoving, redesignInterval);

            applyStereo(&band, left, right, false);
        }

        channelData[0][sample] = left;

        if (channels > 1)
            channelData[1][sample] = right;
    }

    publishDynamicGain();
}

} // namespace lindir
