// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "PluginProcessor.h"

namespace lindir
{

class PluginEditor : public juce::AudioProcessorEditor
{
public:
    explicit PluginEditor(LindirEQAudioProcessor&);
    ~PluginEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    LindirEQAudioProcessor& processor;
    std::unique_ptr<juce::LookAndFeel_V4> lookAndFeel;

    juce::Label titleLabel;
    juce::Label outputLabel;
    juce::Slider gainSlider;
    juce::TextButton bypassButton;

    juce::AudioProcessorValueTreeState::SliderAttachment gainAttachment;
    juce::AudioProcessorValueTreeState::ButtonAttachment bypassAttachment;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PluginEditor)
};

} // namespace lindir
