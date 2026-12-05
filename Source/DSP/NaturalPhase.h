// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "State/ParameterIDs.h"
#include "EqDesign.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <complex>
#include <cmath>

namespace lindir
{

// Natural phase keeps a fixed group-delay budget so the host latency does not
// jump when a band moves. Four samples at 48 kHz is 83 microseconds. The
// all-pass below spends part of that budget; an integer delay makes up the rest
// so the reported latency stays on this value.
inline int naturalPhaseLatencySamples(double sampleRate) noexcept
{
    const double rate = sampleRate > 1000.0 ? sampleRate : 48000.0;
    const int samples = static_cast<int>(std::lround(4.0 * rate / 48000.0));
    return std::max(1, std::min(48, samples));
}

inline int latencySamplesForMode(ProcessingMode mode, double sampleRate) noexcept
{
    switch (mode)
    {
        case ProcessingMode::naturalPhase:
            return naturalPhaseLatencySamples(sampleRate);

        case ProcessingMode::linearPhase:
            // Stage 6b. Not selectable yet, and it must not report a fake delay.
            return 0;

        case ProcessingMode::zeroLatency:
        case ProcessingMode::count:
            break;
    }

    return 0;
}

// Bells and shelves are all-pass corrected, so their magnitude matches the
// minimum-phase bank. 0.05 dB is the measurement tolerance for a settled sine
// (windowing and the 10 ms coefficient slew), not an EQ error.
inline constexpr float naturalPhaseMagnitudeToleranceDb = 0.05f;

// Passband phase of the analog SVF, minus the minimum-phase SVF, in degrees.
// correctedErrorDegrees is the residual after the natural-phase all-pass and
// its own low-frequency delay. rawErrorDegrees is the same residual with no
// all-pass. A constant delay cancels in both, so a smaller corrected error
// means the all-pass actually moved the phase toward the analog curve.
struct AnalogPhaseMatch
{
    float rawErrorDegrees = 0.0f;
    float correctedErrorDegrees = 0.0f;
    bool allpassApplied = false;
    float allpassA = 0.0f;
};

namespace phaseDetail
{

inline constexpr int phaseGridCount = 64;
inline constexpr double phaseWeightFloorDb = -18.0;
inline constexpr double minimumImprovementDegrees = 0.45;
inline constexpr double minimumImprovementRatio = 0.20;
inline constexpr double pi = 3.14159265358979323846;

inline std::complex<double> svfResponse(const SvfCoeff& coeff, double omega) noexcept
{
    const std::complex<double> z = std::polar(1.0, omega);
    const double g = static_cast<double>(coeff.g);
    const double k = static_cast<double>(coeff.k);
    const double a1 = 1.0 / (1.0 + g * (g + k));
    const double a2 = g * a1;
    const double a3 = g * a2;
    const std::complex<double> diag1 = z - (2.0 * a1 - 1.0);
    const std::complex<double> diag2 = z - (1.0 - 2.0 * a3);
    const std::complex<double> off(2.0 * a2, 0.0);
    const std::complex<double> rhs1(2.0 * a2, 0.0);
    const std::complex<double> rhs2(2.0 * a3, 0.0);
    const std::complex<double> det = diag1 * diag2 + off * off;

    if (std::abs(det) < 1.0e-18)
        return 1.0;

    const std::complex<double> s1 = (rhs1 * diag2 - off * rhs2) / det;
    const std::complex<double> s2 = (diag1 * rhs2 + off * rhs1) / det;
    const std::complex<double> v1 = a2 + a1 * s1 - a2 * s2;
    const std::complex<double> v2 = a3 + a2 * s1 + (1.0 - a3) * s2;
    return static_cast<double>(coeff.m0) + static_cast<double>(coeff.m1) * v1 + static_cast<double>(coeff.m2) * v2;
}

// Analog SVF at the true frequency. The audio SVF is the bilinear map of this
// prototype, so its phase equals this response at tan(w/2) rather than at w.
inline std::complex<double> analogSvfResponse(const SvfCoeff& coeff, double omega) noexcept
{
    const double g = std::min(static_cast<double>(coeff.g), 1.0e4);
    const double wc = 2.0 * std::atan(std::max(g, 0.0));

    if (wc < 1.0e-12)
        return 1.0;

    const std::complex<double> sn(0.0, omega / wc);
    const double k = static_cast<double>(coeff.k);
    const std::complex<double> den = sn * sn + k * sn + 1.0;

    if (std::abs(den) < 1.0e-18)
        return 1.0;

    const std::complex<double> lp = 1.0 / den;
    const std::complex<double> bp = sn * lp;
    return static_cast<double>(coeff.m0) + static_cast<double>(coeff.m1) * bp + static_cast<double>(coeff.m2) * lp;
}

inline std::complex<double> onePoleLowpass(double g, const std::complex<double>& z) noexcept
{
    const double alpha = (1.0 - g) / (1.0 + g);
    const double beta = (2.0 * g) / (1.0 + g);
    const std::complex<double> denom = z - alpha;

    if (std::abs(denom) < 1.0e-18)
        return 1.0;

    const std::complex<double> state = beta / denom;
    return (g * (1.0 - state)) / (1.0 + g) + state;
}

inline std::complex<double> poleResponse(const PoleCoeff& coeff, double omega) noexcept
{
    const std::complex<double> z = std::polar(1.0, omega);
    const double g = static_cast<double>(coeff.g);
    const std::complex<double> lowpass = onePoleLowpass(g, z);
    const double shelf = static_cast<double>(coeff.linearGain);

    switch (coeff.kind)
    {
        case PoleKind::lowpass:
            return lowpass;
        case PoleKind::highpass:
            return 1.0 - lowpass;
        case PoleKind::lowShelf:
            return 1.0 + (shelf - 1.0) * lowpass;
        case PoleKind::highShelf:
            return 1.0 + (shelf - 1.0) * (1.0 - lowpass);
    }

    return 1.0;
}

inline std::complex<double> analogPoleResponse(const PoleCoeff& coeff, double omega) noexcept
{
    const double g = std::min(static_cast<double>(coeff.g), 1.0e4);
    const double wc = 2.0 * std::atan(std::max(g, 0.0));
    const std::complex<double> s(0.0, omega);
    const std::complex<double> lowpass = wc < 1.0e-12 ? std::complex<double>(1.0, 0.0) : wc / (s + wc);
    const double shelf = static_cast<double>(coeff.linearGain);

    switch (coeff.kind)
    {
        case PoleKind::lowpass:
            return lowpass;
        case PoleKind::highpass:
            return 1.0 - lowpass;
        case PoleKind::lowShelf:
            return 1.0 + (shelf - 1.0) * lowpass;
        case PoleKind::highShelf:
            return 1.0 + (shelf - 1.0) * (1.0 - lowpass);
    }

    return 1.0;
}

inline void accumulate(const DesignedBand& designed, double omega,
                       std::complex<double>& digital, std::complex<double>& analog) noexcept
{
    for (int index = 0; index < designed.svfCount; ++index)
    {
        digital *= svfResponse(designed.svf[index], omega);
        analog *= analogSvfResponse(designed.svf[index], omega);
    }

    for (int index = 0; index < designed.poleCount; ++index)
    {
        digital *= poleResponse(designed.pole[index], omega);
        analog *= analogPoleResponse(designed.pole[index], omega);
    }
}

inline bool unityGainShape(EqType type, float gainDb) noexcept
{
    if (std::abs(gainDb) > 1.0e-4f)
        return false;

    return type == EqType::bell || type == EqType::lowShelf || type == EqType::highShelf
        || type == EqType::tilt || type == EqType::flatTilt;
}

inline double unwrapStep(double previous, double sample) noexcept
{
    double delta = sample - previous;

    while (delta > pi)
        delta -= 2.0 * pi;

    while (delta < -pi)
        delta += 2.0 * pi;

    return previous + delta;
}

// First-order all-pass (a + z^-1) / (1 + a z^-1). DC group delay is (1-a)/(1+a).
// Thiran's fractional-delay all-pass is this one-pole form; the coefficient here
// is chosen by a direct passband search, not taken from a table.
inline double allpassPhase(double a, double omega) noexcept
{
    const std::complex<double> zinv = std::polar(1.0, -omega);
    return std::arg((a + zinv) / (1.0 + a * zinv));
}

inline double allpassDcDelay(double a) noexcept
{
    return (1.0 - a) / (1.0 + a);
}

} // namespace phaseDetail

inline AnalogPhaseMatch measureAnalogPhaseMatch(const BandTarget* bands, int count, float gainScale, double sampleRate)
{
    AnalogPhaseMatch match;

    if (bands == nullptr || count <= 0 || sampleRate < 1000.0)
        return match;

    int soloIndex = -1;

    for (int index = 0; index < count; ++index)
    {
        if (bands[index].solo)
        {
            soloIndex = index;
            break;
        }
    }

    DesignedBand designedSolo;
    const bool soloing = soloIndex >= 0;

    if (soloing)
    {
        const auto& solo = bands[soloIndex];
        designedSolo = designBand(EqType::bandPass,
                                  solo.frequencyHz,
                                  0.0f,
                                  auditionQ(solo.q),
                                  1,
                                  sampleRate);
    }

    double omega[phaseDetail::phaseGridCount];
    double desired[phaseDetail::phaseGridCount];
    double weight[phaseDetail::phaseGridCount];
    double magnitude[phaseDetail::phaseGridCount];
    bool usable[phaseDetail::phaseGridCount];
    DesignedBand designedBands[maxBands];
    bool useBand[maxBands] {};

    if (! soloing)
    {
        for (int index = 0; index < count && index < maxBands; ++index)
        {
            const auto& band = bands[index];

            if (! band.enabled || phaseDetail::unityGainShape(band.type, scaledGainDb(band.gainDb, gainScale)))
                continue;

            designedBands[index] = designBand(band.type,
                                              band.frequencyHz,
                                              scaledGainDb(band.gainDb, gainScale),
                                              band.q,
                                              band.slopeIndex,
                                              sampleRate);
            useBand[index] = true;
        }
    }

    double peak = 0.0;
    double previous = 0.0;

    for (int bin = 0; bin < phaseDetail::phaseGridCount; ++bin)
    {
        const double fraction = phaseDetail::phaseGridCount == 1
                                    ? 0.0
                                    : static_cast<double>(bin) / static_cast<double>(phaseDetail::phaseGridCount - 1);
        const double hz = 30.0 * std::pow(std::min(18000.0, sampleRate * 0.45) / 30.0, fraction);
        omega[bin] = phaseDetail::pi * 2.0 * hz / sampleRate;

        std::complex<double> digital(1.0, 0.0);
        std::complex<double> analog(1.0, 0.0);

        if (soloing)
        {
            phaseDetail::accumulate(designedSolo, omega[bin], digital, analog);
        }
        else
        {
            for (int index = 0; index < count && index < maxBands; ++index)
                if (useBand[index])
                    phaseDetail::accumulate(designedBands[index], omega[bin], digital, analog);
        }

        const double digitalMagnitude = std::abs(digital);
        magnitude[bin] = digitalMagnitude;
        peak = std::max(peak, digitalMagnitude);
        usable[bin] = std::isfinite(digitalMagnitude) && digitalMagnitude > 1.0e-10 && std::abs(analog) > 1.0e-10
                   && std::isfinite(std::abs(analog));

        if (! usable[bin])
        {
            desired[bin] = bin == 0 ? 0.0 : previous;
            continue;
        }

        const double sample = std::arg(analog / digital);
        desired[bin] = bin == 0 ? sample : phaseDetail::unwrapStep(previous, sample);
        previous = desired[bin];
    }

    const double floor = std::pow(10.0, phaseDetail::phaseWeightFloorDb / 20.0);
    double weightSum = 0.0;

    for (int bin = 0; bin < phaseDetail::phaseGridCount; ++bin)
    {
        const double relative = peak > 1.0e-12 ? magnitude[bin] / peak : 0.0;
        weight[bin] = usable[bin] && relative > floor ? relative * relative : 0.0;
        weightSum += weight[bin];
    }

    if (weightSum < 1.0e-12)
        return match;

    for (int bin = 0; bin < phaseDetail::phaseGridCount; ++bin)
        weight[bin] /= weightSum;

    double raw = 0.0;

    for (int bin = 0; bin < phaseDetail::phaseGridCount; ++bin)
        raw += weight[bin] * std::abs(desired[bin]);

    const int latency = naturalPhaseLatencySamples(sampleRate);
    const double aMin = std::max(-0.58, (1.0 - static_cast<double>(latency)) / (1.0 + static_cast<double>(latency)));
    const double aMax = 0.90;
    constexpr int steps = 80;
    double best = raw;
    double bestA = 0.0;

    for (int step = 0; step < steps; ++step)
    {
        const double a = aMin + (aMax - aMin) * (static_cast<double>(step) / static_cast<double>(steps - 1));
        const double dcDelay = phaseDetail::allpassDcDelay(a);
        double unwrapped = 0.0;
        double score = 0.0;

        for (int bin = 0; bin < phaseDetail::phaseGridCount; ++bin)
        {
            const double sample = phaseDetail::allpassPhase(a, omega[bin]);
            unwrapped = bin == 0 ? sample : phaseDetail::unwrapStep(unwrapped, sample);
            const double residual = unwrapped + dcDelay * omega[bin] - desired[bin];
            score += weight[bin] * std::abs(residual);
        }

        if (score < best)
        {
            best = score;
            bestA = a;
        }
    }

    const double rawDegrees = raw * (180.0 / phaseDetail::pi);
    const double bestDegrees = best * (180.0 / phaseDetail::pi);
    const double improvement = rawDegrees - bestDegrees;
    const bool useful = rawDegrees > 0.0 && improvement >= phaseDetail::minimumImprovementDegrees
                     && improvement >= rawDegrees * phaseDetail::minimumImprovementRatio;

    match.rawErrorDegrees = static_cast<float>(rawDegrees);
    match.correctedErrorDegrees = static_cast<float>(useful ? bestDegrees : rawDegrees);
    match.allpassApplied = useful;
    match.allpassA = useful ? static_cast<float>(bestA) : 0.0f;
    return match;
}

// Runtime natural-phase stage. Zero Latency leaves the buffer alone once the
// mode crossfade has landed, so that path stays bit-exact with the v0.5 bank.
class NaturalPhaseStage
{
public:
    void prepare(double sampleRate, ProcessingMode mode) noexcept;
    void reset() noexcept;
    void setMode(ProcessingMode mode, bool snap) noexcept;
    void setGainScale(float scale) noexcept;
    void setBandTarget(int index, const BandTarget& target) noexcept;

