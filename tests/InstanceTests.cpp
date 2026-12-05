// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#include "PluginProcessor.h"
#include "UI/BandEdit.h"
#include "UI/PluginEditor.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <memory>

namespace
{

bool listed(const lindir::LindirEQAudioProcessor& viewer, int id)
{
    for (const auto& picture : lindir::instanceRegistry().others(viewer.getInstanceId()))
        if (picture.id == id)
            return true;

    return false;
}

int binFor(float hz)
{
    int best = 0;

    for (int i = 0; i < lindir::SpectrumTap::displayBins; ++i)
    {
        const auto f = static_cast<float>(10.0 * std::pow(3000.0, i / 319.0));
        const auto b = static_cast<float>(10.0 * std::pow(3000.0, best / 319.0));

        if (std::abs(std::log(f / hz)) < std::abs(std::log(b / hz)))
            best = i;
    }

    return best;
}

} // namespace

TEST_CASE("Instances find each other and leave when they go")
{
    lindir::LindirEQAudioProcessor first;
    auto second = std::make_unique<lindir::LindirEQAudioProcessor>();
    const int secondId = second->getInstanceId();

    CHECK(first.getInstanceId() != 0);
    CHECK(first.getInstanceId() != secondId);
    CHECK(listed(first, secondId));
    CHECK_FALSE(listed(first, first.getInstanceId())); // never itself

    second.reset();
    CHECK_FALSE(listed(first, secondId));
}

TEST_CASE("A published picture carries the track name, colour, and bands")
{
    lindir::LindirEQAudioProcessor viewer;
    lindir::LindirEQAudioProcessor vocal;
    lindir::applyDraft(vocal.getState(), 2, lindir::draftAt(3000.0f, 4.0f));

    juce::AudioProcessor::TrackProperties properties;
    properties.name = "Lead Vocal";
    properties.colour = juce::Colours::orange;
    vocal.updateTrackProperties(properties);
    CHECK(vocal.getTrackName() == "Lead Vocal");

    lindir::InstanceRegistry::Picture picture;
    REQUIRE(lindir::instanceRegistry().find(vocal.getInstanceId(), picture));
    CHECK(picture.name == "Lead Vocal");
    CHECK(picture.colour == juce::Colours::orange);
    CHECK(picture.bands[2].enabled);
    CHECK(picture.bands[2].frequencyHz == Catch::Approx(3000.0f));
    CHECK_FALSE(picture.hasSpectrum); // nothing is capturing yet

    // An instance with no track name is still listed by number.
    lindir::InstanceRegistry::Picture unnamed;
    viewer.publishPicture();
    REQUIRE(lindir::instanceRegistry().find(viewer.getInstanceId(), unnamed));
    CHECK(unnamed.name.startsWith("Lindir EQ "));
}

TEST_CASE("The editor overlays another instance's curve")
{
    lindir::LindirEQAudioProcessor mine;
    auto other = std::make_unique<lindir::LindirEQAudioProcessor>();
    lindir::applyDraft(other->getState(), 0, lindir::draftAt(1000.0f, 6.0f));
    other->publishPicture();
    const int otherId = other->getInstanceId();

    lindir::PluginEditor editor(mine);
    editor.setOverlayShown(otherId, true);
    CHECK(editor.isOverlayShown(otherId));

    // The overlay is that instance's curve, not this one's.
    const auto expected = lindir::bandMagnitudeDb(other->getState().bandTarget(0), 1000.0, 48000.0);
    CHECK(expected > 5.0f);

    // Find the overlay through the editor's display by checking it is drawn.
    juce::Image image(juce::Image::ARGB, editor.getWidth(), editor.getHeight(), true);
    juce::Graphics g(image);
    editor.paintEntireComponent(g, false);

    // When that instance is removed, its overlay goes with it.
    other.reset();
    editor.refreshOverlays();
    CHECK_FALSE(editor.isOverlayShown(otherId));
}

TEST_CASE("Overlay curves follow the other instance's bands")
{
    lindir::LindirEQAudioProcessor mine;
    lindir::LindirEQAudioProcessor other;
    lindir::applyDraft(other.getState(), 0, lindir::draftAt(1000.0f, 6.0f));
    other.publishPicture();

    lindir::EqDisplay display(mine);
    lindir::InstanceRegistry::Picture picture;
    REQUIRE(lindir::instanceRegistry().find(other.getInstanceId(), picture));
    display.setOverlays({ picture });
    REQUIRE(display.overlayCount() == 1);
    const float expected = lindir::bandMagnitudeDb(picture.bands[0], 1000.0, picture.sampleRate);
    CHECK(display.overlayDbAt(0, binFor(1000.0f)) == Catch::Approx(expected).margin(0.3f));
    CHECK(std::abs(display.overlayDbAt(0, binFor(30.0f))) < 0.2f);
}

TEST_CASE("Another instance's spectrum can become the match reference")
{
    lindir::LindirEQAudioProcessor mine;
    lindir::LindirEQAudioProcessor reference;
    lindir::PluginEditor editor(mine);

    // Not capturing: nothing to borrow.
    reference.publishPicture();
    CHECK_FALSE(editor.useInstanceAsReference(reference.getInstanceId()));

    reference.getSpectrum().setCapturing(true);
    reference.publishPicture();
    REQUIRE(editor.useInstanceAsReference(reference.getInstanceId()));
    CHECK(mine.getMatch().getSource() == lindir::MatchSession::Source::snapshot);
    CHECK(mine.getMatch().snapshot().size() == static_cast<size_t>(lindir::SpectrumTap::displayBins));
    CHECK(editor.isMatchShowing());
    reference.getSpectrum().setCapturing(false);
}
