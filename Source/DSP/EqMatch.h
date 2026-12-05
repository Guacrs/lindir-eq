// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "EqDesign.h"

#include <vector>

namespace lindir
{

// EQ match: average two spectra, take their difference, and fit that
// difference with ordinary bands that stay editable afterwards.
namespace eqmatch
{
// The fit works between these frequencies. Outside them a spectrum says
// more about the source's rumble or hiss than about its tone.
inline constexpr float lowestHz = 25.0f;
inline constexpr float highestHz = 18000.0f;
inline constexpr int defaultBandCount = 8;
inline constexpr int maximumBandCount = 16;
// Below this a residual is left alone.
inline constexpr float stopDb = 0.4f;
// The largest boost or cut one fitted band may ask for.
inline constexpr float limitDb = 12.0f;

// Long-term average of a spectrum in dB, on a fixed frequency grid. Frames
// are averaged as power. Frames that are almost silent are skipped so pauses
// do not drag the average down.
class Average
{
public:
    explicit Average(int binCount = 0) { resize(binCount); }

    void resize(int binCount);
    void clear();

    // frameDb holds binCount values in dB.
    void add(const float* frameDb, float gateDb = -80.0f);

    int frames() const noexcept { return count; }
    int size() const noexcept { return static_cast<int>(power.size()); }

    // Average in dB, binCount values. Empty bins read -120 dB.
    std::vector<float> decibels() const;

private:
    std::vector<double> power;
    int count = 0;
};

// Smooths a dB curve on a log-spaced grid over a span in octaves.
std::vector<float> smoothOctaves(const std::vector<float>& hz, const std::vector<float>& db, float octaves);

// The curve that turns `current` into `reference`: their difference,
// smoothed over a third of an octave, with its mean level over the fit range
// removed (loudness is the output knob's job), and scaled by amount (0..1).
std::vector<float> targetCurve(const std::vector<float>& hz,
                               const std::vector<float>& reference,
                               const std::vector<float>& current,
                               float amount);

// Fits a target curve (dB on the grid `hz`) with at most maxBands bands.
// Each pass places a bell at the largest remaining error, or a shelf when
// that error sits at either end of the range, sizes its Q from the error's
// width, and subtracts what that band draws. A final pass refines the gains
// together. Bands come back enabled, in stereo, with dynamics off.
std::vector<BandTarget> fit(const std::vector<float>& hz,
                            const std::vector<float>& targetDb,
                            int maxBands,
                            double sampleRate);

// What a set of bands draws on the grid, in dB.
std::vector<float> render(const std::vector<float>& hz, const std::vector<BandTarget>& bands, double sampleRate);

// Root-mean-square difference over the fit range, in dB.
float residualRms(const std::vector<float>& hz, const std::vector<float>& a, const std::vector<float>& b);
} // namespace eqmatch

} // namespace lindir
