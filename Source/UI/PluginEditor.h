// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "BandPanel.h"
#include "EqDisplay.h"
#include "MatchPanel.h"

#include <set>
#include "OutputMeter.h"

namespace lindir
{

class PluginEditor : public juce::AudioProcessorEditor,
                     private juce::Timer,
                     private juce::AudioProcessorValueTreeState::Listener
{
public:
    static constexpr int editorWidth = 1240;
    static constexpr int editorHeight = 760;
    static constexpr int minimumWidth = 1000;
    static constexpr int minimumHeight = 540;
    static constexpr int maximumWidth = 2200;
    static constexpr int maximumHeight = 1400;
    static constexpr int smallWidth = 1040;
    static constexpr int smallHeight = 600;
    static constexpr int largeWidth = 1600;
    static constexpr int largeHeight = 960;

    explicit PluginEditor(LindirEQAudioProcessor&);
    ~PluginEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress&) override;
    void applySavedSize();
    void selectBand(int index);
    bool undo();
    bool redo();
    void toggleCompare();
    void copyCompare();

    // Hover hints. Kept in the session tree as showHints, on by default.
    bool hintsEnabled() const;
    void setHintsEnabled(bool enabled);
    bool hasTooltipWindow() const noexcept { return tooltips != nullptr; }

    // Other Lindir instances: overlay their curves, or borrow a spectrum as
    // the EQ match reference.
    void setOverlayShown(int instanceId, bool shown);
    bool isOverlayShown(int instanceId) const { return overlayIds.count(instanceId) > 0; }
    bool useInstanceAsReference(int instanceId);
    void refreshOverlays();

    void showMatch(bool show);
    bool isMatchShowing() const noexcept { return matchPanel != nullptr && matchPanel->isVisible(); }

private:
    class LookAndFeel;
    class Content;
    class HistoryButton;
    class ActivityListener;

    void paintContent(juce::Graphics&);
    void layoutContent(int width, int height);
    void timerCallback() override;
    void refreshHistoryButtons();
    void feedMatch(bool sidechainConnected);
    void refreshCompareButtons();
    void showViewMenu();
    void showPresetMenu();
    void showTracksMenu();
    void askPresetName();
    void refreshPresetButton();
    void setChoice(const char* parameterID, int index);
    void setToggle(const char* parameterID, bool on);
    void afterHistoryMove();
    void parameterChanged(const juce::String& parameterID, float newValue) override;
    int firstPlacedBand() const;
    void setBaseSize(int width, int height);
    void updateResizeLimits();
    float currentScale() const noexcept;

    LindirEQAudioProcessor& processor;
    std::unique_ptr<LookAndFeel> lookAndFeel;
    bool updatingSolo = false;
    bool persistSize = false;
    bool applyingSize = false;

    std::unique_ptr<Content> content;
    std::unique_ptr<ActivityListener> activity;
    std::unique_ptr<juce::TooltipWindow> tooltips;
    std::unique_ptr<HistoryButton> undoButton;
    std::unique_ptr<HistoryButton> redoButton;
    EqDisplay display;
    BandPanel panel;
    OutputMeter meter;
    juce::ComboBox analyzerBox;
    juce::TextButton sidechainButton;
    juce::TextButton viewButton;
    juce::TextButton phaseButton;
    juce::ComboBox modeBox;
    juce::ComboBox qualityBox;
    juce::TextButton presetButton;
    juce::TextButton matchButton;
    juce::ComboBox characterBox;
    juce::TextButton sketchButton;
    juce::TextButton tracksButton;
    std::set<int> overlayIds;
    int overlayTick = 0;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> characterAttachment;
    std::unique_ptr<MatchPanel> matchPanel;
    int lastAnalysis = -1;
    int matchRefreshTick = 0;
    juce::TextButton compareButton;
    juce::TextButton compareCopyButton;
    juce::Slider gainScaleSlider;
    juce::Label gainScaleLabel;
    juce::Slider outputSlider;
    juce::Label outputLabel;
    juce::TextButton bypassButton;

    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> analyzerAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> sidechainAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> phaseAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> modeAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> qualityAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> gainScaleAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> outputAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> bypassAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> autoGainAttachment;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PluginEditor)
};

} // namespace lindir
