// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#include "DSP/ResponseCurve.h"
#include "PluginProcessor.h"
#include "UI/BandEdit.h"
#include "UI/EqDisplay.h"
#include "UI/HelpHints.h"
#include "UI/Sketch.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>

namespace
{

constexpr double rate = 48000.0;

std::vector<float> grid()
{
    std::vector<float> hz(320);

    for (int i = 0; i < 320; ++i)
        hz[static_cast<size_t>(i)] = static_cast<float>(10.0 * std::pow(3000.0, i / 319.0));

    return hz;
}

int binFor(const std::vector<float>& hz, float f)
{
    int best = 0;

    for (int i = 0; i < static_cast<int>(hz.size()); ++i)
        if (std::abs(std::log(hz[static_cast<size_t>(i)] / f)) < std::abs(std::log(hz[static_cast<size_t>(best)] / f)))
            best = i;

    return best;
}

// The same mapping EqDisplay uses for its plot.
lindir::GraphMap plotMap(lindir::EqDisplay& display, lindir::LindirEQAudioProcessor& processor)
{
    lindir::GraphMap map;
    auto area = display.getLocalBounds().toFloat().reduced(8.0f);
    map.left = area.getX() + 46.0f;
    map.right = area.getRight() - 14.0f;
    map.top = area.getY() + 14.0f;
    map.bottom = area.getBottom() - 58.0f;
    map.visibleRangeDb = static_cast<float>(processor.getState().getDisplayRangeDb());
    return map;
}

float compositeAt(lindir::LindirEQAudioProcessor& processor, float hz)
{
    lindir::BandTarget bands[lindir::maxBands];

    for (int i = 0; i < lindir::maxBands; ++i)
        bands[i] = processor.getState().bandTarget(i);

    return lindir::compositeCurveDb(bands, lindir::maxBands, 0.0f, hz, rate, processor.getState().getGainScale());
}

// Draws a stroke from 100 Hz to 8 kHz following `curve(hz)`.
template <typename Curve>
std::vector<int> drawStroke(lindir::EqDisplay& display, const lindir::GraphMap& map, Curve&& curve)
{
    bool first = true;

    for (double logHz = std::log(100.0); logHz <= std::log(8000.0); logHz += 0.05)
    {
        const float hz = static_cast<float>(std::exp(logHz));
        const juce::Point<float> point { map.xForHz(hz), map.yForDb(curve(hz)) };

        if (first)
            display.sketchBegin(point);
        else
            display.sketchMove(point);

        first = false;
    }

    return display.sketchEnd();
}

} // namespace

TEST_CASE("A sketch fills the grid between points and a redraw replaces it")
{
    const auto hz = grid();
    lindir::Sketch sketch(hz);
    sketch.begin(100.0f, 3.0f);
    sketch.add(1000.0f, 3.0f); // one fast stroke across a decade

    for (float f : { 150.0f, 300.0f, 700.0f })
    {
        CHECK(sketch.isDrawn(binFor(hz, f)));
        CHECK(sketch.valueAt(binFor(hz, f)) == Catch::Approx(3.0f).margin(1.0e-3));
    }

    CHECK_FALSE(sketch.isDrawn(binFor(hz, 3000.0f)));

    // Back from 1 kHz down to 300 Hz, ending at -2 dB: that span is redrawn
    // along the new line.
    sketch.add(300.0f, -2.0f);
    CHECK(sketch.valueAt(binFor(hz, 300.0f)) == Catch::Approx(-2.0f).margin(0.1f));
    CHECK(sketch.valueAt(binFor(hz, 500.0f)) < 1.0f);
    CHECK(sketch.valueAt(binFor(hz, 150.0f)) == Catch::Approx(3.0f).margin(1.0e-3)); // untouched

    // Outside the drawn span the target is zero; inside it subtracts the EQ.
    lindir::BandTarget bands[lindir::maxBands];
    bands[0].enabled = true;
    bands[0].type = lindir::EqType::bell;
    bands[0].frequencyHz = 150.0f;
    bands[0].gainDb = 4.0f;
    bands[0].q = 1.0f;
    const auto target = sketch.target(bands, lindir::maxBands, rate, 1.0f);
    CHECK(target[static_cast<size_t>(binFor(hz, 5000.0f))] == 0.0f);
    const float existing = lindir::bandMagnitudeDb(bands[0], hz[static_cast<size_t>(binFor(hz, 150.0f))], rate);
    CHECK(target[static_cast<size_t>(binFor(hz, 150.0f))] == Catch::Approx(3.0f - existing).margin(0.05f));
}

