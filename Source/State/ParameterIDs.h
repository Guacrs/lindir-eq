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
// bNN.stereo is the placement. bNN.dynamics is the dynamic-gain enable.
// bNN.trigger chooses the detector source: internal band input, or the
// external sidechain. processingMode is the global phase mode. linearQuality
// is the Linear Phase FIR length. bNN.phase is still unused so a later
// per-band phase control can be added without renumbering.
namespace ParameterIDs
{
inline constexpr const char* outputGain = "outputGain";
inline constexpr const char* autoGain = "autoGain";
inline constexpr const char* bypass = "bypass";
inline constexpr const char* enabled = "enabled";
inline constexpr const char* type = "type";
inline constexpr const char* frequency = "freq";
inline constexpr const char* gain = "gain";
inline constexpr const char* q = "q";
inline constexpr const char* slope = "slope";
inline constexpr const char* solo = "solo";
inline constexpr const char* stereo = "stereo";
inline constexpr const char* dynamics = "dynamics";
inline constexpr const char* threshold = "threshold";
inline constexpr const char* range = "range";
inline constexpr const char* attack = "attack";
inline constexpr const char* release = "release";
inline constexpr const char* trigger = "trigger";
inline constexpr const char* spectral = "spectral";
inline constexpr const char* channels = "channels";
inline constexpr const char* analyzer = "analyzer";
inline constexpr const char* sidechainTrace = "sidechainTrace";
inline constexpr const char* phaseInvert = "phaseInvert";
inline constexpr const char* gainScale = "gainScale";
inline constexpr const char* displayRange = "displayRange";
inline constexpr const char* noteSnap = "noteSnap";
inline constexpr const char* uiScale = "uiScale";
inline constexpr const char* fullScreen = "fullScreen";
inline constexpr const char* processingMode = "processingMode";
inline constexpr const char* linearQuality = "linearQuality";
// Follow the band selected in the editor. A host controller mapped to one of
// these moves whichever band is selected.
inline constexpr const char* activeFrequency = "activeFreq";
inline constexpr const char* activeGain = "activeGain";
inline constexpr const char* activeQ = "activeQ";
// Clean, Gentle, or Warm after the EQ.
inline constexpr const char* character = "character";

inline juce::String bandId(int index, const char* field)
{
    return juce::String::formatted("b%02d.%s", index + 1, field);
}
} // namespace ParameterIDs

inline constexpr int stateSchemaVersion = 10;

inline constexpr const char* triggerNames[] = { "Internal", "External" };
inline constexpr int triggerChoiceCount = 2;

// Global phase mode. The integer values stay put so a saved session does not
// renumber when a later mode is added.
enum class ProcessingMode
{
    zeroLatency = 0,
    naturalPhase,
    linearPhase,
    count
};

inline constexpr int processingModeCount = static_cast<int>(ProcessingMode::count);
inline constexpr int selectableProcessingModeCount = 3;

inline constexpr const char* processingModeNames[] = {
    "Zero Latency",
    "Natural Phase",
    "Linear Phase"
};

// Linear Phase quality. A finer step uses a longer symmetric FIR, a tighter
// frequency grid, and a larger delay. The names are latency versus resolution,
// not a loudness or slope control.
enum class LinearQuality
{
    coarse = 0,
    even,
    fine,
    count
};

inline constexpr int linearQualityCount = static_cast<int>(LinearQuality::count);
inline constexpr LinearQuality linearQualityDefault = LinearQuality::even;

inline constexpr const char* linearQualityNames[] = {
    "Coarse",
    "Even",
    "Fine"
};

// FIR order at 48 kHz. Latency is half the length, which is where the
// symmetric impulse sits. 44.1 kHz keeps these orders. Each doubling of the
// rate adds one order so the delay in milliseconds, and the bin spacing in
// Hz, stay put.
// Coarse: 2048 taps, 1024 samples, 23.44 Hz at 48 kHz.
// Even:   8192 taps, 4096 samples, 5.86 Hz.
// Fine:   16384 taps, 8192 samples, 2.93 Hz.
inline int linearPhaseFftOrder(LinearQuality quality, double sampleRate) noexcept
{
    const int base[] = { 11, 13, 14 };
    const int index = std::max(0, std::min(linearQualityCount - 1, static_cast<int>(quality)));
    int shift = 0;
    double ratio = sampleRate > 1000.0 ? sampleRate / 48000.0 : 1.0;

    while (ratio >= 1.5 && shift < 4)
    {
        ratio *= 0.5;
        ++shift;
    }

    return std::max(8, std::min(16, base[index] + shift));
}

