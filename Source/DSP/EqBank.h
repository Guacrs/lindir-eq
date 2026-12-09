// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "DynamicGain.h"
#include "EqDesign.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <atomic>

namespace lindir
{

// Series bank of up to 24 bands. Continuous parameters are smoothed in the
// audio thread and the SVF coefficients are rebuilt from those smoothed
// values, so automation never interpolates through an unstable coefficient set.
// DynamicGain adds a per-band offset in dB on bell and shelf shapes.
class EqBank
{
public:
    void prepare(double sampleRate, int samplesPerBlock);

    // True while a band is fading out or back in around a discrete change.
    bool isSwitching(int index) const noexcept
    {
        return index >= 0 && index < maxBands && (bands[index].pending || bands[index].duck < 1.0f);
    }
    void reset() noexcept;
    void setTarget(int index, const BandTarget& target) noexcept;
    void setGainScale(float scale) noexcept
    {
        gainScale = scale;
        dynamics.setGainScale(scale);
    }
    void snapTargets() noexcept;
    void process(juce::AudioBuffer<float>& buffer, const juce::AudioBuffer<float>* sidechain = nullptr) noexcept;

    // Last dynamic gain applied to this band, in dB. The audio thread stores
    // it once per block; the editor loads it. No allocation and no lock.
    float dynamicGainDb(int index) const noexcept
    {
        if (index < 0 || index >= maxBands)
            return 0.0f;

        return dynamicMeter[index].load(std::memory_order_relaxed);
    }

    void silenceDynamicMeter() noexcept
    {
        for (auto& meter : dynamicMeter)
            meter.store(0.0f, std::memory_order_relaxed);
    }

private:
    static constexpr int maxChannels = 2;
    static constexpr double smoothSeconds = 0.01;
    // A type, slope, or placement change cannot be slewed. The band fades to
    // dry over this time, switches while silent, and fades back in.
    static constexpr double switchFadeSeconds = 0.005;

    struct Smoother
    {
        float value = 0.0f;
        float target = 0.0f;
        float coefficient = 1.0f;
        bool moving = false;

        void setCoefficient(float newCoefficient) noexcept { coefficient = newCoefficient; }

        void assign(float newTarget) noexcept
        {
            const float scale = 1.0f + std::abs(newTarget);

            if (std::abs(newTarget - target) > 1.0e-6f * scale)
            {
                target = newTarget;
                moving = true;
            }
        }

        void snap() noexcept
        {
            value = target;
            moving = false;
        }

        float next() noexcept
        {
            if (! moving)
                return value;

            const float delta = target - value;
            const float scale = 1.0f + std::abs(target);

            if (std::abs(delta) < 1.0e-5f * scale)
            {
                value = target;
                moving = false;
                return value;
            }

            value += delta * coefficient;
            return value;
        }
    };

    struct Band
    {
        BandTarget target;
        Smoother frequency;
        Smoother gain;
        Smoother q;
        Smoother mix;
        DesignedBand designed;
        float svf1[maxChannels][maxSvfSections] {};
        float svf2[maxChannels][maxSvfSections] {};
        float pole[maxChannels][maxPoleSections] {};
        float dynamicDb = 0.0f;
        // Linear duck for discrete changes. 1 is the band fully in.
        float duck = 1.0f;
        bool pending = false;
        EqType pendingType = EqType::bell;
        int pendingSlope = 0;
        StereoPlacement pendingPlacement = StereoPlacement::stereo;
        bool transparent = true;
        bool designDirty = true;
        bool stateSilent = true;
        // While a control or the dynamic gain moves, the coefficients are
        // rebuilt every redesignInterval samples rather than every sample;
        // designStale marks a skipped rebuild so the settled value is exact.
        int redesignCountdown = 0;
        bool designStale = false;
        bool controlsMoving = false;

        void clearState() noexcept;
        void applyPending() noexcept;
        void redesign(double sampleRate) noexcept;
        void refreshDesign(double sampleRate, bool changing, int interval) noexcept;
        float processSample(float input, int channel) noexcept;
    };

    void publishDynamicGain() noexcept;

    Band bands[maxBands];
    DynamicGain dynamics;
    std::atomic<float> dynamicMeter[maxBands] {};
    float gainScale = 1.0f;
    double sampleRate = 48000.0;
    // About 0.08 ms: 4 samples at 44.1 and 48 kHz, 8 at 88.2 and 96 kHz.
    int redesignInterval = 4;
    float duckStep = 1.0f;
    bool prepared = false;
    int activeSolo = -1;
    bool auditionDirty = true;
    SvfCoeff audition {};
    float audition1[maxChannels] {};
    float audition2[maxChannels] {};
};

} // namespace lindir
