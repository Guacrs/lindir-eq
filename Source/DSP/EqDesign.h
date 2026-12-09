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
// (public domain): the analog peaking and shelving transfer functions (the
// shelf cutoff is shifted by sqrt(A) the way Andrew Simper's linear SVF mixes
// do). They are matched to that analog magnitude at the true frequency rather
// than through a bilinear map, so a bell or shelf near Nyquist keeps its analog
// width and shape instead of being squeezed toward the top of the band. The
// poles are the analog poles mapped exactly (impulse invariance), and the
// numerator is a weighted least-squares fit of the magnitude-squared response,
// which is linear in three power-spectrum terms (Martin Vicanek, "Matched
// Second Order Digital Filters", 2016, describes that parameterisation). A cut
// is the exact reciprocal of the matching boost, so it is designed as that
// boost and inverted. The fitted biquad is then rewritten as an equivalent
// trapezoidal-integrated state-variable filter (Vadim Zavalishin, The Art of
// VA Filter Design), which is the runtime topology. That form stays stable
// while frequency, Q, and gain move, which a coefficient-interpolated direct
// form does not.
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

// The analog prototype a section stands for, kept for Natural Phase, which
// compares the digital phase with the analog phase. analogWc is that
// prototype's cutoff in radians per sample. 0 means the section is a plain
// bilinear map of (k, m0, m1, m2) at 2 atan(g).
struct SvfCoeff
{
    float g = 0.0f;
    float k = 0.0f;
    float m0 = 1.0f;
    float m1 = 0.0f;
    float m2 = 0.0f;
    float analogWc = 0.0f;
    float analogK = 0.0f;
    float analogM0 = 1.0f;
    float analogM1 = 0.0f;
    float analogM2 = 0.0f;
};

enum class PoleKind
{
    lowpass,
    highpass,
    lowShelf,
    highShelf,
    // mix0 * input + mix1 * lowpass: any first-order section.
    mix
};

struct PoleCoeff
{
    float g = 0.0f;
    PoleKind kind = PoleKind::lowpass;
    float linearGain = 1.0f;
    float mix0 = 1.0f;
    float mix1 = 0.0f;
    // Analog prototype analogM0 + analogM1 * wc / (s + wc), wc = analogWc.
    // 0 means the section is a bilinear map at 2 atan(g).
    float analogWc = 0.0f;
    float analogM0 = 1.0f;
    float analogM1 = 0.0f;
};

// One first-order section's output from the shared one-pole lowpass.
template <typename Sample>
inline Sample poleOutput(const PoleCoeff& coeff, Sample input, Sample lowpass) noexcept
{
    switch (coeff.kind)
    {
        case PoleKind::lowpass:
            return lowpass;
        case PoleKind::highpass:
            return input - lowpass;
        case PoleKind::lowShelf:
            return input + (static_cast<Sample>(coeff.linearGain) - Sample(1)) * lowpass;
        case PoleKind::highShelf:
            return input + (static_cast<Sample>(coeff.linearGain) - Sample(1)) * (input - lowpass);
        case PoleKind::mix:
            return static_cast<Sample>(coeff.mix0) * input + static_cast<Sample>(coeff.mix1) * lowpass;
    }

    return input;
}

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

// The band frequency in radians per sample, under the same limit.
inline double bandOmega(double hz, double sampleRate) noexcept
{
    return 6.28318530717958647692 * clampFrequency(hz, sampleRate) / sampleRate;
}

inline float clampQ(float q) noexcept
{
    return std::max(minimumQ, std::min(maximumQ, q));
}

