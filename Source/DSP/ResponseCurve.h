// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "EqDesign.h"

#include <complex>
#include <cmath>

namespace lindir
{

// Magnitude of the coefficients designBand() actually emits, evaluated on the
// unit circle. The same g, k, and mix weights feed the audio SVF, so the curve
// matches a settled filter instead of a second, independent formula.

inline double svfMagnitude(const SvfCoeff& coeff, double frequency, double sampleRate) noexcept
{
    const double nyquist = sampleRate * 0.49;
    const double hz = std::max(1.0, std::min(nyquist, frequency));
    const double omega = 6.28318530717958647692 * hz / sampleRate;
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
    const std::complex<double> y = static_cast<double>(coeff.m0) + static_cast<double>(coeff.m1) * v1
                                 + static_cast<double>(coeff.m2) * v2;
    return std::abs(y);
}

inline double poleMagnitude(const PoleCoeff& coeff, double frequency, double sampleRate) noexcept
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

    std::complex<double> y = lowpass;

    switch (coeff.kind)
    {
        case PoleKind::lowpass:
            y = lowpass;
            break;
        case PoleKind::highpass:
            y = 1.0 - lowpass;
            break;
        case PoleKind::lowShelf:
            y = 1.0 + (shelf - 1.0) * lowpass;
            break;
        case PoleKind::highShelf:
            y = 1.0 + (shelf - 1.0) * (1.0 - lowpass);
            break;
    }

    return std::abs(y);
}

inline float designedMagnitudeDb(const DesignedBand& designed, double frequency, double sampleRate) noexcept
{
    if (designed.svfCount <= 0 && designed.poleCount <= 0)
        return 0.0f;

    double magnitude = 1.0;

    for (int index = 0; index < designed.svfCount; ++index)
        magnitude *= svfMagnitude(designed.svf[index], frequency, sampleRate);

    for (int index = 0; index < designed.poleCount; ++index)
        magnitude *= poleMagnitude(designed.pole[index], frequency, sampleRate);

    magnitude *= static_cast<double>(designed.makeup);

    if (magnitude < 1.0e-12)
        return -240.0f;

    return static_cast<float>(20.0 * std::log10(magnitude));
}

inline float bandMagnitudeDb(const BandTarget& band, double frequency, double sampleRate, float gainScale = 1.0f) noexcept
{
    if (! band.enabled || sampleRate < 1000.0)
        return 0.0f;

    const DesignedBand designed = designBand(band.type,
                                             band.frequencyHz,
                                             scaledGainDb(band.gainDb, gainScale),
                                             band.q,
                                             band.slopeIndex,
                                             sampleRate);
    return designedMagnitudeDb(designed, frequency, sampleRate);
}

inline int firstSoloBand(const BandTarget* bands, int count) noexcept
{
    if (bands == nullptr)
        return -1;

    for (int index = 0; index < count; ++index)
        if (bands[index].solo)
            return index;

    return -1;
}

inline float soloMagnitudeDb(const BandTarget& band, double frequency, double sampleRate) noexcept
{
    const DesignedBand designed = designBand(EqType::bandPass,
                                             band.frequencyHz,
                                             0.0f,
                                             auditionQ(band.q),
                                             1,
                                             sampleRate);
    return designedMagnitudeDb(designed, frequency, sampleRate);
}

// What the output does, in dB, relative to the input. Includes output trim.
// A solo replaces the bank with that band's audition filter, matching EqBank.
inline float compositeCurveDb(const BandTarget* bands, int count, float outputGainDb,
                              double frequency, double sampleRate, float gainScale = 1.0f) noexcept
{
    if (sampleRate < 1000.0)
        return outputGainDb;

    const int solo = firstSoloBand(bands, count);

    if (solo >= 0)
        return soloMagnitudeDb(bands[solo], frequency, sampleRate) + outputGainDb;

    float decibels = outputGainDb;

    for (int index = 0; index < count; ++index)
        decibels += bandMagnitudeDb(bands[index], frequency, sampleRate, gainScale);

    return decibels;
}

} // namespace lindir
