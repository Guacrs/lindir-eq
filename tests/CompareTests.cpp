// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#include "PluginProcessor.h"
#include "UI/PluginEditor.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

namespace
{

using lindir::CompareSlots;
namespace ids = lindir::ParameterIDs;
namespace snapshot = lindir::StateSnapshot;

float plain(lindir::LindirEQAudioProcessor& processor, const juce::String& id)
{
    auto* p = processor.getState().apvts.getParameter(id);
    REQUIRE(p != nullptr);
    return p->convertFrom0to1(p->getValue());
}

void setPlain(lindir::LindirEQAudioProcessor& processor, const juce::String& id, float value)
{
    auto* p = processor.getState().apvts.getParameter(id);
    REQUIRE(p != nullptr);
    p->setValueNotifyingHost(p->convertTo0to1(value));
}

const juce::String gain1 = ids::bandId(0, ids::gain);
const juce::String freq1 = ids::bandId(0, ids::frequency);
const juce::String enabled1 = ids::bandId(0, ids::enabled);

} // namespace

TEST_CASE("A and B hold separate states")
{
    lindir::LindirEQAudioProcessor processor;
    auto& compare = processor.getCompare();
    REQUIRE(compare.active() == CompareSlots::a);

    setPlain(processor, enabled1, 1.0f);
    setPlain(processor, gain1, 6.0f);

    // B starts as a copy of A.
    compare.toggle();
    REQUIRE(compare.active() == CompareSlots::b);
    CHECK(plain(processor, gain1) == Catch::Approx(6.0f).margin(1.0e-3));
    CHECK_FALSE(compare.slotsDiffer());

    setPlain(processor, gain1, -9.0f);
    setPlain(processor, freq1, 200.0f);
    CHECK(compare.slotsDiffer());

    compare.toggle();
    REQUIRE(compare.active() == CompareSlots::a);
    CHECK(plain(processor, gain1) == Catch::Approx(6.0f).margin(1.0e-3));
    CHECK(plain(processor, freq1) == Catch::Approx(1000.0f).epsilon(1.0e-3));

    compare.switchTo(CompareSlots::b);
    CHECK(plain(processor, gain1) == Catch::Approx(-9.0f).margin(1.0e-3));
    CHECK(plain(processor, freq1) == Catch::Approx(200.0f).epsilon(1.0e-3));

    // Switching to the active slot does nothing.
    compare.switchTo(CompareSlots::b);
    CHECK(plain(processor, gain1) == Catch::Approx(-9.0f).margin(1.0e-3));
}

TEST_CASE("Copy goes from the active slot to the other one, or back")
{
    lindir::LindirEQAudioProcessor processor;
    auto& compare = processor.getCompare();
    compare.toggle(); // B
    setPlain(processor, gain1, 3.0f);
    compare.toggle(); // A, gain 0
    setPlain(processor, gain1, -4.0f);

    SECTION("A to B overwrites B and leaves A playing")
    {
        compare.copyActiveToOther();
        CHECK(plain(processor, gain1) == Catch::Approx(-4.0f).margin(1.0e-3));
        compare.toggle();
        CHECK(plain(processor, gain1) == Catch::Approx(-4.0f).margin(1.0e-3));
    }

    SECTION("B to A loads B into A as one undo step")
    {
        compare.copyOtherToActive();
        CHECK(compare.active() == CompareSlots::a);
        CHECK(plain(processor, gain1) == Catch::Approx(3.0f).margin(1.0e-3));

        auto& history = processor.getHistory();
        REQUIRE(history.undo(10000.0));
        CHECK(plain(processor, gain1) == Catch::Approx(-4.0f).margin(1.0e-3));
    }
}

