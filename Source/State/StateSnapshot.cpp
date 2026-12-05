// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#include "StateSnapshot.h"

#include "ParameterHistory.h"

#include <cmath>

namespace lindir::StateSnapshot
{

namespace
{
constexpr float sameValue = 1.0e-6f;

template <typename Callback>
void forEachCovered(juce::AudioProcessorValueTreeState& state, Callback&& callback)
{
    for (auto* base : state.processor.getParameters())
        if (auto* parameter = dynamic_cast<juce::RangedAudioParameter*>(base))
            if (covers(parameter->getParameterID()))
                callback(*parameter);
}

float targetFor(const juce::RangedAudioParameter& parameter, const juce::ValueTree& snapshot)
{
    const auto child = snapshot.getChildWithProperty(idProperty, parameter.getParameterID());

    if (! child.isValid() || ! child.hasProperty(valueProperty))
        return parameter.getDefaultValue();

    const float plain = static_cast<float>(child.getProperty(valueProperty));

    if (! std::isfinite(plain))
        return parameter.getDefaultValue();

    return parameter.convertTo0to1(parameter.getNormalisableRange().snapToLegalValue(plain));
}
} // namespace

bool covers(const juce::String& parameterID)
{
    return ParameterHistory::isUndoable(parameterID);
}

juce::ValueTree capture(juce::AudioProcessorValueTreeState& state)
{
    juce::ValueTree snapshot(type);

    forEachCovered(state, [&snapshot] (juce::RangedAudioParameter& parameter) {
        juce::ValueTree child(valueType);
        child.setProperty(idProperty, parameter.getParameterID(), nullptr);
        child.setProperty(valueProperty, parameter.convertFrom0to1(parameter.getValue()), nullptr);
        snapshot.appendChild(child, nullptr);
    });

    return snapshot;
}

bool apply(juce::AudioProcessorValueTreeState& state, const juce::ValueTree& snapshot)
{
    if (! snapshot.hasType(type))
        return false;

    forEachCovered(state, [&snapshot] (juce::RangedAudioParameter& parameter) {
        const float target = targetFor(parameter, snapshot);

        if (std::abs(parameter.getValue() - target) <= sameValue)
            return;

        parameter.beginChangeGesture();
        parameter.setValueNotifyingHost(target);
        parameter.endChangeGesture();
    });

    return true;
}

bool matches(juce::AudioProcessorValueTreeState& state, const juce::ValueTree& snapshot)
{
    if (! snapshot.hasType(type))
        return false;

    bool same = true;

    forEachCovered(state, [&] (juce::RangedAudioParameter& parameter) {
        if (std::abs(parameter.getValue() - targetFor(parameter, snapshot)) > 1.0e-4f)
            same = false;
    });

    return same;
}

} // namespace lindir::StateSnapshot
