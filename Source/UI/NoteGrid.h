// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <algorithm>
#include <cmath>

#include <juce_core/juce_core.h>

namespace lindir
{

// A4 is MIDI note 69 at 440 Hz. Snapping rounds to the nearest equal-tempered note.
inline float midiToHz(int midi) noexcept
{
    return static_cast<float>(440.0 * std::pow(2.0, (static_cast<double>(midi) - 69.0) / 12.0));
}

inline float snapFrequencyToNote(float hz) noexcept
{
    const double clamped = std::max(10.0, std::min(30000.0, static_cast<double>(hz)));
    const double midi = 69.0 + 12.0 * std::log2(clamped / 440.0);
    const int note = static_cast<int>(std::lround(midi));
    const float snapped = static_cast<float>(440.0 * std::pow(2.0, (static_cast<double>(note) - 69.0) / 12.0));
    return std::max(10.0f, std::min(30000.0f, snapped));
}

inline juce::String noteNameForFrequency(float hz)
{
    static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    const double midi = 69.0 + 12.0 * std::log2(std::max(static_cast<double>(hz), 1.0) / 440.0);
    const int note = std::max(0, std::min(127, static_cast<int>(std::lround(midi))));
    const int octave = note / 12 - 1;
    return juce::String(names[note % 12]) + juce::String(octave);
}

inline bool noteIsBlack(int midi) noexcept
{
    switch (midi % 12)
    {
        case 1:
        case 3:
        case 6:
        case 8:
        case 10:
            return true;
        default:
            return false;
    }
}

} // namespace lindir
