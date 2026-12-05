// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#include "EqMatch.h"

#include "ResponseCurve.h"

#include <algorithm>
#include <cmath>

namespace lindir::eqmatch
{

namespace
{
constexpr float emptyDb = -120.0f;

bool inRange(float hz) noexcept
{
    return hz >= lowestHz && hz <= highestHz;
}

float qForOctaves(float octaves) noexcept
{
    const double span = std::pow(2.0, static_cast<double>(std::max(0.1f, std::min(6.0f, octaves))));
    return static_cast<float>(std::sqrt(span) / (span - 1.0));
}

BandTarget makeBand(EqType type, float hz, float gainDb, float q)
{
    BandTarget band;
    band.enabled = true;
    band.type = type;
    band.frequencyHz = std::max(minimumFrequencyHz, std::min(maximumFrequencyHz, hz));
    band.gainDb = std::max(-limitDb, std::min(limitDb, gainDb));
    band.q = std::max(0.3f, std::min(8.0f, q));
    band.slopeIndex = slopeIndexForDb(12);
    band.placement = StereoPlacement::stereo;
    return band;
}

void addResponse(std::vector<float>& total, const std::vector<float>& hz, const BandTarget& band, double sampleRate, float sign)
{
    for (size_t i = 0; i < hz.size(); ++i)
        total[i] += sign * bandMagnitudeDb(band, hz[i], sampleRate);
}
} // namespace

void Average::resize(int binCount)
{
    power.assign(static_cast<size_t>(std::max(0, binCount)), 0.0);
    count = 0;
}

void Average::clear()
{
    std::fill(power.begin(), power.end(), 0.0);
    count = 0;
}

void Average::add(const float* frameDb, float gateDb)
{
    if (frameDb == nullptr || power.empty())
        return;

    double loudest = -1.0e9;

    for (size_t i = 0; i < power.size(); ++i)
        loudest = std::max(loudest, static_cast<double>(frameDb[i]));

    if (loudest < static_cast<double>(gateDb))
        return;

    for (size_t i = 0; i < power.size(); ++i)
        power[i] += std::pow(10.0, static_cast<double>(frameDb[i]) / 10.0);

    ++count;
}

std::vector<float> Average::decibels() const
{
    std::vector<float> result(power.size(), emptyDb);

    if (count <= 0)
        return result;

    for (size_t i = 0; i < power.size(); ++i)
    {
        const double mean = power[i] / static_cast<double>(count);
        result[i] = mean > 1.0e-12 ? static_cast<float>(10.0 * std::log10(mean)) : emptyDb;
    }

    return result;
}

std::vector<float> smoothOctaves(const std::vector<float>& hz, const std::vector<float>& db, float octaves)
{
    std::vector<float> result(db.size(), 0.0f);
    const double half = 0.5 * static_cast<double>(octaves);

    for (size_t i = 0; i < db.size(); ++i)
    {
        double sum = 0.0;
        int used = 0;

        for (size_t j = 0; j < db.size(); ++j)
        {
            if (std::abs(std::log2(static_cast<double>(hz[j]) / static_cast<double>(hz[i]))) > half)
                continue;

            sum += db[j];
            ++used;
        }

        result[i] = used > 0 ? static_cast<float>(sum / used) : db[i];
    }

    return result;
}

std::vector<float> targetCurve(const std::vector<float>& hz,
                               const std::vector<float>& reference,
                               const std::vector<float>& current,
                               float amount)
{
    const size_t n = std::min({ hz.size(), reference.size(), current.size() });
    std::vector<float> difference(n, 0.0f);
    std::vector<float> grid(hz.begin(), hz.begin() + static_cast<std::ptrdiff_t>(n));

    for (size_t i = 0; i < n; ++i)
        difference[i] = reference[i] - current[i];

    auto smoothed = smoothOctaves(grid, difference, 1.0f / 3.0f);
    double mean = 0.0;
    int used = 0;

    for (size_t i = 0; i < n; ++i)
    {
        if (! inRange(grid[i]))
            continue;

        mean += smoothed[i];
        ++used;
    }

    mean = used > 0 ? mean / used : 0.0;
    const float scale = std::max(0.0f, std::min(1.0f, amount));

    for (size_t i = 0; i < n; ++i)
        smoothed[i] = inRange(grid[i]) ? static_cast<float>((smoothed[i] - mean) * scale) : 0.0f;

    return smoothed;
}

std::vector<float> render(const std::vector<float>& hz, const std::vector<BandTarget>& bands, double sampleRate)
{
    std::vector<float> total(hz.size(), 0.0f);

    for (const auto& band : bands)
        addResponse(total, hz, band, sampleRate, 1.0f);

    return total;
}

float residualRms(const std::vector<float>& hz, const std::vector<float>& a, const std::vector<float>& b)
{
    double sum = 0.0;
    int used = 0;

    for (size_t i = 0; i < std::min({ hz.size(), a.size(), b.size() }); ++i)
    {
        if (! inRange(hz[i]))
            continue;

        const double d = static_cast<double>(a[i]) - static_cast<double>(b[i]);
        sum += d * d;
        ++used;
    }

    return used > 0 ? static_cast<float>(std::sqrt(sum / used)) : 0.0f;
}

std::vector<BandTarget> fit(const std::vector<float>& hz,
                            const std::vector<float>& targetDb,
                            int maxBands,
                            double sampleRate)
{
    std::vector<BandTarget> bands;
    const size_t n = std::min(hz.size(), targetDb.size());
    maxBands = std::max(0, std::min(maximumBandCount, maxBands));

    if (n < 3 || maxBands == 0 || sampleRate < 1000.0)
        return bands;

    std::vector<float> residual(targetDb.begin(), targetDb.begin() + static_cast<std::ptrdiff_t>(n));
    size_t first = n;
    size_t last = 0;

    for (size_t i = 0; i < n; ++i)
    {
        if (! inRange(hz[i]))
        {
            residual[i] = 0.0f;
            continue;
        }

        first = std::min(first, i);
        last = std::max(last, i);
    }

    if (first >= last)
        return bands;

    for (int pass = 0; pass < maxBands; ++pass)
    {
        size_t peak = first;

        for (size_t i = first; i <= last; ++i)
            if (std::abs(residual[i]) > std::abs(residual[peak]))
                peak = i;

        const float peakDb = residual[peak];

        if (std::abs(peakDb) < stopDb)
            break;

        // The span around the peak where the error keeps its sign and at
        // least half its size.
        size_t left = peak;
        size_t right = peak;

        while (left > first && residual[left - 1] * peakDb > 0.0f && std::abs(residual[left - 1]) >= 0.5f * std::abs(peakDb))
            --left;

        while (right < last && residual[right + 1] * peakDb > 0.0f && std::abs(residual[right + 1]) >= 0.5f * std::abs(peakDb))
            ++right;

        BandTarget band;

        if (left == first && hz[right] < 400.0f)
            band = makeBand(EqType::lowShelf, hz[right], peakDb, butterworthQ);
        else if (right == last && hz[left] > 3000.0f)
            band = makeBand(EqType::highShelf, hz[left], peakDb, butterworthQ);
        else
        {
            const float octaves = static_cast<float>(std::log2(static_cast<double>(hz[right]) / static_cast<double>(hz[left])));
            band = makeBand(EqType::bell, hz[peak], peakDb, qForOctaves(octaves));
        }

        addResponse(residual, hz, band, sampleRate, -1.0f);
        bands.push_back(band);
    }

    // Refine all gains together: each band in turn takes the least-squares
    // step along its own shape against what is left.
    for (int sweep = 0; sweep < 6; ++sweep)
    {
        for (auto& band : bands)
        {
            if (std::abs(band.gainDb) < 1.0e-3f)
                continue;

            double num = 0.0;
            double den = 0.0;

            for (size_t i = first; i <= last; ++i)
            {
                const double shape = bandMagnitudeDb(band, hz[i], sampleRate) / band.gainDb;
                num += shape * residual[i];
                den += shape * shape;
            }

            if (den < 1.0e-9)
                continue;

            addResponse(residual, hz, band, sampleRate, 1.0f);
            band.gainDb = std::max(-limitDb, std::min(limitDb, band.gainDb + static_cast<float>(num / den)));
            addResponse(residual, hz, band, sampleRate, -1.0f);
        }
    }

    return bands;
}

} // namespace lindir::eqmatch
