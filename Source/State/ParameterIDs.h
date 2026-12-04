// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "DSP/EqDesign.h"

#include <juce_core/juce_core.h>

#include <cmath>

namespace lindir
{

// Stable APVTS ids. Bump the ParameterID version hint when a parameter's
// meaning changes. Per-band ids are bNN.<field> with NN in 01..24.
// Later stages can add bNN.stereo, bNN.dynamics, and bNN.phase without
// renumbering the fields that already exist.
namespace ParameterIDs
{
inline constexpr const char* outputGain = "outputGain";
inline constexpr const char* bypass = "bypass";
inline constexpr const char* enabled = "enabled";
inline constexpr const char* type = "type";
inline constexpr const char* frequency = "freq";
inline constexpr const char* gain = "gain";
inline constexpr const char* q = "q";
inline constexpr const char* slope = "slope";
inline constexpr const char* solo = "solo";
inline constexpr const char* analyzer = "analyzer";

inline juce::String bandId(int index, const char* field)
{
    return juce::String::formatted("b%02d.%s", index + 1, field);
}
} // namespace ParameterIDs

inline constexpr int stateSchemaVersion = 3;

inline constexpr const char* analyzerModeNames[] = { "Off", "Pre", "Post", "Pre + Post" };
inline constexpr int analyzerModeCount = 4;

enum class AnalyzerMode
{
    off = 0,
    pre,
    post,
    both
};

inline constexpr const char* eqTypeNames[] = {
    "Bell",
    "Low Shelf",
    "High Shelf",
    "Low Cut",
    "High Cut",
    "Notch",
    "Tilt",
    "Band Pass"
};

inline juce::StringArray eqTypeNameList()
{
    juce::StringArray names;

    for (const auto* name : eqTypeNames)
        names.add(name);

    return names;
}

inline juce::StringArray slopeNameList()
{
    juce::StringArray names;

    for (const int slope : slopeDbPerOctave)
        names.add(juce::String(slope) + " dB/oct");

    return names;
}

inline float normalisedLinear(float value, float minimum, float maximum)
{
    const float clamped = std::max(minimum, std::min(maximum, value));
    return (clamped - minimum) / (maximum - minimum);
}

inline float normalisedLog(float value, float minimum, float maximum)
{
    const float clamped = std::max(minimum, std::min(maximum, value));
    return static_cast<float>(std::log(static_cast<double>(clamped) / static_cast<double>(minimum))
                              / std::log(static_cast<double>(maximum) / static_cast<double>(minimum)));
}

inline float normalisedIndex(int index, int count)
{
    if (count <= 1)
        return 0.0f;

    const int clamped = std::max(0, std::min(count - 1, index));
    return static_cast<float>(clamped) / static_cast<float>(count - 1);
}

inline int eqTypeIndex(const juce::String& name)
{
    const juce::String trimmed = name.trim();

    for (int index = 0; index < static_cast<int>(EqType::count); ++index)
    {
        if (trimmed.equalsIgnoreCase(eqTypeNames[index])
            || trimmed.equalsIgnoreCase(juce::String(eqTypeNames[index]).removeCharacters(" ")))
            return index;
    }

    if (trimmed.equalsIgnoreCase("lowcut"))
        return static_cast<int>(EqType::lowCut);
    if (trimmed.equalsIgnoreCase("highcut"))
        return static_cast<int>(EqType::highCut);
    if (trimmed.equalsIgnoreCase("lowshelf"))
        return static_cast<int>(EqType::lowShelf);
    if (trimmed.equalsIgnoreCase("highshelf"))
        return static_cast<int>(EqType::highShelf);
    if (trimmed.equalsIgnoreCase("bandpass"))
        return static_cast<int>(EqType::bandPass);

    return 0;
}

} // namespace lindir
