// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "PluginProcessor.h"

#include <functional>

namespace lindir
{

// Floating panel for EQ match. Listen averages this track and the
// reference, the graph shows both and the curve that would be applied, and
// Apply writes that curve as ordinary bands.
class MatchPanel : public juce::Component
{
public:
    explicit MatchPanel(LindirEQAudioProcessor&);

    // Called by the editor after each analyzer update.
    void refresh();

    std::function<void()> onClose;
    std::function<void(int firstBand)> onApplied;

    void paint(juce::Graphics&) override;
    void resized() override;

    // For tests.
    juce::Button& listenButton() noexcept { return listen; }
    juce::Button& applyButton() noexcept { return applyNow; }

private:
    void showSnapshotMenu();
    void askSnapshotName();
    void applyMatch();
    void drawCurves(juce::Graphics&, juce::Rectangle<float>) const;

    LindirEQAudioProcessor& processor;
    juce::Label title;
    juce::TextButton close;
    juce::ComboBox sourceBox;
    juce::TextButton snapshotButton;
    juce::TextButton listen;
    juce::TextButton clearButton;
    juce::Label status;
    juce::Label amountLabel;
    juce::Slider amountSlider;
    juce::Label bandsLabel;
    juce::Slider bandsSlider;
    juce::TextButton applyNow;
    juce::Rectangle<int> graphArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MatchPanel)
};

} // namespace lindir
