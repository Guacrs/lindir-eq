// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <algorithm>

namespace lindir::collision
{
// A bin collides when both signals are loud there at once. "Loud" is
// relative to each signal's own loudest bin, so a quiet sidechain still
// shows where it competes with this track.
inline constexpr float rangeBelowPeakDb = 36.0f; // below this under the peak: no claim
inline constexpr float absoluteFloorDb = -72.0f; // and never below this
inline constexpr float fullScaleDb = 18.0f;      // this far above the floor: full claim

inline float loudness(float db, float floorDb) noexcept
{
    return std::max(0.0f, std::min(1.0f, (db - floorDb) / fullScaleDb));
}

// Writes 0..1 per bin: the smaller of the two loudnesses.
inline void strength(const float* mine, const float* other, int count, float* out) noexcept
{
    if (mine == nullptr || other == nullptr || out == nullptr || count <= 0)
        return;

    float peakMine = -1000.0f;
    float peakOther = -1000.0f;

    for (int i = 0; i < count; ++i)
    {
        peakMine = std::max(peakMine, mine[i]);
        peakOther = std::max(peakOther, other[i]);
    }

    const float floorMine = std::max(absoluteFloorDb, peakMine - rangeBelowPeakDb);
    const float floorOther = std::max(absoluteFloorDb, peakOther - rangeBelowPeakDb);

    for (int i = 0; i < count; ++i)
        out[i] = std::min(loudness(mine[i], floorMine), loudness(other[i], floorOther));
}
} // namespace lindir::collision
