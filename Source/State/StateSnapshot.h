// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

namespace lindir
{

// A copy of the sound-shaping parameters: everything that undo covers, so
// not bypass and not the view settings. A/B slots and presets are both made
// of these.
//
// The tree is <Snapshot> with one <V id="..." value="..."/> child per
// parameter. Values are plain (Hz, dB, choice index), not normalised, so a
// later range change does not move a stored band.
namespace StateSnapshot
{
inline const juce::Identifier type { "Snapshot" };
inline const juce::Identifier valueType { "V" };
inline const juce::Identifier idProperty { "id" };
inline const juce::Identifier valueProperty { "value" };

bool covers(const juce::String& parameterID);

juce::ValueTree capture(juce::AudioProcessorValueTreeState& state);

// Writes the snapshot into the parameters, with a change gesture around each
// one that moves. A parameter the snapshot does not name goes back to its
// default, so a snapshot from an older version opens with the newer features
// off. Returns false, changing nothing, when the tree is not a snapshot.
bool apply(juce::AudioProcessorValueTreeState& state, const juce::ValueTree& snapshot);

// True when the parameters already hold what the snapshot holds.
bool matches(juce::AudioProcessorValueTreeState& state, const juce::ValueTree& snapshot);
} // namespace StateSnapshot

} // namespace lindir
