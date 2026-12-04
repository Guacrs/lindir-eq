// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "GraphGeometry.h"
#include "State/PluginState.h"

namespace lindir
{

struct BandDraft
{
    EqType type = EqType::bell;
    float frequencyHz = 1000.0f;
    float gainDb = 0.0f;
    float q = 1.0f;
    int slopeDb = 12;
    bool enabled = true;
    StereoPlacement placement = StereoPlacement::stereo;
};

inline BandDraft draftAt(float hz, float db) noexcept
{
    BandDraft draft;
    draft.type = suggestedType(hz, db);
    draft.frequencyHz = std::max(minimumFrequencyHz, std::min(maximumFrequencyHz, hz));
    draft.gainDb = std::max(minimumGainDb, std::min(maximumGainDb, db));
    draft.q = suggestedQ(draft.type);
    draft.slopeDb = suggestedSlopeDb(draft.type);
    draft.enabled = true;
    return draft;
}

inline int firstEmptyBand(const PluginState& state) noexcept
{
    for (int index = 0; index < maxBands; ++index)
        if (! bandIsPlaced(state.bandTarget(index)))
            return index;

    return -1;
}

namespace detail
{
inline juce::AudioParameterFloat* floatParameter(PluginState& state, const juce::String& id)
{
    return dynamic_cast<juce::AudioParameterFloat*>(state.apvts.getParameter(id));
}

inline juce::AudioParameterChoice* choiceParameter(PluginState& state, const juce::String& id)
{
    return dynamic_cast<juce::AudioParameterChoice*>(state.apvts.getParameter(id));
}

inline juce::AudioParameterBool* boolParameter(PluginState& state, const juce::String& id)
{
    return dynamic_cast<juce::AudioParameterBool*>(state.apvts.getParameter(id));
}
} // namespace detail

inline void setBandDynamics(PluginState& state, int index, bool enabled, float thresholdDb,
                            float rangeDb, float attackMs, float releaseMs)
{
    if (index < 0 || index >= maxBands)
        return;

    if (auto* parameter = detail::boolParameter(state, ParameterIDs::bandId(index, ParameterIDs::dynamics)))
        *parameter = enabled;

    if (auto* parameter = detail::floatParameter(state, ParameterIDs::bandId(index, ParameterIDs::threshold)))
        *parameter = thresholdDb;

    if (auto* parameter = detail::floatParameter(state, ParameterIDs::bandId(index, ParameterIDs::range)))
        *parameter = rangeDb;

    if (auto* parameter = detail::floatParameter(state, ParameterIDs::bandId(index, ParameterIDs::attack)))
        *parameter = attackMs;

    if (auto* parameter = detail::floatParameter(state, ParameterIDs::bandId(index, ParameterIDs::release)))
        *parameter = releaseMs;
}

inline void setBandTrigger(PluginState& state, int index, bool external)
{
    if (index < 0 || index >= maxBands)
        return;

    if (auto* parameter = detail::choiceParameter(state, ParameterIDs::bandId(index, ParameterIDs::trigger)))
        *parameter = external ? 1 : 0;
}

inline void applyDraft(PluginState& state, int index, const BandDraft& draft)
{
    if (index < 0 || index >= maxBands)
        return;

    if (auto* type = detail::choiceParameter(state, ParameterIDs::bandId(index, ParameterIDs::type)))
        *type = static_cast<int>(draft.type);

    if (auto* frequency = detail::floatParameter(state, ParameterIDs::bandId(index, ParameterIDs::frequency)))
        *frequency = draft.frequencyHz;

    if (auto* gain = detail::floatParameter(state, ParameterIDs::bandId(index, ParameterIDs::gain)))
        *gain = draft.gainDb;

    if (auto* q = detail::floatParameter(state, ParameterIDs::bandId(index, ParameterIDs::q)))
        *q = draft.q;

    if (auto* slope = detail::choiceParameter(state, ParameterIDs::bandId(index, ParameterIDs::slope)))
        *slope = slopeIndexForDb(draft.slopeDb);

    if (auto* enabled = detail::boolParameter(state, ParameterIDs::bandId(index, ParameterIDs::enabled)))
        *enabled = draft.enabled;

    if (auto* placement = detail::choiceParameter(state, ParameterIDs::bandId(index, ParameterIDs::stereo)))
        *placement = static_cast<int>(draft.placement);

    setBandDynamics(state,
                    index,
                    false,
                    dynamicThresholdDefaultDb,
                    dynamicRangeDefaultDb,
                    dynamicAttackDefaultMs,
                    dynamicReleaseDefaultMs);
    setBandTrigger(state, index, false);
}

inline void setBandPlacement(PluginState& state, int index, StereoPlacement placement)
{
    if (auto* parameter = detail::choiceParameter(state, ParameterIDs::bandId(index, ParameterIDs::stereo)))
        *parameter = static_cast<int>(placement);
}

inline void resetBandGainAndQ(PluginState& state, int index)
{
    const BandTarget current = state.bandTarget(index);

    if (auto* gain = detail::floatParameter(state, ParameterIDs::bandId(index, ParameterIDs::gain)))
        *gain = 0.0f;

    if (auto* q = detail::floatParameter(state, ParameterIDs::bandId(index, ParameterIDs::q)))
        *q = suggestedQ(current.type);
}

inline void deleteBand(PluginState& state, int index)
{
    BandDraft draft;
    draft.enabled = false;
    draft.type = EqType::bell;
    draft.frequencyHz = 1000.0f;
    draft.gainDb = 0.0f;
    draft.q = 1.0f;
    draft.slopeDb = 12;
    applyDraft(state, index, draft);

    if (auto* solo = detail::boolParameter(state, ParameterIDs::bandId(index, ParameterIDs::solo)))
        *solo = false;
}

inline void setBandEnabled(PluginState& state, int index, bool enabled)
{
    if (auto* parameter = detail::boolParameter(state, ParameterIDs::bandId(index, ParameterIDs::enabled)))
        *parameter = enabled;
}

inline void setBandSolo(PluginState& state, int index, bool solo)
{
    if (index < 0 || index >= maxBands)
        return;

    if (solo)
    {
        for (int other = 0; other < maxBands; ++other)
        {
            if (other == index)
                continue;

            if (auto* parameter = detail::boolParameter(state, ParameterIDs::bandId(other, ParameterIDs::solo)))
                *parameter = false;
        }
    }

    if (auto* parameter = detail::boolParameter(state, ParameterIDs::bandId(index, ParameterIDs::solo)))
        *parameter = solo;
}

} // namespace lindir