    int latencySamples() const noexcept { return reportedLatency; }

    void clockBypassDelay(const juce::AudioBuffer<float>& dry) noexcept;
    void processBypassed(juce::AudioBuffer<float>& buffer) noexcept;
    void process(juce::AudioBuffer<float>& buffer) noexcept;

private:
    struct Line
    {
        static constexpr int capacity = 64;
        float data[capacity] {};
        int write = 0;

        void clear() noexcept
        {
            for (float& sample : data)
                sample = 0.0f;

            write = 0;
        }

        float read(int delay) const noexcept
        {
            int index = write - delay;
            index %= capacity;

            if (index < 0)
                index += capacity;

            return data[index];
        }

        void push(float sample) noexcept
        {
            data[write] = sample;
            write = (write + 1) % capacity;
        }
    };

    struct Allpass
    {
        float a = 0.0f;
        float x1 = 0.0f;
        float y1 = 0.0f;

        void clear() noexcept
        {
            x1 = 0.0f;
            y1 = 0.0f;
        }

        float process(float input) noexcept
        {
            const float output = a * input + x1 - a * y1;
            x1 = input;
            y1 = output;

            if (! std::isfinite(output))
            {
                clear();
                return input;
            }

            return output;
        }
    };

    void refit() noexcept;
    void clearProcessing() noexcept;
    static void slew(float& value, float target, float step) noexcept;

    BandTarget targets[maxBands] {};
    float gainScale = 1.0f;
    double sampleRate = 48000.0;
    ProcessingMode mode = ProcessingMode::zeroLatency;
    int reportedLatency = 0;
    int shapedDelay = 0;
    int shapedDelayFrom = 0;
    float delayMix = 1.0f;
    float coefficient = 0.0f;
    float coefficientTarget = 0.0f;
    float shapeMix = 0.0f;
    float shapeTarget = 0.0f;
    float modeMix = 0.0f;
    float modeTarget = 0.0f;
    float mixStep = 1.0f;
    float coefficientStep = 1.0f;
    bool dirty = true;
    bool processingCleared = true;

    Line pureLine[2];
    Line shapedLine[2];
    Line bypassLine[2];
    Allpass allpass[2];
};

} // namespace lindir
