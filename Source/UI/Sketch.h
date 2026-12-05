// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "DSP/EqMatch.h"
#include "DSP/ResponseCurve.h"

#include <cmath>
#include <vector>

namespace lindir
{

// A curve drawn with the mouse, kept on a log-frequency grid.
//
// Each new point fills the grid between itself and the previous point by
// straight-line interpolation, so a fast stroke leaves no gaps, and drawing
// back over a region replaces what was there. The fit only looks at the
// span that was drawn; outside it nothing changes.
class Sketch
{
public:
    explicit Sketch(std::vector<float> gridHz)
        : hz(std::move(gridHz)),
          values(hz.size(), 0.0f),
          drawn(hz.size(), false)
    {
    }

    void begin(float pointHz, float pointDb)
    {
        std::fill(values.begin(), values.end(), 0.0f);
        std::fill(drawn.begin(), drawn.end(), false);
        points.clear();
        active = true;
        lastHz = pointHz;
        lastDb = pointDb;
        mark(pointHz, pointDb, pointHz, pointDb);
        points.push_back({ pointHz, pointDb });
    }

    void add(float pointHz, float pointDb)
    {
        if (! active)
            return;

        mark(lastHz, lastDb, pointHz, pointDb);
        lastHz = pointHz;
        lastDb = pointDb;
        points.push_back({ pointHz, pointDb });
    }

    void end() noexcept { active = false; }
    void cancel() noexcept
    {
        active = false;
        points.clear();
        std::fill(drawn.begin(), drawn.end(), false);
    }

    bool isActive() const noexcept { return active; }
    bool isEmpty() const noexcept { return drawnCount() < 2; }
    int drawnCount() const noexcept
    {
        int count = 0;

        for (const bool bin : drawn)
            count += bin ? 1 : 0;

        return count;
    }

    // The stroke as drawn, for painting.
    const std::vector<juce::Point<float>>& stroke() const noexcept { return points; }

    // What the bands should add: the drawn curve minus what the EQ already
    // draws, inside the drawn span, and 0 outside it.
    std::vector<float> target(const BandTarget* bands, int count, double sampleRate, float gainScale) const
    {
        std::vector<float> wanted(hz.size(), 0.0f);
        int first = -1;
        int last = -1;

        for (int i = 0; i < static_cast<int>(hz.size()); ++i)
        {
            if (! drawn[static_cast<size_t>(i)])
                continue;

            if (first < 0)
                first = i;

            last = i;
        }

        if (first < 0 || last <= first)
            return wanted;

        for (int i = first; i <= last; ++i)
        {
            const size_t k = static_cast<size_t>(i);
            const float existing = compositeCurveDb(bands, count, 0.0f, hz[k], sampleRate, gainScale);
            wanted[k] = values[k] - existing;
        }

        return wanted;
    }

    // Bands that draw the sketch on top of the current EQ.
    std::vector<BandTarget> fit(const BandTarget* bands, int count, double sampleRate, float gainScale, int bandBudget) const
    {
        if (isEmpty())
            return {};

        return eqmatch::fit(hz, target(bands, count, sampleRate, gainScale), bandBudget, sampleRate);
    }

    const std::vector<float>& grid() const noexcept { return hz; }
    float valueAt(int bin) const noexcept { return values[static_cast<size_t>(bin)]; }
    bool isDrawn(int bin) const noexcept { return drawn[static_cast<size_t>(bin)]; }

private:
    void mark(float hzA, float dbA, float hzB, float dbB)
    {
        const double logA = std::log(std::max(1.0f, hzA));
        const double logB = std::log(std::max(1.0f, hzB));
        const double low = std::min(logA, logB);
        const double high = std::max(logA, logB);

        for (size_t k = 0; k < hz.size(); ++k)
        {
            const double logK = std::log(static_cast<double>(hz[k]));
            const bool inside = logK >= low && logK <= high;
            const bool nearest = std::abs(logK - logB) <= halfBin(k);

            if (! inside && ! nearest)
                continue;

            const double t = high > low ? (logK - logA) / (logB - logA) : 1.0;
            values[k] = static_cast<float>(static_cast<double>(dbA) + std::max(0.0, std::min(1.0, t)) * static_cast<double>(dbB - dbA));
            drawn[k] = true;
        }
    }

    double halfBin(size_t k) const noexcept
    {
        const size_t next = std::min(hz.size() - 1, k + 1);
        const size_t previous = k > 0 ? k - 1 : 0;
        return 0.25 * std::abs(std::log(static_cast<double>(hz[next]) / static_cast<double>(hz[previous])));
    }

    std::vector<float> hz;
    std::vector<float> values;
    std::vector<bool> drawn;
    std::vector<juce::Point<float>> points;
    bool active = false;
    float lastHz = 1000.0f;
    float lastDb = 0.0f;
};

} // namespace lindir
