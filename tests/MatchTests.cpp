// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#include "DSP/EqMatch.h"
#include "DSP/ResponseCurve.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>

namespace
{

constexpr double rate = 48000.0;
namespace match = lindir::eqmatch;

std::vector<float> grid(int count = 320)
{
    std::vector<float> hz(static_cast<size_t>(count));

    for (int i = 0; i < count; ++i)
        hz[static_cast<size_t>(i)] = static_cast<float>(10.0 * std::pow(3000.0, static_cast<double>(i) / (count - 1)));

    return hz;
}

lindir::BandTarget band(lindir::EqType type, float hz, float db, float q)
{
    lindir::BandTarget target;
    target.enabled = true;
    target.type = type;
    target.frequencyHz = hz;
    target.gainDb = db;
    target.q = q;
    return target;
}

} // namespace

TEST_CASE("Match fit reproduces a curve drawn by known bands")
{
    const auto hz = grid();
    const std::vector<lindir::BandTarget> source {
        band(lindir::EqType::bell, 200.0f, 4.0f, 1.0f),
        band(lindir::EqType::bell, 3000.0f, -5.0f, 2.0f),
        band(lindir::EqType::highShelf, 9000.0f, 3.0f, 0.707f),
    };
    const auto target = match::render(hz, source, rate);

    const auto fitted = match::fit(hz, target, 8, rate);
    REQUIRE_FALSE(fitted.empty());
    CHECK(fitted.size() <= 8);

    const float error = match::residualRms(hz, target, match::render(hz, fitted, rate));
    INFO("rms " << error << " bands " << fitted.size());
    CHECK(error < 0.5f);

    for (const auto& b : fitted)
    {
        CHECK(b.enabled);
        CHECK_FALSE(b.dynamic.enabled);
        CHECK(std::abs(b.gainDb) <= match::limitDb);
    }
}

TEST_CASE("Match fit leaves a flat curve alone and respects the band budget")
{
    const auto hz = grid();
    CHECK(match::fit(hz, std::vector<float>(hz.size(), 0.0f), 8, rate).empty());

    // A wiggly target needs more than two bands; the fit stops at two.
    std::vector<float> wiggle(hz.size());

    for (size_t i = 0; i < hz.size(); ++i)
        wiggle[i] = 4.0f * static_cast<float>(std::sin(std::log2(hz[i] / 25.0f) * 2.0));

    CHECK(match::fit(hz, wiggle, 2, rate).size() == 2);
    CHECK(match::fit(hz, wiggle, 0, rate).empty());
}

TEST_CASE("Match target is the smoothed difference without its overall level")
{
    const auto hz = grid();
    std::vector<float> reference(hz.size(), -30.0f);
    std::vector<float> current(hz.size(), -40.0f);

    // The reference is 10 dB louder everywhere, plus 6 dB more around 1 kHz.
    for (size_t i = 0; i < hz.size(); ++i)
        if (hz[i] > 700.0f && hz[i] < 1400.0f)
            reference[i] += 6.0f;

    const auto full = match::targetCurve(hz, reference, current, 1.0f);
    const auto half = match::targetCurve(hz, reference, current, 0.5f);

    size_t at1k = 0;
    size_t at100 = 0;

    for (size_t i = 0; i < hz.size(); ++i)
    {
        if (std::abs(hz[i] - 1000.0f) < std::abs(hz[at1k] - 1000.0f))
            at1k = i;

        if (std::abs(hz[i] - 100.0f) < std::abs(hz[at100] - 100.0f))
            at100 = i;
    }

    // The 10 dB loudness gap is gone; only the shape is left.
    CHECK(std::abs(full[at100]) < 1.0f);
    CHECK(full[at1k] > 4.0f);
    CHECK(half[at1k] == Catch::Approx(full[at1k] * 0.5f).margin(1.0e-3));

    // Outside the fit range the target is flat.
    CHECK(full[0] == 0.0f);
}

