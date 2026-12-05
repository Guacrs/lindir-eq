// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#include "PluginProcessor.h"
#include "UI/BandEdit.h"
#include "UI/PluginEditor.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

namespace
{

using lindir::ParameterHistory;
namespace ids = lindir::ParameterIDs;

juce::RangedAudioParameter& param(lindir::LindirEQAudioProcessor& processor, const juce::String& id)
{
    auto* value = processor.getState().apvts.getParameter(id);
    REQUIRE(value != nullptr);
    return *value;
}

float plain(lindir::LindirEQAudioProcessor& processor, const juce::String& id)
{
    auto& p = param(processor, id);
    return p.convertFrom0to1(p.getValue());
}

void setPlain(lindir::LindirEQAudioProcessor& processor, const juce::String& id, float value)
{
    auto& p = param(processor, id);
    p.setValueNotifyingHost(p.convertTo0to1(value));
}

// The editor polls every frame. One poll sees the change, then time passes
// beyond the settle window and the next poll commits it.
double settle(ParameterHistory& history, double now, bool playing = false)
{
    now += 30.0;
    history.poll(now, playing);
    now += ParameterHistory::settleMs + 10.0;
    history.poll(now, playing);
    return now;
}

const juce::String gain1 = ids::bandId(0, ids::gain);
const juce::String freq1 = ids::bandId(0, ids::frequency);
const juce::String gain2 = ids::bandId(1, ids::gain);

} // namespace

TEST_CASE("History records an edit, undoes it, and redoes it")
{
    lindir::LindirEQAudioProcessor processor;
    auto& history = processor.getHistory();
    double now = 1000.0;
    history.poll(now, false);

    setPlain(processor, gain1, 6.0f);
    history.poll(now, false);
    CHECK(history.undoCount() == 0); // still settling

    now = settle(history, now);
    REQUIRE(history.undoCount() == 1);
    CHECK_FALSE(history.canRedo());

    REQUIRE(history.undo(now));
    CHECK(plain(processor, gain1) == Catch::Approx(0.0f).margin(1.0e-3));
    CHECK(history.canRedo());

    // Undo itself is not a new step.
    now = settle(history, now);
    CHECK(history.undoCount() == 0);
    CHECK(history.redoCount() == 1);

    REQUIRE(history.redo(now));
    CHECK(plain(processor, gain1) == Catch::Approx(6.0f).margin(1.0e-3));
    CHECK(history.undoCount() == 1);
    CHECK_FALSE(history.redo(now));
}

TEST_CASE("A gesture and a multi-parameter click are one step each")
{
    lindir::LindirEQAudioProcessor processor;
    auto& history = processor.getHistory();
    double now = 1000.0;

    auto& gain = param(processor, gain1);
    gain.beginChangeGesture();

    for (int step = 1; step <= 10; ++step)
    {
        gain.setValueNotifyingHost(gain.convertTo0to1(static_cast<float>(step)));
        now += ParameterHistory::settleMs * 2.0; // a slow drag
        history.poll(now, true);
    }

    CHECK(history.undoCount() == 0); // the gesture is still open
    gain.endChangeGesture();
    now = settle(history, now, true);
    REQUIRE(history.undoCount() == 1);

    // Placing a band writes several parameters from one click.
    history.noteUserActivity(now);
    lindir::applyDraft(processor.getState(), 3, lindir::draftAt(250.0f, -4.0f));
    now = settle(history, now);
    REQUIRE(history.undoCount() == 2);

    REQUIRE(history.undo(now));
    CHECK_FALSE(lindir::bandIsPlaced(processor.getState().bandTarget(3)));
    CHECK(plain(processor, gain1) == Catch::Approx(10.0f).margin(1.0e-3));

    REQUIRE(history.undo(now));
    CHECK(plain(processor, gain1) == Catch::Approx(0.0f).margin(1.0e-3));
}

TEST_CASE("Playback automation is not an undo step and undo leaves it alone")
{
    lindir::LindirEQAudioProcessor processor;
    auto& history = processor.getHistory();
    double now = 1000.0;

    history.noteUserActivity(now);
    setPlain(processor, gain1, 3.0f);
    now = settle(history, now, true);
    REQUIRE(history.undoCount() == 1);

    // Much later, the host plays automation on another band.
    now += ParameterHistory::userWindowMs * 4.0;
    setPlain(processor, freq1, 4000.0f);
    now = settle(history, now, true);
    CHECK(history.undoCount() == 1);

    REQUIRE(history.undo(now));
    CHECK(plain(processor, gain1) == Catch::Approx(0.0f).margin(1.0e-3));
    CHECK(plain(processor, freq1) == Catch::Approx(4000.0f).epsilon(1.0e-3));
}

