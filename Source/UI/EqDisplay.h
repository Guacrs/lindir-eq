// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "GraphGeometry.h"
#include "PluginProcessor.h"

#include <functional>

namespace lindir
{

class EqDisplay : public juce::Component
{
public:
    explicit EqDisplay(LindirEQAudioProcessor&);

    void setSpectrum(const float* preDecibels, const float* postDecibels, AnalyzerMode mode, double sampleRate);
    juce::Rectangle<float> getPlotBounds() const;
    int getSelectedBand() const noexcept { return selectedBand; }
    void setSelectedBand(int index);

    std::function<void(int)> onSelectionChanged;

    void paint(juce::Graphics&) override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    GraphMap mapFor(juce::Rectangle<float> bounds) const;
    void rebuildMarkers();
    void rebuildCurves();
    void selectBand(int index);
    void beginEdit(juce::RangedAudioParameter*);
    void endEdits();
    void setBandFrequency(int index, float hz);
    void setBandGain(int index, float db);
    void setBandQ(int index, float q);
    void showBandMenu(int index, juce::Point<int> screenPosition);
    void applyMenuResult(int index, int result);
    void paintNode(juce::Graphics& g, int index, bool selected) const;

    LindirEQAudioProcessor& processor;
    const float* preDecibels = nullptr;
    const float* postDecibels = nullptr;
    AnalyzerMode analyzerMode = AnalyzerMode::both;
    double spectrumRate = 48000.0;

    NodeMarker markers[maxBands];
    BandTarget cachedTargets[maxBands] {};
    float cachedOutputDb = 0.0f;
    double cachedRate = 0.0;
    juce::Rectangle<float> cachedPlot;
    bool curvesValid = false;
    juce::Path compositePath;
    juce::Path bandPaths[maxBands];

    int selectedBand = -1;
    int hoverBand = -1;
    bool dragging = false;
    bool pressedEmpty = false;
    bool qDrag = false;
    float pressX = 0.0f;
    float pressY = 0.0f;
    float dragStartHz = 1000.0f;
    float dragStartDb = 0.0f;
    float dragStartQ = 1.0f;
    juce::RangedAudioParameter* edits[4] {};
    int editCount = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(EqDisplay)
};

} // namespace lindir