TEST_CASE("A/B is saved with the session")
{
    juce::MemoryBlock block;

    {
        lindir::LindirEQAudioProcessor processor;
        setPlain(processor, gain1, 2.0f);
        processor.getCompare().toggle();
        setPlain(processor, gain1, 8.0f);
        processor.getStateInformation(block);
    }

    lindir::LindirEQAudioProcessor restored;
    restored.setStateInformation(block.getData(), static_cast<int>(block.getSize()));
    CHECK(restored.getCompare().active() == CompareSlots::b);
    CHECK(plain(restored, gain1) == Catch::Approx(8.0f).margin(1.0e-3));

    restored.getCompare().toggle();
    CHECK(plain(restored, gain1) == Catch::Approx(2.0f).margin(1.0e-3));
}

TEST_CASE("A session from before A/B opens on A with B equal to it")
{
    lindir::LindirEQAudioProcessor original;
    setPlain(original, gain1, 5.0f);
    auto legacy = original.getState().copyState();
    legacy.removeChild(legacy.getChildWithName(CompareSlots::treeType), nullptr);
    REQUIRE_FALSE(legacy.getChildWithName(CompareSlots::treeType).isValid());

    lindir::LindirEQAudioProcessor opened;
    opened.getCompare().toggle(); // leave stale A/B data behind
    setPlain(opened, gain1, -7.0f);
    opened.getState().replaceState(legacy);

    CHECK(opened.getCompare().active() == CompareSlots::a);
    CHECK(plain(opened, gain1) == Catch::Approx(5.0f).margin(1.0e-3));
    opened.getCompare().toggle();
    CHECK(plain(opened, gain1) == Catch::Approx(5.0f).margin(1.0e-3));
}

TEST_CASE("Switching slots starts a fresh undo history")
{
    lindir::LindirEQAudioProcessor processor;
    auto& history = processor.getHistory();
    setPlain(processor, gain1, 4.0f);
    history.commitNow();
    REQUIRE(history.undoCount() == 1);

    processor.getCompare().toggle();
    history.poll(20000.0, false);
    history.poll(30000.0, false);
    CHECK(history.undoCount() == 0);
    CHECK_FALSE(history.undo(30000.0));
}

TEST_CASE("Snapshots cover the sound and leave the view alone")
{
    lindir::LindirEQAudioProcessor processor;
    auto& apvts = processor.getState().apvts;
    CHECK(snapshot::covers(gain1));
    CHECK(snapshot::covers(ids::outputGain));
    CHECK_FALSE(snapshot::covers(ids::uiScale));
    CHECK_FALSE(snapshot::covers(ids::bypass));

    setPlain(processor, gain1, 5.0f);
    setPlain(processor, ids::outputGain, -3.0f);
    const auto shot = snapshot::capture(apvts);
    CHECK_FALSE(shot.getChildWithProperty(snapshot::idProperty, ids::uiScale).isValid());
    CHECK(snapshot::matches(apvts, shot));

    // A parameter the snapshot does not name goes back to its default.
    auto partial = shot.createCopy();
    partial.removeChild(partial.getChildWithProperty(snapshot::idProperty, ids::outputGain), nullptr);
    setPlain(processor, ids::outputGain, 9.0f);
    setPlain(processor, ids::displayRange, 0.0f);
    REQUIRE(snapshot::apply(apvts, partial));
    CHECK(plain(processor, gain1) == Catch::Approx(5.0f).margin(1.0e-3));
    CHECK(plain(processor, ids::outputGain) == Catch::Approx(0.0f).margin(1.0e-3));
    CHECK(plain(processor, ids::displayRange) == Catch::Approx(0.0f));

    CHECK_FALSE(snapshot::apply(apvts, juce::ValueTree("NotASnapshot")));
}

TEST_CASE("Editor A/B button switches the state")
{
    lindir::LindirEQAudioProcessor processor;
    lindir::PluginEditor editor(processor);
    setPlain(processor, gain1, 3.0f);
    editor.toggleCompare();
    setPlain(processor, gain1, -3.0f);
    editor.toggleCompare();
    CHECK(processor.getCompare().active() == CompareSlots::a);
    CHECK(plain(processor, gain1) == Catch::Approx(3.0f).margin(1.0e-3));
}
