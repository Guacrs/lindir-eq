// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include <atomic>
#include <vector>

namespace lindir
{

// Undo and redo for parameter edits.
//
// The history keeps a baseline of every undoable parameter, as normalised
// values. Parameter callbacks only raise atomic flags, so they are safe on
// any thread. The message thread calls poll(). Once the parameters have been
// still for settleMs and no change gesture is open, poll() compares the
// current values with the baseline. The changed parameters become one step:
// a whole node drag, or the several parameters one click writes.
//
// A change is recorded only when it looks like the user made it: the editor
// reported mouse or key activity within userWindowMs, a change gesture was
// open, or the host transport was stopped. Anything else, such as playback
// automation, moves the baseline without adding a step, so undo never fights
// the host's automation lanes.
//
// View settings (analyzer, zoom, snap, size) and the host-facing bypass are
// not part of the history.
class ParameterHistory : private juce::AudioProcessorParameter::Listener
{
public:
    static constexpr int maxSteps = 100;
    static constexpr double settleMs = 250.0;
    static constexpr double userWindowMs = 2000.0;
    static constexpr double staleGestureMs = 10000.0;

    struct Change
    {
        int slot = 0;
        float before = 0.0f;
        float after = 0.0f;
    };

    using Step = std::vector<Change>;

    explicit ParameterHistory(juce::AudioProcessorValueTreeState& state);
    ~ParameterHistory() override;

    static bool isUndoable(const juce::String& parameterID);

    // Message thread. The editor calls this from mouse and key handlers.
    void noteUserActivity(double nowMs) noexcept { lastUserMs = nowMs; }

    // Message thread. Commits settled changes. hostPlaying is the transport
    // state the processor saw in its last block.
    void poll(double nowMs, bool hostPlaying);

    // Message thread. Commits anything pending as a user step, then moves one
    // step back or forward. Returns false when there is nothing to do.
    bool undo(double nowMs);
    bool redo(double nowMs);

    bool canUndo() const noexcept { return ! undoSteps.empty() || pendingUser; }
    bool canRedo() const noexcept { return ! redoSteps.empty(); }
    int undoCount() const noexcept { return static_cast<int>(undoSteps.size()); }
    int redoCount() const noexcept { return static_cast<int>(redoSteps.size()); }

    // Any thread. The next poll() takes the current values as the baseline
    // and empties both stacks. Used after a session is loaded.
    void requestReset() noexcept { resetRequested.store(true); }

    // Message thread. Takes the current values as the baseline without
    // adding a step and keeps both stacks.
    void absorbPending();

    // Message thread. Records the difference from the baseline as one step
    // now, whoever made it. Preset loads and A/B swaps call this so a whole
    // state change undoes in one go.
    void commitNow();

    int parameterCount() const noexcept { return static_cast<int>(parameters.size()); }
    const juce::RangedAudioParameter* parameterAt(int slot) const noexcept { return parameters[static_cast<size_t>(slot)]; }

private:
    void parameterValueChanged(int parameterIndex, float newValue) override;
    void parameterGestureChanged(int parameterIndex, bool gestureIsStarting) override;

    void takeFlags(double nowMs, bool hostPlaying);
    void commit(bool record);
    void rebase();
    void apply(const Step& step, bool forward);

    std::vector<juce::RangedAudioParameter*> parameters;
    std::vector<float> baseline;
    std::vector<Step> undoSteps;
    std::vector<Step> redoSteps;

    std::atomic<bool> dirty { false };
    std::atomic<bool> gestureSeen { false };
    std::atomic<int> openGestures { 0 };
    std::atomic<bool> resetRequested { false };

    double lastUserMs = -1.0e12;
    double lastChangeMs = -1.0e12;
    bool pending = false;
    bool pendingUser = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ParameterHistory)
};

} // namespace lindir