TEST_CASE("Match average is a power average that skips silence")
{
    match::Average average(4);
    const float loud[4] = { -10.0f, -20.0f, -30.0f, -40.0f };
    const float quiet[4] = { -13.0f, -20.0f, -30.0f, -40.0f };
    const float silent[4] = { -150.0f, -150.0f, -150.0f, -150.0f };

    average.add(loud);
    average.add(quiet);
    average.add(silent);
    CHECK(average.frames() == 2);

    const auto db = average.decibels();
    // Mean of 0.1 and 0.05 in power is 0.075: -11.25 dB.
    CHECK(db[0] == Catch::Approx(-11.249f).margin(0.01f));
    CHECK(db[1] == Catch::Approx(-20.0f).margin(1.0e-3f));

    average.clear();
    CHECK(average.frames() == 0);
    CHECK(average.decibels()[0] == Catch::Approx(-120.0f));
}

#include "PluginProcessor.h"
#include "UI/PluginEditor.h"

namespace
{

struct TempFolder
{
    TempFolder()
        : folder(juce::File::getSpecialLocation(juce::File::tempDirectory)
                     .getChildFile("LindirMatchTest-" + juce::Uuid().toString()))
    {
    }

    ~TempFolder() { folder.deleteRecursively(); }

    juce::File folder;
};

// A spectrum on the grid: a gentle pink slope plus the given bands' shape.
std::vector<float> spectrumWith(const std::vector<float>& hz, const std::vector<lindir::BandTarget>& shape)
{
    auto db = match::render(hz, shape, rate);

    for (size_t i = 0; i < hz.size(); ++i)
        db[i] += -30.0f - 3.0f * static_cast<float>(std::log2(hz[i] / 1000.0f));

    return db;
}

void listen(lindir::MatchSession& session, const std::vector<float>& current, const std::vector<float>* side, int frames = 20)
{
    session.setListening(true);

    for (int frame = 0; frame < frames; ++frame)
        session.addFrames(current.data(), side != nullptr ? side->data() : nullptr);

    session.setListening(false);
}

} // namespace

TEST_CASE("Match against the sidechain writes editable bands as one undo step")
{
    lindir::LindirEQAudioProcessor processor;
    auto& session = processor.getMatch();
    const auto hz = grid();
    session.setGrid(hz);

    const auto current = spectrumWith(hz, {});
    const auto reference = spectrumWith(hz, { band(lindir::EqType::bell, 2500.0f, 5.0f, 1.2f),
                                              band(lindir::EqType::lowShelf, 120.0f, -4.0f, 0.707f) });

    CHECK(session.apply(rate).empty()); // nothing heard yet

    // Frames arriving while not listening are ignored.
    session.addFrames(current.data(), reference.data());
    CHECK(session.currentFrames() == 0);

    listen(session, current, &reference);
    REQUIRE(session.currentFrames() == 20);
    REQUIRE(session.sidechainFrames() == 20);
    REQUIRE(session.hasReference());

    // Keep one band of the user's own; the match must not overwrite it.
    *dynamic_cast<juce::AudioParameterBool*>(processor.getState().apvts.getParameter(lindir::ParameterIDs::bandId(0, lindir::ParameterIDs::enabled))) = true;

    const auto written = session.apply(rate);
    REQUIRE_FALSE(written.empty());
    CHECK(std::find(written.begin(), written.end(), 0) == written.end());

    std::vector<lindir::BandTarget> placed;

    for (int index : written)
    {
        const auto target = processor.getState().bandTarget(index);
        CHECK(target.enabled);
        CHECK_FALSE(target.dynamic.enabled);
        placed.push_back(target);
    }

    // What was written follows the difference closely.
    const auto wanted = session.target();
    CHECK(match::residualRms(hz, wanted, match::render(hz, placed, rate)) < 0.6f);

    REQUIRE(processor.getHistory().undo(1.0e6));

    for (int index : written)
        CHECK_FALSE(processor.getState().bandTarget(index).enabled);
}

