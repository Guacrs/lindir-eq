// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "EqDesign.h"

namespace lindir
{

// Per-band dynamic gain, kept off the static EQ design.
//
// The detector is a unity-gain filter on the band's own input: a band-pass
// for a bell, a low-pass for a low shelf, and a high-pass for a high shelf.
// A short peak hold turns that into a level. Above threshold the signed range
// is applied; below it the added gain returns to zero. Attack and release are
// the time constants of that gain, so the band coefficients follow a continuous
// curve. Other shapes leave the gain alone. An external trigger listens to the
// sidechain instead of the band input. Either way the detector is the band's
// own frequency region.
class DynamicGain
{
public:
    void prepare(double sampleRate) noexcept;
    void reset() noexcept;
    void setGainScale(float scale) noexcept { gainScale = scale; }
    void setBand(int index, const DynamicTarget& target) noexcept;

    // Added gain in dB for this sample. inputL/inputR are the band input.
    // sideL/sideR are the sidechain for this sample; sideChannels is 0 when
    // that bus is not connected.
    float tick(int index,
               float inputL,
               float inputR,
               int channels,
               EqType type,
               StereoPlacement placement,
               float frequencyHz,
               float q,
               float sideL,
               float sideR,
               int sideChannels) noexcept;

private:
    struct Band
    {
        bool enabled = false;
        bool external = false;
        float thresholdDb = dynamicThresholdDefaultDb;
        float rangeDb = dynamicRangeDefaultDb;
        float attackMs = dynamicAttackDefaultMs;
        float releaseMs = dynamicReleaseDefaultMs;
        float attackCoeff = 1.0f;
        float releaseCoeff = 1.0f;
        float gainDb = 0.0f;
        float peak = 0.0f;
        int heardPlacement = -1;
        int heardExternal = -1;
        EqType detectorType = EqType::count;
        float detectorHz = -1.0f;
        float detectorQ = -1.0f;
        DesignedBand detector;
        float svf1[2][maxSvfSections] {};
        float svf2[2][maxSvfSections] {};
        float pole[2][maxPoleSections] {};
    };

    float coefficient(float milliseconds) const noexcept;
    void refreshCoefficients(Band& band) noexcept;
    void clearDetector(Band& band) noexcept;
    void rebuildDetector(Band& band, EqType type, float frequencyHz, float q) noexcept;
    float filterSample(Band& band, float input, int channel) noexcept;
    float glide(Band& band, float wanted, bool engage) noexcept;

    Band bands[maxBands];
    double sampleRate = 48000.0;
    float gainScale = 1.0f;
    float detectorReleaseCoeff = 1.0f;
};

} // namespace lindir
