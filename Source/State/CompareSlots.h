// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "ParameterHistory.h"
#include "StateSnapshot.h"

namespace lindir
{

// Two complete EQ states, A and B. The active one is the live parameters.
// The other is a snapshot kept in the session tree under <Compare>, so it is
// saved and restored with the session and survives the editor closing.
//
// Switching swaps the live parameters with the stored snapshot. Until the
// other slot has been visited or copied into, it holds the same state as
// the active one. Switching starts a fresh undo history, because the old
// steps describe the other slot. Copying the active slot over the other one
// changes nothing that is playing.
//
// Message thread only.
class CompareSlots
{
public:
    enum Slot
    {
        a = 0,
        b = 1
    };

    static inline const juce::Identifier treeType { "Compare" };
    static inline const juce::Identifier activeProperty { "active" };

    CompareSlots(juce::AudioProcessorValueTreeState& state, ParameterHistory& history);

    Slot active() const;
    static const char* name(Slot slot) noexcept { return slot == a ? "A" : "B"; }
    static Slot other(Slot slot) noexcept { return slot == a ? b : a; }

    void switchTo(Slot slot);
    void toggle() { switchTo(other(active())); }

    // Stores the live state as the inactive slot: A to B while A is active.
    void copyActiveToOther();

    // Makes the live state what the inactive slot holds, as one undo step,
    // and keeps the active slot: B to A while A is active.
    void copyOtherToActive();

    // True when the inactive slot differs from what is playing.
    bool slotsDiffer() const;

private:
    juce::ValueTree compareTree() const;
    juce::ValueTree storedSnapshot() const;
    void store(const juce::ValueTree& snapshot);

    juce::AudioProcessorValueTreeState& state;
    ParameterHistory& history;
};

} // namespace lindir
