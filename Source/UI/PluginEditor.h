// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "PluginProcessor.h"

namespace lindir
{

class PluginEditor : public juce::AudioProcessorEditor
{
public:
    static constexpr int editorWidth = 680;
    static constexpr int editorHeight = 480;

    explicit PluginEditor(LindirEQAudioProcessor&);
    ~PluginEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    void showBand(int index);

    LindirEQAudioProcessor& processor;
    std::unique_ptr<juce::LookAndFeel_V4> lookAndFeel;

    juce::Label titleLabel;
    juce::Label bandLabel;
    juce::ComboBox bandBox;
    juce::TextButton enabledButton;
    juce::ComboBox typeBox;
    juce::ComboBox slopeBox;

    juce::Label frequencyLabel;
    juce::Label gainLabel;
    juce::Label qLabel;
    juce::Label outputLabel;
    juce::Slider frequencySlider;
    juce::Slider bandGainSlider;
    juce::Slider qSlider;
    juce::Slider gainSlider;
    juce::TextButton bypassButton;

    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> enabledAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> typeAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> slopeAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> frequencyAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> bandGainAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> qAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> gainAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> bypassAttachment;

    int selectedBand = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PluginEditor)
};

} // namespace lindir