TEST_CASE("Sketching on the plot turns the drawn curve into bands")
{
    lindir::LindirEQAudioProcessor processor;
    lindir::EqDisplay display(processor);
    display.setSize(1000, 600);
    display.setSketchMode(true);
    const auto map = plotMap(display, processor);

    // A broad +6 dB hump around 1 kHz with a 2 dB lift above 4 kHz.
    auto curve = [] (float hz) {
        const float octaves = std::log2(hz / 1000.0f);
        return 6.0f * std::exp(-octaves * octaves) + (hz > 4000.0f ? 2.0f : 0.0f);
    };

    int applied = -1;
    display.onSketchApplied = [&applied] (int first) { applied = first; };
    const auto written = drawStroke(display, map, curve);
    REQUIRE_FALSE(written.empty());
    CHECK(written.size() <= static_cast<size_t>(lindir::EqDisplay::sketchBandBudget));
    CHECK(applied == written.front());
    CHECK_FALSE(display.isSketching());

    for (float f : { 300.0f, 1000.0f, 2000.0f })
    {
        INFO("at " << f << " wanted " << curve(f) << " got " << compositeAt(processor, f));
        CHECK(compositeAt(processor, f) == Catch::Approx(curve(f)).margin(1.0f));
    }

    // One undo takes the whole sketch back.
    REQUIRE(processor.getHistory().undo(1.0e7));
    CHECK(compositeAt(processor, 1000.0f) == Catch::Approx(0.0f).margin(0.05f));
}

TEST_CASE("A sketch works on top of existing bands and leaves them in place")
{
    lindir::LindirEQAudioProcessor processor;
    lindir::applyDraft(processor.getState(), 0, lindir::draftAt(500.0f, 5.0f));
    const auto before = processor.getState().bandTarget(0);
    lindir::EqDisplay display(processor);
    display.setSize(1000, 600);
    display.setSketchMode(true);

    // Draw a flat line: the sketch has to cancel the existing boost.
    const auto written = drawStroke(display, plotMap(display, processor), [] (float) { return 0.0f; });
    REQUIRE_FALSE(written.empty());
    CHECK(std::find(written.begin(), written.end(), 0) == written.end());

    const auto after = processor.getState().bandTarget(0);
    CHECK(after.frequencyHz == before.frequencyHz);
    CHECK(after.gainDb == before.gainDb);
    CHECK(std::abs(compositeAt(processor, 500.0f)) < 1.0f);
}

TEST_CASE("Sketch mode changes the plot hint and can be cancelled")
{
    lindir::LindirEQAudioProcessor processor;
    lindir::EqDisplay display(processor);
    display.setSize(1000, 600);
    display.setSketchMode(true);
    const auto map = plotMap(display, processor);
    display.sketchBegin({ map.xForHz(200.0f), map.yForDb(3.0f) });
    display.sketchMove({ map.xForHz(2000.0f), map.yForDb(3.0f) });
    CHECK(display.isSketching());
    display.setSketchMode(false);
    CHECK_FALSE(display.isSketching());
    CHECK(display.sketchEnd().empty());
    CHECK(compositeAt(processor, 1000.0f) == Catch::Approx(0.0f).margin(1.0e-3));
}
