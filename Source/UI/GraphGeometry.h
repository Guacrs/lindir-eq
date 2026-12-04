// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "DSP/EqDesign.h"

#include <algorithm>
#include <cmath>

namespace lindir
{

// Log frequency, linear decibels. The plot spans the parameter ranges so a
// node can sit on any legal frequency and gain.
struct GraphMap
{
    float left = 0.0f;
    float top = 0.0f;
    float right = 1.0f;
    float bottom = 1.0f;

    static constexpr float minimumHz = 10.0f;
    static constexpr float maximumHz = 30000.0f;
    static constexpr float minimumDb = -30.0f;
    static constexpr float maximumDb = 30.0f;

    // How many decibels the plot shows above and below the zero line.
    float visibleRangeDb = 30.0f;

    float width() const noexcept { return std::max(1.0f, right - left); }
    float height() const noexcept { return std::max(1.0f, bottom - top); }

    float xForHz(float hz) const noexcept
    {
        const float clamped = std::max(minimumHz, std::min(maximumHz, hz));
        const float norm = static_cast<float>(std::log(static_cast<double>(clamped) / minimumHz)
                                             / std::log(static_cast<double>(maximumHz) / minimumHz));
        return left + norm * width();
    }

    float hzForX(float x) const noexcept
    {
        const float norm = std::max(0.0f, std::min(1.0f, (x - left) / width()));
        return static_cast<float>(minimumHz * std::pow(static_cast<double>(maximumHz) / minimumHz, static_cast<double>(norm)));
    }

    float yForDb(float db) const noexcept
    {
        const float range = std::max(0.5f, visibleRangeDb);
        const float clamped = std::max(-range, std::min(range, db));
        return top + (range - clamped) / (2.0f * range) * height();
    }

    float dbForY(float y) const noexcept
    {
        const float range = std::max(0.5f, visibleRangeDb);
        const float norm = std::max(0.0f, std::min(1.0f, (y - top) / height()));
        return range - norm * (2.0f * range);
    }
};

struct NodeMarker
{
    int index = -1;
    float x = 0.0f;
    float y = 0.0f;
    bool present = false;
};

// Nearest node whose centre is inside the radius. Empty space returns -1.
inline int hitTestNode(const NodeMarker* nodes, int count, float x, float y, float radius) noexcept
{
    if (nodes == nullptr || radius <= 0.0f)
        return -1;

    const float limit = radius * radius;
    int best = -1;
    float bestDistance = limit;

    for (int index = 0; index < count; ++index)
    {
        if (! nodes[index].present)
            continue;

        const float dx = x - nodes[index].x;
        const float dy = y - nodes[index].y;
        const float distance = dx * dx + dy * dy;

        if (distance <= bestDistance)
        {
            bestDistance = distance;
            best = nodes[index].index;
        }
    }

    return best;
}

// Shift-drag moves a fraction of the way toward the pointer so the band can
// be placed finely. Frequency and Q blend in log space.
inline float fineBlend(float start, float target, bool fine, bool logarithmic) noexcept
{
    if (! fine)
        return target;

    constexpr float amount = 0.18f;

    if (! logarithmic)
        return start + amount * (target - start);

    const double safeStart = std::max(static_cast<double>(start), 1.0e-6);
    const double safeTarget = std::max(static_cast<double>(target), 1.0e-6);
    const double blended = std::log(safeStart) + static_cast<double>(amount) * (std::log(safeTarget) - std::log(safeStart));
    return static_cast<float>(std::exp(blended));
}

// Where a new node lands decides the filter shape: deep cuts at the edges,
// shelves just inside them, bells everywhere else.
inline EqType suggestedType(float hz, float db) noexcept
{
    if (hz < 140.0f && db < -9.0f)
        return EqType::lowCut;

    if (hz > 10000.0f && db < -9.0f)
        return EqType::highCut;

    if (hz < 280.0f)
        return EqType::lowShelf;

    if (hz > 7000.0f)
        return EqType::highShelf;

    return EqType::bell;
}

inline int suggestedSlopeDb(EqType type) noexcept
{
    if (type == EqType::lowCut || type == EqType::highCut)
        return 24;

    return 12;
}

inline float suggestedQ(EqType type) noexcept
{
    if (type == EqType::lowCut || type == EqType::highCut || type == EqType::lowShelf
        || type == EqType::highShelf || type == EqType::tilt || type == EqType::flatTilt
        || type == EqType::allPass)
        return butterworthQ;

    if (type == EqType::notch)
        return 4.0f;

    return 1.0f;
}

inline bool bandIsPlaced(const BandTarget& band) noexcept
{
    if (band.enabled || band.solo)
        return true;

    if (band.type != EqType::bell)
        return true;

    if (std::abs(band.gainDb) > 0.05f)
        return true;

    if (std::abs(band.frequencyHz - 1000.0f) > 1.0f)
        return true;

    if (std::abs(band.q - 1.0f) > 0.02f)
        return true;

    if (band.slopeIndex != slopeIndexForDb(12))
        return true;

    if (band.placement != StereoPlacement::stereo)
        return true;

    if (band.dynamic.enabled)
        return true;

    return false;
}

} // namespace lindir