TEST_CASE("A new edit after undo drops the redo branch")
{
    lindir::LindirEQAudioProcessor processor;
    auto& history = processor.getHistory();
    double now = 1000.0;

    setPlain(processor, gain1, 2.0f);
    now = settle(history, now);
    setPlain(processor, gain1, 4.0f);
    now = settle(history, now);
    REQUIRE(history.undoCount() == 2);

    REQUIRE(history.undo(now));
    CHECK(history.redoCount() == 1);

    setPlain(processor, gain2, -5.0f);
    now = settle(history, now);
    CHECK(history.redoCount() == 0);
    CHECK_FALSE(history.redo(now));
    CHECK(plain(processor, gain1) == Catch::Approx(2.0f).margin(1.0e-3));
}

TEST_CASE("Undo straight after an edit takes that edit back")
{
    lindir::LindirEQAudioProcessor processor;
    auto& history = processor.getHistory();
    double now = 1000.0;

    setPlain(processor, gain1, 7.0f);
    // No poll and no settle: the user hits Cmd-Z at once.
    REQUIRE(history.undo(now));
    CHECK(plain(processor, gain1) == Catch::Approx(0.0f).margin(1.0e-3));
}

TEST_CASE("View settings and bypass are outside the history")
{
    CHECK_FALSE(ParameterHistory::isUndoable(ids::uiScale));
    CHECK_FALSE(ParameterHistory::isUndoable(ids::analyzer));
    CHECK_FALSE(ParameterHistory::isUndoable(ids::displayRange));
    CHECK_FALSE(ParameterHistory::isUndoable(ids::noteSnap));
    CHECK_FALSE(ParameterHistory::isUndoable(ids::fullScreen));
    CHECK_FALSE(ParameterHistory::isUndoable(ids::sidechainTrace));
    CHECK_FALSE(ParameterHistory::isUndoable(ids::bypass));
    CHECK(ParameterHistory::isUndoable(ids::outputGain));
    CHECK(ParameterHistory::isUndoable(ids::processingMode));
    CHECK(ParameterHistory::isUndoable(gain1));

    lindir::LindirEQAudioProcessor processor;
    auto& history = processor.getHistory();
    double now = 1000.0;
    param(processor, ids::analyzer).setValueNotifyingHost(0.0f);
    param(processor, ids::noteSnap).setValueNotifyingHost(1.0f);
    now = settle(history, now);
    CHECK(history.undoCount() == 0);
}

TEST_CASE("Loading a session clears the history")
{
    lindir::LindirEQAudioProcessor source;
    setPlain(source, gain1, 5.0f);
    juce::MemoryBlock block;
    source.getStateInformation(block);

    lindir::LindirEQAudioProcessor processor;
    auto& history = processor.getHistory();
    double now = 1000.0;
    setPlain(processor, gain2, 3.0f);
    now = settle(history, now);
    REQUIRE(history.undoCount() == 1);

    processor.setStateInformation(block.getData(), static_cast<int>(block.getSize()));
    now = settle(history, now);
    CHECK(history.undoCount() == 0);
    CHECK(history.redoCount() == 0);
    CHECK(plain(processor, gain1) == Catch::Approx(5.0f).margin(1.0e-3));
}

TEST_CASE("History keeps a bounded number of steps")
{
    lindir::LindirEQAudioProcessor processor;
    auto& history = processor.getHistory();
    double now = 1000.0;

    for (int step = 0; step < ParameterHistory::maxSteps + 20; ++step)
    {
        setPlain(processor, gain1, (step % 2 == 0) ? 1.0f : -1.0f);
        now = settle(history, now);
    }

    CHECK(history.undoCount() == ParameterHistory::maxSteps);
}

TEST_CASE("commitNow records a whole-state change even during playback")
{
    lindir::LindirEQAudioProcessor processor;
    auto& history = processor.getHistory();
    setPlain(processor, gain1, 2.0f);
    setPlain(processor, gain2, -2.0f);
    history.commitNow();
    REQUIRE(history.undoCount() == 1);
    REQUIRE(history.undo(5000.0));
    CHECK(plain(processor, gain1) == Catch::Approx(0.0f).margin(1.0e-3));
    CHECK(plain(processor, gain2) == Catch::Approx(0.0f).margin(1.0e-3));
}

TEST_CASE("Editor shortcuts drive undo and redo")
{
    lindir::LindirEQAudioProcessor processor;
    lindir::PluginEditor editor(processor);
    setPlain(processor, gain1, 4.0f);

    CHECK(editor.keyPressed(juce::KeyPress('z', juce::ModifierKeys::commandModifier, 0)));
    CHECK(plain(processor, gain1) == Catch::Approx(0.0f).margin(1.0e-3));

    CHECK(editor.keyPressed(juce::KeyPress('z', juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier, 0)));
    CHECK(plain(processor, gain1) == Catch::Approx(4.0f).margin(1.0e-3));
}
