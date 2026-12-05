// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#include "DynamicGain.h"

#include <algorithm>
#include <cmath>

namespace lindir
{

float DynamicGain::coefficient(float milliseconds) const noexcept
{
    const double seconds = std::max(0.00005, static_cast<double>(milliseconds) * 0.001);
    const double rate = sampleRate > 1000.0 ? sampleRate : 48000.0;
    return static_cast<float>(1.0 - std::exp(-1.0 / (seconds * rate)));
}

void DynamicGain::refreshCoefficients(Band& band) noexcept
{
    band.attackCoeff = coefficient(band.attackMs);
    band.releaseCoeff = coefficient(band.releaseMs);
}

void DynamicGain::clearDetector(Band& band) noexcept
{
    for (int channel = 0; channel < 2; ++channel)
    {
        for (int section = 0; section < maxSvfSections; ++section)
        {
            band.svf1[channel][section] = 0.0f;
            band.svf2[channel][section] = 0.0f;
        }

        for (int section = 0; section < maxPoleSections; ++section)
            band.pole[channel][section] = 0.0f;
    }
}

void DynamicGain::prepare(double newSampleRate) noexcept
{
    sampleRate = newSampleRate > 1000.0 ? newSampleRate : 48000.0;
    // Long enough to hold a sine crest, short enough that the gain envelope
    // (the user's attack and release) is what the timing follows.
    detectorReleaseCoeff = coefficient(12.0f);
    reset();
}

void DynamicGain::reset() noexcept
{
    for (auto& band : bands)
    {
        band.gainDb = 0.0f;
        band.peak = 0.0f;
        band.heardPlacement = -1;
        band.heardExternal = -1;
        band.detectorType = EqType::count;
        band.detectorHz = -1.0f;
        band.detectorQ = -1.0f;
        band.detector = DesignedBand {};
        clearDetector(band);
        refreshCoefficients(band);
    }
}

void DynamicGain::setBand(int index, const DynamicTarget& target) noexcept
{
    if (index < 0 || index >= maxBands)
        return;

    auto& band = bands[index];
    // A spectral band's dynamics live in the spectral stage, not here.
    band.enabled = target.enabled && ! target.spectral;
    band.external = target.external;
    band.thresholdDb = std::max(dynamicThresholdMinDb, std::min(dynamicThresholdMaxDb, target.thresholdDb));
    band.rangeDb = std::max(dynamicRangeMinDb, std::min(dynamicRangeMaxDb, target.rangeDb));

    const float attack = std::max(dynamicAttackMinMs, std::min(dynamicAttackMaxMs, target.attackMs));
    const float release = std::max(dynamicReleaseMinMs, std::min(dynamicReleaseMaxMs, target.releaseMs));

    if (std::abs(attack - band.attackMs) > 0.001f || std::abs(band.attackCoeff) < 1.0e-8f)
    {
        band.attackMs = attack;
        band.attackCoeff = coefficient(attack);
    }

    if (std::abs(release - band.releaseMs) > 0.001f || std::abs(band.releaseCoeff) < 1.0e-8f)
    {
        band.releaseMs = release;
        band.releaseCoeff = coefficient(release);
    }
}

void DynamicGain::rebuildDetector(Band& band, EqType type, float frequencyHz, float q) noexcept
{
    const float hz = std::max(minimumFrequencyHz, std::min(maximumFrequencyHz, frequencyHz));
    const bool shapeChanged = band.detectorType != type;

    if (type == EqType::bell)
    {
        const float detectorQ = std::max(0.5f, std::min(10.0f, q));

        if (! shapeChanged
            && std::abs(band.detectorHz - hz) < 0.05f
            && std::abs(band.detectorQ - detectorQ) < 0.001f
            && (band.detector.svfCount > 0 || band.detector.poleCount > 0))
            return;

        band.detector = designBand(EqType::bandPass, hz, 0.0f, detectorQ, slopeIndexForDb(12), sampleRate);
        band.detectorQ = detectorQ;
    }
    else if (type == EqType::lowShelf)
    {
        if (! shapeChanged
            && std::abs(band.detectorHz - hz) < 0.05f
            && (band.detector.svfCount > 0 || band.detector.poleCount > 0))
            return;

        band.detector = designBand(EqType::highCut, hz, 0.0f, butterworthQ, 12, sampleRate);
        band.detectorQ = butterworthQ;
    }
    else
    {
        if (! shapeChanged
            && std::abs(band.detectorHz - hz) < 0.05f
            && (band.detector.svfCount > 0 || band.detector.poleCount > 0))
            return;

        band.detector = designBand(EqType::lowCut, hz, 0.0f, butterworthQ, 12, sampleRate);
        band.detectorQ = butterworthQ;
    }

    band.detectorType = type;
    band.detectorHz = hz;

    if (shapeChanged)
        clearDetector(band);
}

float DynamicGain::filterSample(Band& band, float input, int channel) noexcept
{
    const int ch = channel == 0 ? 0 : 1;
    float output = input;
    const DesignedBand& designed = band.detector;

    for (int section = 0; section < designed.svfCount; ++section)
    {
        const SvfCoeff& coeff = designed.svf[section];
        output = tickSvf(band.svf1[ch][section],
                         band.svf2[ch][section],
                         output,
                         coeff.g,
                         coeff.k,
                         coeff.m0,
                         coeff.m1,
                         coeff.m2);
    }

    for (int section = 0; section < designed.poleCount; ++section)
    {
        const PoleCoeff& coeff = designed.pole[section];
        const float lowpass = tickPole(band.pole[ch][section], output, coeff.g);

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

float DynamicGain::glide(Band& band, float wanted, bool engage) noexcept
{
    if (! std::isfinite(wanted))
        wanted = 0.0f;

    wanted = std::max(-120.0f, std::min(120.0f, wanted));

    if (! std::isfinite(band.gainDb))
        band.gainDb = 0.0f;

    const float delta = wanted - band.gainDb;

    if (std::abs(delta) < 1.0e-5f)
    {
        band.gainDb = wanted;
        return band.gainDb;
    }

    const float coeff = engage ? band.attackCoeff : band.releaseCoeff;
    band.gainDb += delta * std::max(0.0f, std::min(1.0f, coeff));

    if (! std::isfinite(band.gainDb))
        band.gainDb = 0.0f;

    return band.gainDb;
}

float DynamicGain::tick(int index,
                        float inputL,
                        float inputR,
                        int channels,
                        EqType type,
                        StereoPlacement placement,
                        float frequencyHz,
                        float q,
                        float sideL,
                        float sideR,
                        int sideChannels) noexcept
{
    if (index < 0 || index >= maxBands)
        return 0.0f;

    Band& band = bands[index];

    // Cuts, notches, tilt, and the other shapes do not take dynamic gain.
    // Dropping it here matches a type change, which already rebuilds the band.
    if (! dynamicShape(type))
    {
        if (std::abs(band.gainDb) < 1.0e-6f)
            return 0.0f;

        band.gainDb = 0.0f;
        band.peak = 0.0f;
        return 0.0f;
    }

    if (! band.enabled)
        return glide(band, 0.0f, false);

    // Range 0, and nothing still releasing, is the static band.
    if (std::abs(band.rangeDb * gainScale) <= 1.0e-6f && std::abs(band.gainDb) <= 1.0e-6f)
        return 0.0f;

    const int placementIndex = static_cast<int>(placement);
    const int externalFlag = band.external ? 1 : 0;

    if (band.heardPlacement != placementIndex || band.heardExternal != externalFlag)
    {
        band.heardPlacement = placementIndex;
        band.heardExternal = externalFlag;
        clearDetector(band);
    }

    float heardL = inputL;
    float heardR = inputR;
    int heardChannels = channels;

    if (band.external)
    {
        if (sideChannels <= 0)
        {
            heardL = 0.0f;
            heardR = 0.0f;
            heardChannels = 1;
        }
        else
        {
            heardL = sideL;
            heardR = sideR;
            heardChannels = sideChannels;
        }
    }

    rebuildDetector(band, type, frequencyHz, q);

    float sources[2] = { heardL, heardR };
    int sourceChannels[2] = { 0, 1 };
    int sourceCount = 1;

    if (heardChannels < 2 || placement == StereoPlacement::left)
    {
        sources[0] = heardL;
        sourceChannels[0] = 0;
    }
    else if (placement == StereoPlacement::right)
    {
        sources[0] = heardR;
        sourceChannels[0] = 0;
    }
    else if (placement == StereoPlacement::mid)
    {
        sources[0] = 0.5f * (heardL + heardR);
        sourceChannels[0] = 0;
    }
    else if (placement == StereoPlacement::side)
    {
        sources[0] = 0.5f * (heardL - heardR);
        sourceChannels[0] = 0;
    }
    else
    {
        sources[0] = heardL;
        sources[1] = heardR;
        sourceChannels[0] = 0;
        sourceChannels[1] = 1;
        sourceCount = std::max(1, std::min(2, heardChannels));
    }

    float loudest = 0.0f;

    for (int source = 0; source < sourceCount; ++source)
    {
        const float detected = filterSample(band, sources[source], sourceChannels[source]);

        if (! std::isfinite(detected))
        {
            clearDetector(band);
            continue;
        }

        loudest = std::max(loudest, std::abs(detected));
    }

    if (loudest >= band.peak)
        band.peak = loudest;
    else
        band.peak += (loudest - band.peak) * detectorReleaseCoeff;

    if (! std::isfinite(band.peak) || band.peak < 1.0e-8f)
        band.peak = 0.0f;

    const float levelDb = 20.0f * std::log10(std::max(band.peak, 1.0e-7f));
    const bool hot = std::isfinite(levelDb) && levelDb >= band.thresholdDb;
    const float wanted = hot ? band.rangeDb * gainScale : 0.0f;
    return glide(band, wanted, hot);
}

} // namespace lindir
