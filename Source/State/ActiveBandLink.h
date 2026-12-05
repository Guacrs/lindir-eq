// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <atomic>

namespace lindir
{

// Ties the Active Band parameters (frequency, gain, Q) to the band selected
// in the editor, in both directions:
//
// - when the selection changes, the active parameters take that band's values
// - when the host moves an active parameter (a mapped controller, a Smart
//   Control, automation), the selected band follows
// - when the band itself moves (a drag, the panel, undo), the active
//   parameters follow so a mapped controller does not jump
//
// The active parameters never reach the audio path on their own, so with no
// band selected they do nothing, and a session that never used them sounds
// the same. The selection is kept in the session tree as activeBand.
//
// sync() runs on the message thread, from a 30 Hz timer while the plug-in
// exists, so a controller works with the editor closed too.
class ActiveBandLink : private juce::Timer
{
public:
    static inline const juce::Identifier selectionProperty { "activeBand" };
    static constexpr int fieldCount = 3;

    explicit ActiveBandLink(juce::AudioProcessorValueTreeState& state);
    ~ActiveBandLink() override;

    // Message thread. -1 clears the selection.
    void select(int band);
    int selected() const;

    // Message thread. One round of the rules above.
    void sync();

    void start() { startTimerHz(30); }

    // Any thread. The next sync() takes the active values from the band, as
    // after a selection change. Called after a session loads, so stored
    // active values never overwrite a band.
    void relink() noexcept { linkedBand.store(-2); }

private:
    void timerCallback() override { sync(); }
    juce::RangedAudioParameter* bandField(int band, int field) const;

    juce::AudioProcessorValueTreeState& state;
    std::array<juce::RangedAudioParameter*, fieldCount> active {};
    std::array<float, fieldCount> lastActive {};
    std::array<float, fieldCount> lastBand {};
    std::atomic<int> linkedBand { -2 };
};

} // namespace lindir
