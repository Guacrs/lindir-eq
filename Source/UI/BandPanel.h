// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "PluginProcessor.h"

#include <functional>

namespace lindir
{

class BandPanel : public juce::Component
{
public:
    explicit BandPanel(LindirEQAudioProcessor&);

    void setBand(int index);
    void setGroupCount(int count);
    int getBand() const noexcept { return band; }
    void refreshFromParameters();

    std::function<void()> onDeleted;
    std::function<void(int)> onPlacementChanged;

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    void clearAttachments();
    void bind(int index);

    LindirEQAudioProcessor& processor;
    int band = -1;
    int groupExtra = 0;
    bool ignorePlacementChange = false;
    juce::Rectangle<int> dynamicsWell;

    juce::Label title;
    juce::Label frequencyLabel;
    juce::Label gainLabel;
    juce::Label qLabel;
    juce::Label thresholdLabel;
    juce::Label rangeLabel;
    juce::Label attackLabel;
    juce::Label releaseLabel;
    juce::Label triggerLabel;
    juce::ComboBox typeBox;
    juce::ComboBox slopeBox;
    juce::ComboBox placementBox;
    juce::ComboBox routeBox;
    juce::ComboBox triggerBox;
    juce::Slider frequencySlider;
    juce::Slider gainSlider;
    juce::Slider qSlider;
    juce::Slider thresholdSlider;
    juce::Slider rangeSlider;
    juce::Slider attackSlider;
    juce::Slider releaseSlider;
    juce::TextButton dynamicButton;
    juce::TextButton spectralButton;
    juce::TextButton bypassButton;
    juce::TextButton soloButton;
    juce::TextButton deleteButton;

    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> typeAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> slopeAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> placementAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> routeAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> triggerAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> frequencyAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> gainAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> qAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> thresholdAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> rangeAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attackAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> releaseAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> dynamicAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> spectralAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> soloAttachment;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(BandPanel)
};

} // namespace lindir