inline int linearPhaseFirLength(LinearQuality quality, double sampleRate) noexcept
{
    return 1 << linearPhaseFftOrder(quality, sampleRate);
}

inline int linearPhaseLatencySamples(LinearQuality quality, double sampleRate) noexcept
{
    return linearPhaseFirLength(quality, sampleRate) / 2;
}

inline int linearQualityIndex(const juce::String& name)
{
    const auto trimmed = name.trim();

    if (trimmed.isEmpty())
        return static_cast<int>(linearQualityDefault);

    for (int index = 0; index < linearQualityCount; ++index)
        if (trimmed.equalsIgnoreCase(linearQualityNames[index]))
            return index;

    return -1;
}

inline int processingModeIndex(const juce::String& name)
{
    const auto trimmed = name.trim();

    if (trimmed.isEmpty())
        return static_cast<int>(ProcessingMode::zeroLatency);

    for (int index = 0; index < selectableProcessingModeCount; ++index)
        if (trimmed.equalsIgnoreCase(processingModeNames[index]))
            return index;

    if (trimmed.equalsIgnoreCase("zero") || trimmed.equalsIgnoreCase("zerolatency"))
        return static_cast<int>(ProcessingMode::zeroLatency);

    if (trimmed.equalsIgnoreCase("natural"))
        return static_cast<int>(ProcessingMode::naturalPhase);

    if (trimmed.equalsIgnoreCase("linear") || trimmed.equalsIgnoreCase("linearphase"))
        return static_cast<int>(ProcessingMode::linearPhase);

    return -1;
}

inline constexpr const char* stereoPlacementNames[] = { "Stereo", "Left", "Right", "Mid", "Side" };

inline juce::StringArray stereoPlacementNameList()
{
    juce::StringArray names;

    for (int index = 0; index < stereoPlacementCount; ++index)
        names.add(stereoPlacementNames[index]);

    return names;
}

inline int stereoPlacementIndex(const juce::String& name)
{
    const auto trimmed = name.trim().toLowerCase();

    for (int index = 0; index < stereoPlacementCount; ++index)
        if (trimmed == juce::String(stereoPlacementNames[index]).toLowerCase())
            return index;

    return 0;
}

inline constexpr float gainScaleMin = 0.0f;
inline constexpr float gainScaleMax = 200.0f;
inline constexpr float gainScaleDefault = 100.0f;

inline constexpr int displayRangeDb[] = { 3, 6, 12, 30 };
inline constexpr int displayRangeCount = 4;
inline constexpr int displayRangeDefaultIndex = 3;

inline constexpr int uiScalePercent[] = { 100, 125, 150, 200 };
inline constexpr int uiScaleCount = 4;

inline juce::StringArray displayRangeNames()
{
    juce::StringArray names;

    for (const int range : displayRangeDb)
        names.add(juce::String(juce::CharPointer_UTF8("\xc2\xb1")) + juce::String(range));

    return names;
}

inline juce::StringArray uiScaleNames()
{
    juce::StringArray names;

    for (const int percent : uiScalePercent)
        names.add(juce::String(percent));

    return names;
}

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
    "Band Pass",
    "Flat Tilt",
    "All Pass"
};

inline juce::StringArray eqTypeNameList()
{
    juce::StringArray names;

    for (const auto* name : eqTypeNames)
        names.add(name);

    return names;
}

inline juce::String slopeNameForIndex(int index)
{
    if (slopeDbForIndex(index) >= brickwallSlopeDb)
        return "Brickwall";

    return juce::String(slopeDbForIndex(index)) + " dB/oct";
}

inline juce::StringArray slopeNameList()
{
    juce::StringArray names;

    for (int index = 0; index < slopeChoiceCount; ++index)
        names.add(slopeNameForIndex(index));

    return names;
}

inline juce::NormalisableRange<float> logarithmicMsRange(float start, float end)
{
    return {
        start,
        end,
        [] (float rangeStart, float rangeEnd, float normalised)
        {
            return rangeStart * std::pow(rangeEnd / rangeStart, normalised);
        },
        [] (float rangeStart, float rangeEnd, float value)
        {
            return std::log(value / rangeStart) / std::log(rangeEnd / rangeStart);
        },
        [] (float rangeStart, float rangeEnd, float value)
        {
            return juce::jlimit(rangeStart, rangeEnd, value);
        }
    };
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
    if (trimmed.equalsIgnoreCase("flattilt"))
        return static_cast<int>(EqType::flatTilt);
    if (trimmed.equalsIgnoreCase("allpass"))
        return static_cast<int>(EqType::allPass);

    return 0;
}

} // namespace lindir