TEST_CASE("Amount scales the match and a snapshot replaces the sidechain")
{
    TempFolder temp;
    lindir::LindirEQAudioProcessor processor;
    auto& session = processor.getMatch();
    session.setFolder(temp.folder);
    const auto hz = grid();
    session.setGrid(hz);
    const auto current = spectrumWith(hz, {});
    const auto reference = spectrumWith(hz, { band(lindir::EqType::bell, 800.0f, 6.0f, 1.0f) });
    listen(session, current, &reference);

    const auto full = session.target();
    session.setAmount(0.25f);
    const auto quarter = session.target();
    REQUIRE(full.size() == quarter.size());

    for (size_t i = 0; i < full.size(); i += 17)
        CHECK(quarter[i] == Catch::Approx(full[i] * 0.25f).margin(1.0e-3));

    // Store the sidechain as a snapshot, save it, forget it, load it back.
    session.setAmount(1.0f);
    REQUIRE(session.storeSidechainAsSnapshot());
    REQUIRE(session.saveSnapshot("Mix Ref"));
    CHECK(session.savedNames().contains("Mix Ref"));

    lindir::LindirEQAudioProcessor other;
    auto& elsewhere = other.getMatch();
    elsewhere.setFolder(temp.folder);
    elsewhere.setGrid(hz);
    CHECK_FALSE(elsewhere.hasSnapshot());
    REQUIRE(elsewhere.loadSnapshot("Mix Ref"));
    CHECK(elsewhere.getSource() == lindir::MatchSession::Source::snapshot);
    CHECK(elsewhere.hasReference());

    // With only its own track heard, the snapshot is enough to match.
    listen(elsewhere, current, nullptr);
    CHECK(elsewhere.sidechainFrames() == 0);
    const auto viaSnapshot = elsewhere.target();
    REQUIRE(viaSnapshot.size() == full.size());
    CHECK(match::residualRms(hz, viaSnapshot, full) < 0.1f);
}

TEST_CASE("A stored snapshot is kept with the session")
{
    const auto hz = grid();
    juce::MemoryBlock block;

    {
        lindir::LindirEQAudioProcessor processor;
        processor.getMatch().setGrid(hz);
        const auto current = spectrumWith(hz, { band(lindir::EqType::bell, 300.0f, 3.0f, 1.0f) });
        listen(processor.getMatch(), current, nullptr);
        REQUIRE(processor.getMatch().storeCurrentAsSnapshot());
        processor.getStateInformation(block);
    }

    lindir::LindirEQAudioProcessor restored;
    restored.setStateInformation(block.getData(), static_cast<int>(block.getSize()));
    restored.getMatch().setGrid(hz);
    CHECK(restored.getMatch().hasSnapshot());
    CHECK(restored.getMatch().snapshot().size() == hz.size());
}

TEST_CASE("Editor opens and closes the match panel, and its controls have hints")
{
    lindir::LindirEQAudioProcessor processor;
    lindir::PluginEditor editor(processor);
    CHECK_FALSE(editor.isMatchShowing());
    editor.showMatch(true);
    CHECK(editor.isMatchShowing());

    std::vector<juce::Component*> stack { &editor };
    int checked = 0;

    while (! stack.empty())
    {
        auto* component = stack.back();
        stack.pop_back();

        for (auto* child : component->getChildren())
        {
            if (auto* panel = dynamic_cast<lindir::MatchPanel*>(child))
            {
                for (auto* control : panel->getChildren())
                    if (dynamic_cast<juce::Button*>(control) != nullptr || dynamic_cast<juce::Slider*>(control) != nullptr
                        || dynamic_cast<juce::ComboBox*>(control) != nullptr)
                    {
                        auto* client = dynamic_cast<juce::TooltipClient*>(control);

                        if (dynamic_cast<juce::TextButton*>(control) != nullptr
                            && dynamic_cast<juce::TextButton*>(control)->getButtonText() == "Close")
                            continue;

                        REQUIRE(client != nullptr);
                        CHECK(client->getTooltip().isNotEmpty());
                        ++checked;
                    }
            }

            stack.push_back(child);
        }
    }

    CHECK(checked >= 6);
    editor.showMatch(false);
    CHECK_FALSE(editor.isMatchShowing());
    CHECK_FALSE(processor.getMatch().isListening());
}