namespace detail
{

// Matched-magnitude sections. Everything below runs in double and is only
// called while a band's controls move, or once when they settle.

// H(s) = (n2 s^2 + n1 s + n0) / (s^2 + k s + 1), with s = j w / wc.
struct AnalogBiquad
{
    double wc = 1.0;
    double k = 1.0;
    double n2 = 1.0;
    double n1 = 0.0;
    double n0 = 1.0;
};

// b0 + b1 z^-1 + b2 z^-2 over 1 + a1 z^-1 + a2 z^-2.
struct DigitalBiquad
{
    double b0 = 1.0;
    double b1 = 0.0;
    double b2 = 0.0;
    double a1 = 0.0;
    double a2 = 0.0;
};

inline constexpr double pi = 3.14159265358979323846;
// Poles above this are held here. The numerator fit still targets the true
// analog curve, so only the shape right at the top of the band is approximate.
inline constexpr double matchedPoleLimit = 0.9 * pi;
inline constexpr int matchedFitPoints = 24;

inline double analogBiquadPower(const AnalogBiquad& analog, double omega) noexcept
{
    const double w = omega / analog.wc;
    const double w2 = w * w;
    const double numRe = analog.n0 - analog.n2 * w2;
    const double numIm = analog.n1 * w;
    const double denRe = 1.0 - w2;
    const double denIm = analog.k * w;
    const double den = denRe * denRe + denIm * denIm;
    return den > 1.0e-300 ? (numRe * numRe + numIm * numIm) / den : 1.0;
}

// Analog poles mapped exactly, z = exp(s T). Over-damped pairs are two real
// poles, written so neither exponent cancels.
inline void matchedPoles(double wc, double k, double& a1, double& a2) noexcept
{
    const double w = std::min(wc, matchedPoleLimit);
    const double zeta = 0.5 * k;

    if (zeta < 1.0)
    {
        const double r = std::exp(-zeta * w);
        a1 = -2.0 * r * std::cos(w * std::sqrt(1.0 - zeta * zeta));
        a2 = r * r;
        return;
    }

    const double root = std::sqrt(zeta * zeta - 1.0);
    const double slow = std::exp(-w / (zeta + root));
    const double fast = std::exp(-w * (zeta + root));
    a1 = -(slow + fast);
    a2 = slow * fast;
}

// |N(e^jw)|^2 = B0 (1 - p) + B1 p + B2 4 p (1 - p), p = sin^2(w / 2). B0 pins
// the DC gain. B1 and B2 come from a least-squares fit of the target power,
// weighted by its inverse so the error is relative (close to an error in dB).
inline DigitalBiquad matchedBiquad(const AnalogBiquad& analog) noexcept
{
    DigitalBiquad out;
    matchedPoles(analog.wc, analog.k, out.a1, out.a2);
    const double A0 = (1.0 + out.a1 + out.a2) * (1.0 + out.a1 + out.a2);
    const double A1 = (1.0 - out.a1 + out.a2) * (1.0 - out.a1 + out.a2);
    const double A2 = -4.0 * out.a2;
    const double B0 = analogBiquadPower(analog, 0.0) * A0;

    const double top = 0.995 * pi;
    const double bottom = std::min(analog.wc, 0.5) / 30.0;
    const double ratio = std::pow(top / bottom, 1.0 / static_cast<double>(matchedFitPoints - 1));
    double s11 = 0.0, s12 = 0.0, s22 = 0.0, r1 = 0.0, r2 = 0.0;
    double omega = bottom;

    for (int index = 0; index < matchedFitPoints; ++index, omega *= ratio)
    {
        const double half = std::sin(0.5 * omega);
        const double p1 = half * half;
        const double p0 = 1.0 - p1;
        const double p2 = 4.0 * p0 * p1;
        const double target = analogBiquadPower(analog, omega) * (A0 * p0 + A1 * p1 + A2 * p2);

        if (! (target > 1.0e-300))
            continue;

        const double u1 = p1 / target;
        const double u2 = p2 / target;
        const double v = (target - B0 * p0) / target;
        s11 += u1 * u1;
        s12 += u1 * u2;
        s22 += u2 * u2;
        r1 += u1 * v;
        r2 += u2 * v;
    }

    double B1 = analogBiquadPower(analog, pi) * A1;
    double B2 = 0.0;
    const double det = s11 * s22 - s12 * s12;

    if (std::abs(det) > 1.0e-12 * s11 * s22)
    {
        B1 = (r1 * s22 - r2 * s12) / det;
        B2 = (s11 * r2 - s12 * r1) / det;
    }
    else if (s22 > 0.0)
    {
        B2 = (r2 - s12 * B1) / s22;
    }

    // Back from power terms to a minimum-phase numerator.
    const double root0 = std::sqrt(std::max(B0, 0.0));
    const double root1 = std::sqrt(std::max(B1, 0.0));
    const double W = 0.5 * (root0 + root1);
    B2 = std::max(B2, -W * W);
    out.b0 = 0.5 * (W + std::sqrt(W * W + B2));
    out.b1 = 0.5 * (root0 - root1);
    out.b2 = out.b0 > 0.0 ? -B2 / (4.0 * out.b0) : 0.0;
    return out;
}

inline DigitalBiquad invertBiquad(const DigitalBiquad& in) noexcept
{
    if (std::abs(in.b0) < 1.0e-300)
        return {};

    DigitalBiquad out;
    out.b0 = 1.0 / in.b0;
    out.b1 = in.a1 / in.b0;
    out.b2 = in.a2 / in.b0;
    out.a1 = in.b1 / in.b0;
    out.a2 = in.b2 / in.b0;
    return out;
}

// The trapezoidal SVF is the bilinear map of (m0 s^2 + (m0 k + m1) s + m0 + m2)
// / (s^2 + k s + 1) at s = (1 / g) (z - 1) / (z + 1). Undo that map to read
// g, k, and the mix weights off any stable biquad.
inline SvfCoeff svfFromBiquad(const DigitalBiquad& biquad) noexcept
{
    const double d2 = 1.0 - biquad.a1 + biquad.a2;
    const double d1 = 2.0 * (1.0 - biquad.a2);
    const double d0 = 1.0 + biquad.a1 + biquad.a2;
    const double n2 = biquad.b0 - biquad.b1 + biquad.b2;
    const double n1 = 2.0 * (biquad.b0 - biquad.b2);
    const double n0 = biquad.b0 + biquad.b1 + biquad.b2;
    SvfCoeff coeff;

    if (! (d2 > 0.0) || ! (d0 > 0.0))
        return coeff;

    const double g = std::sqrt(d0 / d2);
    const double k = d1 * g / d0;
    const double m0 = n2 / d2;
    coeff.g = static_cast<float>(g);
    coeff.k = static_cast<float>(k);
    coeff.m0 = static_cast<float>(m0);
    coeff.m1 = static_cast<float>(n1 * g / d0 - m0 * k);
    coeff.m2 = static_cast<float>(n0 / d0 - m0);
    return coeff;
}

inline void keepAnalog(SvfCoeff& coeff, const SvfCoeff& analog, double wc) noexcept
{
    coeff.analogWc = static_cast<float>(wc);
    coeff.analogK = analog.k;
    coeff.analogM0 = analog.m0;
    coeff.analogM1 = analog.m1;
    coeff.analogM2 = analog.m2;
}

// First order: (b0 + b1 z^-1) / (1 + a1 z^-1).
struct DigitalPole
{
    double b0 = 1.0;
    double b1 = 0.0;
    double a1 = 0.0;
};

// Low-shelf boost (s + L wc) / (s + wc), L > 1, pole mapped exactly and the
// Nyquist power fitted the same way as the biquad.
inline DigitalPole matchedLowShelfPoleBoost(double wc, double linear) noexcept
{
    DigitalPole out;
    out.a1 = -std::exp(-std::min(wc, matchedPoleLimit));
    const double A0 = (1.0 + out.a1) * (1.0 + out.a1);
    const double A1 = (1.0 - out.a1) * (1.0 - out.a1);
    const double B0 = linear * linear * A0;
    const double top = 0.995 * pi;
    const double bottom = std::min(wc, 0.5) / 30.0;
    const double ratio = std::pow(top / bottom, 1.0 / static_cast<double>(matchedFitPoints - 1));
    double suu = 0.0, suv = 0.0;
    double omega = bottom;

    for (int index = 0; index < matchedFitPoints; ++index, omega *= ratio)
    {
        const double half = std::sin(0.5 * omega);
        const double p1 = half * half;
        const double p0 = 1.0 - p1;
        const double w = omega / wc;
        const double power = (w * w + linear * linear) / (w * w + 1.0);
        const double target = power * (A0 * p0 + A1 * p1);
        const double u = p1 / target;
        const double v = (target - B0 * p0) / target;
        suu += u * u;
        suv += u * v;
    }

    const double B1 = suu > 0.0 ? std::max(suv / suu, 0.0) : A1;
    const double root0 = std::sqrt(B0);
    const double root1 = std::sqrt(B1);
    out.b0 = 0.5 * (root0 + root1);
    out.b1 = 0.5 * (root0 - root1);
    return out;
}

// The one-pole lowpass is c (1 + z^-1) / (1 + a1 z^-1), a1 = (g - 1) / (g + 1),
// c = g / (1 + g); any first-order section is mix0 + mix1 times it.
inline PoleCoeff poleFromDigital(const DigitalPole& pole) noexcept
{
    PoleCoeff coeff;
    const double g = (1.0 + pole.a1) / (1.0 - pole.a1);
    const double c = g / (1.0 + g);
    const double m0 = (pole.b0 - pole.b1) / (1.0 - pole.a1);
    coeff.g = static_cast<float>(g);
    coeff.kind = PoleKind::mix;
    coeff.mix0 = static_cast<float>(m0);
    coeff.mix1 = static_cast<float>(c > 0.0 ? (pole.b0 - m0) / c : 0.0);
    return coeff;
}

// First-order low or high shelf with its pole at wc and a gain of gainDb at
// the far end, matched to (s + L wc) / (s + wc) or (L s + wc) / (s + wc).
// Each case is the boost design, reciprocal or scaled:
//   low cut  = 1 / boost(wc / L)       high boost = L / boost(wc / L)
//   high cut = boost(wc) / L
inline PoleCoeff matchedShelfPole(double wc, double gainDb, bool high) noexcept
{
    const double linear = std::exp(std::abs(gainDb) * (2.302585092994046 / 20.0));
    const bool boost = gainDb > 0.0;
    const double signedLinear = boost ? linear : 1.0 / linear;

    // Settled well below Nyquist: the bilinear one-pole is as close and
    // cheaper (see analogSettled below for the biquads).
    {
        bool settled = true;
        const double farEnd = high ? signedLinear : 1.0;

        for (const double omega : { 0.5 * pi, 0.75 * pi, pi })
        {
            const std::complex<double> s(0.0, omega);
            const std::complex<double> lowpass = wc / (s + wc);
            const std::complex<double> response = high ? signedLinear + (1.0 - signedLinear) * lowpass
                                                       : 1.0 + (signedLinear - 1.0) * lowpass;
            const double db = 20.0 * std::log10(std::max(std::abs(response) / farEnd, 1.0e-300));

            if (std::abs(db) >= 0.005)
            {
                settled = false;
                break;
            }
        }

        if (settled || std::abs(gainDb) < 1.0e-6)
        {
            PoleCoeff pole;
            pole.g = static_cast<float>(std::min(std::tan(0.5 * std::min(wc, 0.99 * pi)), 1.0e4));
            pole.kind = high ? PoleKind::highShelf : PoleKind::lowShelf;
            pole.linearGain = static_cast<float>(signedLinear);
            return pole;
        }
    }

    const bool useShifted = high == boost;
    DigitalPole design = matchedLowShelfPoleBoost(useShifted ? wc / linear : wc, linear);

    if (high ? boost : ! boost)
    {
        // Reciprocal, and the high boost is also scaled by L.
        const double scale = high ? linear : 1.0;
        DigitalPole flipped;
        flipped.b0 = scale / design.b0;
        flipped.b1 = scale * design.a1 / design.b0;
        flipped.a1 = design.b1 / design.b0;
        design = flipped;
    }
    else if (high)
    {
        design.b0 /= linear;
        design.b1 /= linear;
    }

    PoleCoeff coeff = poleFromDigital(design);
    coeff.analogWc = static_cast<float>(wc);
    coeff.analogM0 = static_cast<float>(high ? signedLinear : 1.0);
    coeff.analogM1 = static_cast<float>(high ? 1.0 - signedLinear : signedLinear - 1.0);
    return coeff;
}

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

// Where the analog curve has already reached its far-end level well below
// Nyquist, the bilinear map is as close as the fit (closer for a narrow
// low-frequency band) and costs a tan() instead of a fit, so it is kept there.
// The test is the analog level at a half, three quarters, and all of Nyquist.
inline constexpr double bilinearSettledDb = 0.005;
// A shelf this resonant is a peak and a dip close together, which neither
// design follows well near Nyquist; the bilinear one is the safer of the two.
inline constexpr double matchedShelfMaxQ = 12.0;

inline bool analogSettled(const SvfCoeff& analog, double wc, double farEndDb) noexcept
{
    AnalogBiquad curve;
    curve.wc = wc;
    curve.k = analog.k;
    curve.n2 = analog.m0;
    curve.n1 = static_cast<double>(analog.m0) * analog.k + analog.m1;
    curve.n0 = static_cast<double>(analog.m0) + analog.m2;

    for (const double omega : { 0.5 * pi, 0.75 * pi, pi })
    {
        const double db = 10.0 * std::log10(std::max(analogBiquadPower(curve, omega), 1.0e-300));

        if (std::abs(db - farEndDb) >= bilinearSettledDb)
            return false;
    }

    return true;
}

// The cookbook bell, matched to its analog magnitude at the true frequency.
// omega is the band frequency in radians per sample.
inline SvfCoeff matchedBellCoeff(double omega, double q, double gainDb)
{
    const SvfCoeff analog = bellCoeff(std::tan(0.5 * std::min(omega, 0.99 * pi)), q, gainDb);

    if (std::abs(gainDb) < 1.0e-6 || analogSettled(analog, omega, 0.0))
        return analog;

    const double A = std::exp(std::abs(gainDb) * (2.302585092994046 / 40.0));
    AnalogBiquad boost;
    boost.wc = omega;
    boost.k = 1.0 / (q * A);
    boost.n2 = 1.0;
    boost.n1 = boost.k * A * A;
    boost.n0 = 1.0;
    DigitalBiquad digital = matchedBiquad(boost);

    if (gainDb < 0.0)
        digital = invertBiquad(digital);

    SvfCoeff coeff = svfFromBiquad(digital);
    keepAnalog(coeff, analog, omega);
    return coeff;
}

// The Simper shelf, matched the same way. Every case comes from the low-shelf
// boost, whose poles sit at omega / sqrt(A), below the band frequency:
//   low cut = 1 / boost    high boost = A^2 / boost    high cut = boost / A^2
inline SvfCoeff matchedShelfCoeff(double omega, double q, double gainDb, bool high)
{
    const SvfCoeff analog = shelfCoeff(std::tan(0.5 * std::min(omega, 0.99 * pi)), q, gainDb, high);
    const double signedRoot = std::exp(gainDb * (2.302585092994046 / 80.0));
    const double analogWc = high ? omega * signedRoot : omega / signedRoot;

    if (std::abs(gainDb) < 1.0e-6 || q > matchedShelfMaxQ || analogSettled(analog, analogWc, high ? gainDb : 0.0))
        return analog;

    const double A = std::exp(std::abs(gainDb) * (2.302585092994046 / 40.0));
    AnalogBiquad boost;
    boost.wc = omega / std::sqrt(A);
    boost.k = 1.0 / q;
    boost.n2 = 1.0;
    boost.n1 = boost.k * A;
    boost.n0 = A * A;
    DigitalBiquad digital = matchedBiquad(boost);
    const bool positive = gainDb > 0.0;

    if (high == positive)
    {
        const double scale = high ? A * A : 1.0;
        digital = invertBiquad(digital);
        digital.b0 *= scale;
        digital.b1 *= scale;
        digital.b2 *= scale;
    }
    else if (high)
    {
        digital.b0 /= A * A;
        digital.b1 /= A * A;
        digital.b2 /= A * A;
    }

    SvfCoeff coeff = svfFromBiquad(digital);
    keepAnalog(coeff, analog, analogWc);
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
    return std::abs(poleOutput(coeff, std::complex<double>(1.0, 0.0), lowpass));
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

        if (std::abs(stepDb) < 1.0e-6)
        {
            PoleCoeff pole;
            pole.g = static_cast<float>(cutoffWarp(hz, sampleRate));
            pole.kind = PoleKind::lowShelf;
            pole.linearGain = static_cast<float>(std::exp(stepDb * (2.302585092994046 / 20.0)));
            appendPole(designed, pole);
        }
        else
        {
            appendPole(designed, matchedShelfPole(bandOmega(hz, sampleRate), stepDb, false));
        }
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
    const double omega = bandOmega(frequency, sampleRate);
    const double userQ = std::max(0.1, std::min(80.0, q));

    // Every section after the first is the same Butterworth shelf, so it is
    // designed once.
    SvfCoeff butterworthSection;

    for (int index = 0; index < biquads; ++index)
    {
        if (index == 0)
        {
            appendSvf(designed, matchedShelfCoeff(omega, userQ, gainEach, high));
            continue;
        }

        if (index == 1)
            butterworthSection = matchedShelfCoeff(omega, static_cast<double>(butterworthQ), gainEach, high);

        appendSvf(designed, butterworthSection);
    }

    if (poles > 0)
    {
        if (std::abs(gainEach) < 1.0e-6)
        {
            PoleCoeff pole;
            pole.g = static_cast<float>(cutoffWarp(frequency, sampleRate));
            pole.kind = high ? PoleKind::highShelf : PoleKind::lowShelf;
            pole.linearGain = 1.0f;
            appendPole(designed, pole);
        }
        else
        {
            appendPole(designed, matchedShelfPole(omega, gainEach, high));
        }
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
            detail::appendSvf(designed, detail::matchedBellCoeff(bandOmega(frequency, sampleRate), q, gain));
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
