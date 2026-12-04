// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <algorithm>
#include <cmath>

namespace lindir
{

// Display bins are spaced the same way as the analyzer, from 10 Hz to 30 kHz.
inline float spectrumBinHz(int index, int bins) noexcept
{
    if (bins < 2)
        return 1000.0f;

    const float norm = static_cast<float>(std::max(0, index)) / static_cast<float>(bins - 1);
    return static_cast<float>(10.0 * std::pow(3000.0, static_cast<double>(norm)));
}

// The nearest local peak within an octave of the click. No peak leaves the click frequency.
inline float nearestSpectrumPeakHz(const float* decibels, int bins, float clickHz) noexcept
{
    if (decibels == nullptr || bins < 5)
        return clickHz;

    const float low = std::max(10.0f, clickHz * 0.5f);
    const float high = std::min(30000.0f, clickHz * 2.0f);
    int best = -1;
    float bestDb = -1000.0f;

    for (int index = 1; index < bins - 1; ++index)
    {
        const float hz = spectrumBinHz(index, bins);

        if (hz < low || hz > high)
            continue;

        const float level = decibels[index];

        if (level + 0.4f < decibels[index - 1] || level + 0.4f < decibels[index + 1])
            continue;

        if (level > bestDb)
        {
            bestDb = level;
            best = index;
        }
    }

    return best >= 0 ? spectrumBinHz(best, bins) : clickHz;
}

} // namespace lindir
