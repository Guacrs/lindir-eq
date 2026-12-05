// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <algorithm>
#include <cmath>
#include <complex>

namespace lindir
{

// Minimum-phase EQ sections.
//
// Bell and shelf magnitudes follow Robert Bristow-Johnson's Audio EQ Cookbook
// (public domain): the analog peaking and shelving transfer functions, mapped
// with a bilinear prewarp so the stated frequency lands on the digital cutoff.
// The runtime topology is a trapezoidal-integrated state-variable filter
// (Vadim Zavalishin, The Art of VA Filter Design; the shelf cutoff is shifted
// by sqrt(A) the way Andrew Simper's linear SVF mixes do). That form stays
// stable while frequency, Q, and gain move, which a coefficient-interpolated
// direct form does not.
//
// Cuts are cascaded Butterworth sections (one-pole for the leftover odd order,
// SVF biquads otherwise) using Q = 1 / (2 sin((2k-1) pi / (2n))). The band's
// Q scales only the most resonant section, and Q = 1/sqrt(2) leaves a pure
// Butterworth cascade. Notch and band-pass are a single SVF.

inline constexpr int maxBands = 24;
inline constexpr int maxSvfSections = 16;
inline constexpr int maxPoleSections = 12;

enum class EqType
{
    bell = 0,
    lowShelf,
    highShelf,
    lowCut,
    highCut,
    notch,
    tilt,
    bandPass,
    flatTilt,
    allPass,
    count
};

// The last entry is the brickwall cut: a very high Butterworth order.
inline constexpr int slopeDbPerOctave[] = { 6, 12, 18, 24, 30, 36, 48, 72, 96, 192 };
inline constexpr int slopeChoiceCount = 10;
inline constexpr int brickwallSlopeDb = 192;
inline constexpr float butterworthQ = 0.7071067811865476f;

inline constexpr float minimumFrequencyHz = 10.0f;
inline constexpr float maximumFrequencyHz = 30000.0f;
inline constexpr float minimumGainDb = -30.0f;
inline constexpr float maximumGainDb = 30.0f;
inline constexpr float minimumQ = 0.025f;
inline constexpr float maximumQ = 40.0f;

enum class StereoPlacement
{
    stereo = 0,
    left,
    right,
    mid,
    side,
    count
};

inline constexpr int stereoPlacementCount = static_cast<int>(StereoPlacement::count);

// Dynamic gain is added to the static band gain. Range is signed: positive
// boosts once the detector is above threshold, negative cuts.
inline constexpr float dynamicThresholdMinDb = -80.0f;
inline constexpr float dynamicThresholdMaxDb = 0.0f;
inline constexpr float dynamicThresholdDefaultDb = -24.0f;
inline constexpr float dynamicRangeMinDb = -30.0f;
inline constexpr float dynamicRangeMaxDb = 30.0f;
inline constexpr float dynamicRangeDefaultDb = 0.0f;
inline constexpr float dynamicAttackMinMs = 0.1f;
inline constexpr float dynamicAttackMaxMs = 500.0f;
inline constexpr float dynamicAttackDefaultMs = 10.0f;
inline constexpr float dynamicReleaseMinMs = 5.0f;
inline constexpr float dynamicReleaseMaxMs = 2000.0f;
inline constexpr float dynamicReleaseDefaultMs = 100.0f;

struct DynamicTarget
{
    bool enabled = false;
    bool external = false;
    float thresholdDb = dynamicThresholdDefaultDb;
    float rangeDb = dynamicRangeDefaultDb;
    float attackMs = dynamicAttackDefaultMs;
    float releaseMs = dynamicReleaseDefaultMs;
    // Per-bin dynamics in the spectral stage instead of the band's own gain.
    bool spectral = false;
};

inline bool dynamicShape(EqType type) noexcept
{
    return type == EqType::bell || type == EqType::lowShelf || type == EqType::highShelf;
}

struct BandTarget
{
    bool enabled = false;
    EqType type = EqType::bell;
    float frequencyHz = 1000.0f;
    float gainDb = 0.0f;
    float q = 1.0f;
    int slopeIndex = 1;
    bool solo = false;
    StereoPlacement placement = StereoPlacement::stereo;
    DynamicTarget dynamic;
    // Which surround channels the band plays on, as a ChannelRoute index.
    // 0 is All. MultiPath applies it; the stages below never see it.
    int channelRoute = 0;
};

// Band-pass audition is wide enough to hear the band's region and narrow
// enough that a very high Q does not turn the solo into a click.
inline float auditionQ(float q) noexcept
{
    return std::max(0.5f, std::min(8.0f, q));
}

struct SvfCoeff
{
    float g = 0.0f;
    float k = 0.0f;
    float m0 = 1.0f;
    float m1 = 0.0f;
    float m2 = 0.0f;
};

enum class PoleKind
{
    lowpass,
    highpass,
    lowShelf,
    highShelf
};

struct PoleCoeff
{
    float g = 0.0f;
    PoleKind kind = PoleKind::lowpass;
    float linearGain = 1.0f;
};

struct DesignedBand
{
    int svfCount = 0;
    SvfCoeff svf[maxSvfSections] {};
    int poleCount = 0;
    PoleCoeff pole[maxPoleSections] {};
    float makeup = 1.0f;
};

// Gain scale is a multiplier. 1 leaves every band gain as written.
inline float scaledGainDb(float gainDb, float gainScale) noexcept
{
    return std::max(minimumGainDb, std::min(maximumGainDb, gainDb * gainScale));
}

inline int slopeDbForIndex(int index) noexcept
{
    const int clamped = std::max(0, std::min(slopeChoiceCount - 1, index));
    return slopeDbPerOctave[clamped];
}

inline int slopeIndexForDb(int slopeDb) noexcept
{
    int best = 0;
    int bestDistance = 1000;

    for (int index = 0; index < slopeChoiceCount; ++index)
    {
        const int distance = std::abs(slopeDbPerOctave[index] - slopeDb);

        if (distance < bestDistance)
        {
            best = index;
            bestDistance = distance;
        }
    }

    return best;
}

inline double clampFrequency(double hz, double sampleRate) noexcept
{
    const double limit = std::max(10.0, sampleRate * 0.45);
    return std::max(10.0, std::min(limit, hz));
}

inline double cutoffWarp(double hz, double sampleRate) noexcept
{
    const double g = std::tan(3.14159265358979323846 * clampFrequency(hz, sampleRate) / sampleRate);
    return std::min(g, 1.0e4);
}

inline float clampQ(float q) noexcept
{
    return std::max(minimumQ, std::min(maximumQ, q));
}

namespace detail
{

inline void appendSvf(DesignedBand& band, const SvfCoeff& coeff)
{
    if (band.svfCount < maxSvfSections)
        band.svf[band.svfCount++] = coeff;
}

inline void appendPole(DesignedBand& band, const PoleCoeff& coeff)
{
    if (band.poleCount < maxPoleSections)
        band.pole[band.poleCount++] = coeff;
}

inline double butterworthSectionQ(int order, int section) noexcept
{
    const double angle = (2.0 * static_cast<double>(section) - 1.0) * 3.14159265358979323846
                       / (2.0 * static_cast<double>(order));
    return 1.0 / (2.0 * std::sin(angle));
}

inline SvfCoeff bellCoeff(double g, double q, double gainDb)
{
    const double A = std::exp(gainDb * (2.302585092994046 / 40.0));
    const double k = 1.0 / (q * A);
    SvfCoeff coeff;
    coeff.g = static_cast<float>(g);
    coeff.k = static_cast<float>(k);
    coeff.m0 = 1.0f;
    coeff.m1 = static_cast<float>(k * (A * A - 1.0));
    coeff.m2 = 0.0f;
    return coeff;
}

inline SvfCoeff shelfCoeff(double g, double q, double gainDb, bool high)
{
    const double A = std::exp(gainDb * (2.302585092994046 / 40.0));
    const double shifted = high ? g * std::sqrt(A) : g / std::sqrt(std::max(A, 1.0e-8));
    const double k = 1.0 / q;
    SvfCoeff coeff;
    coeff.g = static_cast<float>(std::min(shifted, 1.0e4));
    coeff.k = static_cast<float>(k);

    if (high)
    {
        coeff.m0 = static_cast<float>(A * A);
        coeff.m1 = static_cast<float>(k * (1.0 - A) * A);
        coeff.m2 = static_cast<float>(1.0 - A * A);
    }
    else
    {
        coeff.m0 = 1.0f;
        coeff.m1 = static_cast<float>(k * (A - 1.0));
        coeff.m2 = static_cast<float>(A * A - 1.0);
    }

    return coeff;
}

inline SvfCoeff cutCoeff(double g, double q, bool highpass)
{
    const double k = 1.0 / q;
    SvfCoeff coeff;
    coeff.g = static_cast<float>(g);
    coeff.k = static_cast<float>(k);

    if (highpass)
    {
        coeff.m0 = 1.0f;
        coeff.m1 = static_cast<float>(-k);
        coeff.m2 = -1.0f;
    }
    else
    {
        coeff.m0 = 0.0f;
        coeff.m1 = 0.0f;
        coeff.m2 = 1.0f;
    }

    return coeff;
}

inline SvfCoeff notchCoeff(double g, double q)
{
    const double k = 1.0 / q;
    SvfCoeff coeff;
    coeff.g = static_cast<float>(g);
    coeff.k = static_cast<float>(k);
    coeff.m0 = 1.0f;
    coeff.m1 = static_cast<float>(-k);
    coeff.m2 = 0.0f;
    return coeff;
}

inline SvfCoeff allPassCoeff(double g, double q)
{
    const double k = 1.0 / q;
    SvfCoeff coeff;
    coeff.g = static_cast<float>(g);
    coeff.k = static_cast<float>(k);
    coeff.m0 = 1.0f;
    coeff.m1 = static_cast<float>(-2.0 * k);
    coeff.m2 = 0.0f;
    return coeff;
}

inline double onePoleLinearMagnitude(const PoleCoeff& coeff, double frequency, double sampleRate)
{
    const double nyquist = sampleRate * 0.49;
    const double hz = std::max(1.0, std::min(nyquist, frequency));
    const double omega = 6.28318530717958647692 * hz / sampleRate;
    const std::complex<double> z = std::polar(1.0, omega);
    const double g = static_cast<double>(coeff.g);
    const double alpha = (1.0 - g) / (1.0 + g);
    const double beta = (2.0 * g) / (1.0 + g);
    const std::complex<double> denom = z - alpha;

    if (std::abs(denom) < 1.0e-18)
        return 1.0;

    const std::complex<double> state = beta / denom;
    const std::complex<double> lowpass = (g * (1.0 - state)) / (1.0 + g) + state;
    const double shelf = static_cast<double>(coeff.linearGain);
    std::complex<double> response = lowpass;

    switch (coeff.kind)
    {
        case PoleKind::lowpass:
            response = lowpass;
            break;
        case PoleKind::highpass:
            response = 1.0 - lowpass;
            break;
        case PoleKind::lowShelf:
            response = 1.0 + (shelf - 1.0) * lowpass;
            break;
        case PoleKind::highShelf:
            response = 1.0 + (shelf - 1.0) * (1.0 - lowpass);
            break;
    }

    return std::abs(response);
}

// A straight slope on the log-frequency axis, pivoted so the band frequency
// stays at 0 dB. Low shelves one octave apart add up to that slope.
inline void appendFlatTilt(DesignedBand& designed, double pivotHz, double dbPerOctave, double sampleRate)
{
    constexpr int sections = 10;
    const double fStart = 30.0;
    const double fEnd = std::min(16000.0, sampleRate * 0.45);
    const double octaves = std::log(fEnd / fStart) / std::log(2.0);
    const double stepDb = sections > 0 ? -dbPerOctave * (octaves / static_cast<double>(sections)) : 0.0;

    for (int index = 0; index < sections; ++index)
    {
        const double fraction = sections == 1 ? 0.5 : static_cast<double>(index) / static_cast<double>(sections - 1);
        const double hz = fStart * std::pow(fEnd / fStart, fraction);
        PoleCoeff pole;
        pole.g = static_cast<float>(cutoffWarp(hz, sampleRate));
        pole.kind = PoleKind::lowShelf;
        pole.linearGain = static_cast<float>(std::exp(stepDb * (2.302585092994046 / 20.0)));
        appendPole(designed, pole);
    }

    double magnitude = 1.0;

    for (int index = 0; index < designed.poleCount; ++index)
        magnitude *= onePoleLinearMagnitude(designed.pole[index], pivotHz, sampleRate);

    if (magnitude > 1.0e-8)
        designed.makeup = static_cast<float>(1.0 / magnitude);
}

inline SvfCoeff bandPassCoeff(double g, double q, double gainDb)
{
    const double k = 1.0 / q;
    const double linear = std::exp(gainDb * (2.302585092994046 / 20.0));
    SvfCoeff coeff;
    coeff.g = static_cast<float>(g);
    coeff.k = static_cast<float>(k);
    coeff.m0 = 0.0f;
    coeff.m1 = static_cast<float>(linear * k);
    coeff.m2 = 0.0f;
    return coeff;
}

inline void appendShelfOfOrder(DesignedBand& designed, double frequency, double q, double gainDb,
                               int order, double sampleRate, bool high)
{
    const int biquads = order / 2;
    const int poles = order - biquads * 2;
    const int sections = biquads + poles;
    const double gainEach = sections > 0 ? gainDb / static_cast<double>(sections) : gainDb;
    const double g = cutoffWarp(frequency, sampleRate);
    const double userQ = std::max(0.1, std::min(80.0, q));

    for (int index = 0; index < biquads; ++index)
    {
        const double sectionQ = index == 0 ? userQ : static_cast<double>(butterworthQ);
        appendSvf(designed, shelfCoeff(g, sectionQ, gainEach, high));
    }

    if (poles > 0)
    {
        PoleCoeff pole;
        pole.g = static_cast<float>(g);
        pole.kind = high ? PoleKind::highShelf : PoleKind::lowShelf;
        pole.linearGain = static_cast<float>(std::exp(gainEach * (2.302585092994046 / 20.0)));
        appendPole(designed, pole);
    }
}

inline void appendCutOfOrder(DesignedBand& designed, double frequency, double q, int order,
                             double sampleRate, bool highpass)
{
    const int biquads = order / 2;
    const double g = cutoffWarp(frequency, sampleRate);
    const double userScale = q / static_cast<double>(butterworthQ);
    int resonantIndex = 0;
    double resonantQ = 0.0;

    for (int index = 0; index < biquads; ++index)
    {
        const double sectionQ = butterworthSectionQ(order, index + 1);

        if (sectionQ > resonantQ)
        {
            resonantQ = sectionQ;
            resonantIndex = index;
        }
    }

    for (int index = 0; index < biquads; ++index)
    {
        double sectionQ = butterworthSectionQ(order, index + 1);

        if (index == resonantIndex)
            sectionQ = std::max(0.1, std::min(80.0, sectionQ * userScale));

        appendSvf(designed, cutCoeff(g, sectionQ, highpass));
    }

    if ((order % 2) != 0)
    {
        PoleCoeff pole;
        pole.g = static_cast<float>(g);
        pole.kind = highpass ? PoleKind::highpass : PoleKind::lowpass;
        pole.linearGain = 1.0f;
        appendPole(designed, pole);
    }
}

} // namespace detail

inline DesignedBand designBand(EqType type, float frequencyHz, float gainDb, float qValue,
                               int slopeIndex, double sampleRate)
{
    DesignedBand designed;

    if (sampleRate < 1000.0)
        return designed;

    const double frequency = static_cast<double>(frequencyHz);
    const double q = static_cast<double>(clampQ(qValue));
    const double gain = static_cast<double>(gainDb);
    const int order = std::max(1, slopeDbForIndex(slopeIndex) / 6);
    const double g = cutoffWarp(frequency, sampleRate);

    switch (type)
    {
        case EqType::bell:
            detail::appendSvf(designed, detail::bellCoeff(g, q, gain));
            break;

        case EqType::lowShelf:
            detail::appendShelfOfOrder(designed, frequency, q, gain, order, sampleRate, false);
            break;

        case EqType::highShelf:
            detail::appendShelfOfOrder(designed, frequency, q, gain, order, sampleRate, true);
            break;

        case EqType::lowCut:
            detail::appendCutOfOrder(designed, frequency, q, order, sampleRate, true);
            break;

        case EqType::highCut:
            detail::appendCutOfOrder(designed, frequency, q, order, sampleRate, false);
            break;

        case EqType::notch:
            detail::appendSvf(designed, detail::notchCoeff(g, q));
            break;

        case EqType::tilt:
            detail::appendShelfOfOrder(designed, frequency, q, -gain, order, sampleRate, false);
            detail::appendShelfOfOrder(designed, frequency, q, gain, order, sampleRate, true);
            break;

        case EqType::bandPass:
            detail::appendSvf(designed, detail::bandPassCoeff(g, q, gain));
            break;

        case EqType::flatTilt:
            detail::appendFlatTilt(designed, frequency, gain, sampleRate);
            break;

        case EqType::allPass:
            detail::appendSvf(designed, detail::allPassCoeff(g, q));
            break;

        case EqType::count:
            break;
    }

    return designed;
}

template <typename Sample>
inline Sample tickSvf(Sample& s1, Sample& s2, Sample input, Sample g, Sample k, Sample m0, Sample m1, Sample m2) noexcept
{
    const Sample a1 = Sample(1) / (Sample(1) + g * (g + k));
    const Sample a2 = g * a1;
    const Sample a3 = g * a2;
    const Sample v3 = input - s2;
    const Sample v1 = a1 * s1 + a2 * v3;
    const Sample v2 = s2 + a2 * s1 + a3 * v3;
    s1 = Sample(2) * v1 - s1;
    s2 = Sample(2) * v2 - s2;
    return m0 * input + m1 * v1 + m2 * v2;
}

template <typename Sample>
inline Sample tickPole(Sample& state, Sample input, Sample g) noexcept
{
    const Sample v = g * (input - state) / (Sample(1) + g);
    const Sample lowpass = v + state;
    state = lowpass + v;
    return lowpass;
}

} // namespace lindir
