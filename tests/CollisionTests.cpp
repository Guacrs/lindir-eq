// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#include "PluginProcessor.h"
#include "UI/Collision.h"
#include "UI/EqDisplay.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cmath>

namespace
{

constexpr int bins = lindir::SpectrumTap::displayBins;
using Spectrum = std::array<float, bins>;

float hzAt(int index)
{
    return static_cast<float>(10.0 * std::pow(3000.0, static_cast<double>(index) / (bins - 1)));
}

int binFor(float hz)
{
    int best = 0;

    for (int i = 0; i < bins; ++i)
        if (std::abs(std::log(hzAt(i) / hz)) < std::abs(std::log(hzAt(best) / hz)))
            best = i;

    return best;
}

// A spectrum with a bump of `peakDb` around `hz` (one octave wide) on a low floor.
Spectrum bump(float hz, float peakDb, float floorDb = -85.0f)
{
    Spectrum s {};

    for (int i = 0; i < bins; ++i)
    {
        const float octaves = std::abs(std::log2(hzAt(i) / hz));
        s[static_cast<size_t>(i)] = octaves < 0.5f ? peakDb : floorDb;
    }

    return s;
}

Spectrum combine(const Spectrum& a, const Spectrum& b)
{
    Spectrum s {};

    for (size_t i = 0; i < s.size(); ++i)
        s[i] = std::max(a[i], b[i]);

    return s;
}

} // namespace

TEST_CASE("Collision strength is high only where both signals are loud")
{
    // This track: loud at 200 Hz and 3 kHz. Sidechain: loud at 200 Hz and 8 kHz.
    const auto mine = combine(bump(200.0f, -12.0f), bump(3000.0f, -14.0f));
    const auto other = combine(bump(200.0f, -10.0f), bump(8000.0f, -10.0f));
    Spectrum out {};
    lindir::collision::strength(mine.data(), other.data(), bins, out.data());

    CHECK(out[static_cast<size_t>(binFor(200.0f))] > 0.9f);
    CHECK(out[static_cast<size_t>(binFor(3000.0f))] < 0.05f);  // only this track
    CHECK(out[static_cast<size_t>(binFor(8000.0f))] < 0.05f);  // only the sidechain
    CHECK(out[static_cast<size_t>(binFor(50.0f))] < 0.05f);    // neither
}

TEST_CASE("A quiet sidechain still shows where it competes")
{
    // The sidechain peaks 40 dB below this track; loudness is relative.
    const auto mine = bump(1000.0f, -6.0f);
    const auto other = bump(1000.0f, -46.0f, -110.0f);
    Spectrum out {};
    lindir::collision::strength(mine.data(), other.data(), bins, out.data());
    CHECK(out[static_cast<size_t>(binFor(1000.0f))] > 0.9f);
}

TEST_CASE("The plot shades collisions while the sidechain trace is shown")
{
    lindir::LindirEQAudioProcessor processor;
    lindir::EqDisplay display(processor);
    display.setSize(1000, 600);
    const auto mine = bump(300.0f, -12.0f);
    const auto other = bump(300.0f, -12.0f);
    const int at = binFor(300.0f);

    // Sidechain trace hidden: nothing.
    display.setSpectrum(mine.data(), mine.data(), other.data(), false, lindir::AnalyzerMode::both, 48000.0);
    CHECK_FALSE(display.collisionsShowing());
    CHECK(display.collisionAt(at) == 0.0f);

    for (int frame = 0; frame < 10; ++frame)
        display.setSpectrum(mine.data(), mine.data(), other.data(), true, lindir::AnalyzerMode::both, 48000.0);

    CHECK(display.collisionsShowing());
    CHECK(display.collisionAt(at) > 0.9f);
    CHECK(display.collisionAt(binFor(5000.0f)) < 0.05f);

    // The hit fades rather than vanishing when the overlap stops.
    const auto apart = bump(4000.0f, -12.0f);
    display.setSpectrum(apart.data(), apart.data(), other.data(), true, lindir::AnalyzerMode::both, 48000.0);
    CHECK(display.collisionAt(at) > 0.5f);

    // Turned off in the View menu: nothing, and it stays off with the session.
    processor.getState().apvts.state.setProperty(lindir::EqDisplay::collisionProperty, false, nullptr);
    display.setSpectrum(mine.data(), mine.data(), other.data(), true, lindir::AnalyzerMode::both, 48000.0);
    CHECK_FALSE(display.collisionsShowing());
    CHECK(display.collisionAt(at) == 0.0f);

    juce::MemoryBlock block;
    processor.getStateInformation(block);
    lindir::LindirEQAudioProcessor restored;
    restored.setStateInformation(block.getData(), static_cast<int>(block.getSize()));
    lindir::EqDisplay reopened(restored);
    CHECK_FALSE(reopened.collisionsEnabled());

    // Painting with collisions on must not trip over anything.
    processor.getState().apvts.state.setProperty(lindir::EqDisplay::collisionProperty, true, nullptr);
    display.setSpectrum(mine.data(), mine.data(), other.data(), true, lindir::AnalyzerMode::both, 48000.0);
    juce::Image image(juce::Image::ARGB, 1000, 600, true);
    juce::Graphics g(image);
    display.paintEntireComponent(g, false);
    CHECK(image.isValid());
}
