// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "GraphGeometry.h"

namespace lindir
{

// The shaded range and its handle. EqBank adds the dynamic gain, in dB, on
// top of the already scaled static gain, and a full-open detector reaches
// range * gain scale. These helpers use that same sum so the drawing and the
// drag land on the parameter the audio thread reads.

inline bool dynamicDisplayActive(const BandTarget& band) noexcept
{
    return bandIsPlaced(band) && band.dynamic.enabled && dynamicShape(band.type);
}

inline float gainWithAddedDb(float gainDb, float addedDb, float gainScale) noexcept
{
    const float scaled = scaledGainDb(gainDb, gainScale);
    const float sum = scaled + addedDb;

    if (! std::isfinite(sum))
        return scaled;

    return std::max(-120.0f, std::min(120.0f, sum));
}

inline float dynamicLimitDb(float gainDb, float rangeDb, float gainScale) noexcept
{
    return gainWithAddedDb(gainDb, rangeDb * gainScale, gainScale);
}

// Pointer decibels back to a range parameter. A tiny gain scale does not move
// the curve, so the range is left alone rather than exploding.
inline float rangeDbFromDrag(float startRangeDb, float startPointerDb, float pointerDb, float gainScale) noexcept
{
    const float current = std::max(dynamicRangeMinDb, std::min(dynamicRangeMaxDb, startRangeDb));

    if (! (std::abs(gainScale) >= 0.05f) || ! std::isfinite(pointerDb) || ! std::isfinite(startPointerDb))
        return current;

    const float next = current + (pointerDb - startPointerDb) / gainScale;
    return std::max(dynamicRangeMinDb, std::min(dynamicRangeMaxDb, next));
}

// Inverse of dynamicLimitDb for a pointer that already sits on the limit.
inline float rangeDbFromPointer(float gainDb, float pointerDb, float gainScale) noexcept
{
    if (! (std::abs(gainScale) >= 0.05f) || ! std::isfinite(pointerDb))
        return 0.0f;

    const float scaled = scaledGainDb(gainDb, gainScale);
    const float range = (pointerDb - scaled) / gainScale;
    return std::max(dynamicRangeMinDb, std::min(dynamicRangeMaxDb, range));
}

struct RangeHandle
{
    float x = 0.0f;
    float y = 0.0f;
    bool present = false;
};

// Kept off the node when the limit would sit underneath it, so a range of
// zero can still be grabbed. The drag itself uses pointer deltas, not this
// offset, so the first pixel does not jump the parameter.
inline constexpr float rangeHandleClearance = 16.0f;

inline RangeHandle rangeHandleFor(const GraphMap& map, const BandTarget& band, float gainScale) noexcept
{
    RangeHandle handle;

    if (! dynamicDisplayActive(band))
        return handle;

    const float nodeY = map.yForDb(scaledGainDb(band.gainDb, gainScale));
    const float limitY = map.yForDb(dynamicLimitDb(band.gainDb, band.dynamic.rangeDb, gainScale));
    handle.present = true;
    handle.x = map.xForHz(band.frequencyHz);
    handle.y = std::abs(limitY - nodeY) < rangeHandleClearance
                 ? nodeY + (band.dynamic.rangeDb >= 0.0f ? -rangeHandleClearance : rangeHandleClearance)
                 : limitY;
    return handle;
}

} // namespace lindir
