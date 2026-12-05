// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#include "PluginProcessor.h"
#include "UI/PluginEditor.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

namespace
{

namespace ids = lindir::ParameterIDs;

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

void placeBand(lindir::LindirEQAudioProcessor& processor, int band, float hz, float db, float q)
{
    setPlain(processor, ids::bandId(band, ids::enabled), 1.0f);
    setPlain(processor, ids::bandId(band, ids::frequency), hz);
    setPlain(processor, ids::bandId(band, ids::gain), db);
    setPlain(processor, ids::bandId(band, ids::q), q);
}

} // namespace

TEST_CASE("Active band parameters exist, are automatable, and default to neutral")
{
    lindir::LindirEQAudioProcessor processor;

    for (const char* id : { ids::activeFrequency, ids::activeGain, ids::activeQ })
    {
        auto* p = processor.getState().apvts.getParameter(id);
        REQUIRE(p != nullptr);
        CHECK(p->isAutomatable());
        CHECK_FALSE(lindir::ParameterHistory::isUndoable(id));
        CHECK_FALSE(lindir::StateSnapshot::covers(id));
    }

    CHECK(plain(processor, ids::activeFrequency) == Catch::Approx(1000.0f).epsilon(1.0e-3));
    CHECK(plain(processor, ids::activeGain) == Catch::Approx(0.0f).margin(1.0e-3));
    CHECK(processor.getActiveBand().selected() == -1);
}

TEST_CASE("Active band follows the selection and drives the selected band")
{
    lindir::LindirEQAudioProcessor processor;
    auto& link = processor.getActiveBand();
    placeBand(processor, 2, 250.0f, -3.0f, 2.0f);
    placeBand(processor, 5, 6000.0f, 4.0f, 0.7f);

    link.select(2);
    CHECK(plain(processor, ids::activeFrequency) == Catch::Approx(250.0f).epsilon(1.0e-3));
    CHECK(plain(processor, ids::activeGain) == Catch::Approx(-3.0f).margin(1.0e-3));
    CHECK(plain(processor, ids::activeQ) == Catch::Approx(2.0f).epsilon(1.0e-3));

    // A mapped controller moves the active gain: band 3 follows.
    setPlain(processor, ids::activeGain, 5.0f);
    link.sync();
    CHECK(plain(processor, ids::bandId(2, ids::gain)) == Catch::Approx(5.0f).margin(1.0e-3));
    CHECK(plain(processor, ids::bandId(5, ids::gain)) == Catch::Approx(4.0f).margin(1.0e-3));

    // Dragging the band moves the active value, so the controller won't jump.
    setPlain(processor, ids::bandId(2, ids::frequency), 400.0f);
    link.sync();
    CHECK(plain(processor, ids::activeFrequency) == Catch::Approx(400.0f).epsilon(1.0e-3));

    // Selecting another band retargets without touching either band.
    link.select(5);
    CHECK(plain(processor, ids::activeGain) == Catch::Approx(4.0f).margin(1.0e-3));
    CHECK(plain(processor, ids::bandId(2, ids::gain)) == Catch::Approx(5.0f).margin(1.0e-3));
    setPlain(processor, ids::activeQ, 3.0f);
    link.sync();
    CHECK(plain(processor, ids::bandId(5, ids::q)) == Catch::Approx(3.0f).epsilon(1.0e-3));
    CHECK(plain(processor, ids::bandId(2, ids::q)) == Catch::Approx(2.0f).epsilon(1.0e-3));
}

TEST_CASE("With no band selected the active parameters do nothing")
{
    lindir::LindirEQAudioProcessor processor;
    placeBand(processor, 0, 500.0f, 2.0f, 1.0f);
    processor.getActiveBand().select(-1);
    setPlain(processor, ids::activeGain, -12.0f);
    processor.getActiveBand().sync();
    CHECK(plain(processor, ids::bandId(0, ids::gain)) == Catch::Approx(2.0f).margin(1.0e-3));
}

TEST_CASE("A loaded session never pushes stored active values onto a band")
{
    juce::MemoryBlock block;

    {
        lindir::LindirEQAudioProcessor processor;
        placeBand(processor, 1, 800.0f, 6.0f, 1.0f);
        processor.getActiveBand().select(1);
        processor.getStateInformation(block);
    }

    lindir::LindirEQAudioProcessor restored;
    placeBand(restored, 1, 100.0f, -8.0f, 1.0f);
    restored.getActiveBand().select(1);
    setPlain(restored, ids::activeGain, -8.0f);
    restored.setStateInformation(block.getData(), static_cast<int>(block.getSize()));
    restored.getActiveBand().sync();
    CHECK(restored.getActiveBand().selected() == 1);
    CHECK(plain(restored, ids::bandId(1, ids::gain)) == Catch::Approx(6.0f).margin(1.0e-3));
    CHECK(plain(restored, ids::activeGain) == Catch::Approx(6.0f).margin(1.0e-3));
}

TEST_CASE("A session from before active-band controls sounds the same")
{
    lindir::LindirEQAudioProcessor original;
    placeBand(original, 0, 300.0f, 3.0f, 1.5f);
    auto legacy = original.getState().copyState();

    for (const char* id : { ids::activeFrequency, ids::activeGain, ids::activeQ })
        legacy.removeChild(legacy.getChildWithProperty("id", id), nullptr);

    legacy.removeProperty(lindir::ActiveBandLink::selectionProperty, nullptr);

    lindir::LindirEQAudioProcessor opened;
    opened.getActiveBand().select(0);
    setPlain(opened, ids::activeGain, 12.0f);
    juce::MemoryBlock block;
    {
        auto xml = legacy.createXml();
        juce::AudioProcessor::copyXmlToBinary(*xml, block);
    }
    opened.setStateInformation(block.getData(), static_cast<int>(block.getSize()));
    opened.getActiveBand().sync();
    CHECK(plain(opened, ids::bandId(0, ids::gain)) == Catch::Approx(3.0f).margin(1.0e-3));
}

TEST_CASE("Selecting a band in the editor retargets the active controls")
{
    lindir::LindirEQAudioProcessor processor;
    placeBand(processor, 0, 120.0f, 1.0f, 1.0f);
    placeBand(processor, 3, 2400.0f, -5.0f, 1.0f);
    lindir::PluginEditor editor(processor);
    editor.selectBand(3);
    CHECK(processor.getActiveBand().selected() == 3);
    CHECK(plain(processor, ids::activeGain) == Catch::Approx(-5.0f).margin(1.0e-3));
}
