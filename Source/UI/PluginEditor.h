// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "BandPanel.h"
#include "EqDisplay.h"

namespace lindir
{

class PluginEditor : public juce::AudioProcessorEditor,
                     private juce::Timer,
                     private juce::AudioProcessorValueTreeState::Listener
{
public:
    static constexpr int editorWidth = 1240;
    static constexpr int editorHeight = 760;
    static constexpr int minimumWidth = 880;
    static constexpr int minimumHeight = 540;
    static constexpr int maximumWidth = 2200;
    static constexpr int maximumHeight = 1400;
    static constexpr int smallWidth = 980;
    static constexpr int smallHeight = 600;
    static constexpr int largeWidth = 1600;
    static constexpr int largeHeight = 960;

    explicit PluginEditor(LindirEQAudioProcessor&);
    ~PluginEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;
    void applySavedSize();

private:
    class LookAndFeel;

    void timerCallback() override;
    void parameterChanged(const juce::String& parameterID, float newValue) override;
    void selectBand(int index);
    int firstPlacedBand() const;

    LindirEQAudioProcessor& processor;
    std::unique_ptr<LookAndFeel> lookAndFeel;
    bool updatingSolo = false;
    bool persistSize = false;

    EqDisplay display;
    BandPanel panel;
    juce::ComboBox analyzerBox;
    juce::TextButton smallButton;
    juce::TextButton mediumButton;
    juce::TextButton largeButton;
    juce::Slider outputSlider;
    juce::Label outputLabel;
    juce::TextButton bypassButton;

    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> analyzerAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> outputAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> bypassAttachment;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PluginEditor)
};

} // namespace lindir
