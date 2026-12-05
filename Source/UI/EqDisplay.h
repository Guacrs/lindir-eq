// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "GraphGeometry.h"
#include "PluginProcessor.h"
#include "Sketch.h"
#include "State/InstanceRegistry.h"

#include <array>
#include <functional>

namespace lindir
{

class EqDisplay : public juce::Component,
                  public juce::TooltipClient
{
public:
    explicit EqDisplay(LindirEQAudioProcessor&);

    void setSpectrum(const float* preDecibels,
                     const float* postDecibels,
                     const float* sidechainDecibels,
                     bool showSidechain,
                     AnalyzerMode mode,
                     double sampleRate);
    juce::Rectangle<float> getPlotBounds() const;
    int getSelectedBand() const noexcept { return selectedBand; }
    void setSelectedBand(int index);
    int groupCount() const noexcept;
    void copySelection();
    void pasteClipboard();
    void deleteSelection();
    void setGroupPlacement(int placementIndex);

    std::function<void(int)> onSelectionChanged;

    // Collision shading: where this track (after the EQ, or before it when
    // only pre is shown) and the sidechain are both loud. Kept in the
    // session tree as showCollisions, on by default. Only drawn while the
    // sidechain trace is.
    static inline const juce::Identifier collisionProperty { "showCollisions" };
    bool collisionsEnabled() const;
    bool collisionsShowing() const noexcept { return collisionsLive; }
    float collisionAt(int bin) const noexcept;

    // EQ Sketch: while on, a drag on the plot draws the curve you want. On
    // release the difference from the current curve is fitted with bands in
    // empty slots, as one undo step.
    static constexpr int sketchBandBudget = 8;
    void setSketchMode(bool on);
    bool isSketchMode() const noexcept { return sketchMode; }
    bool isSketching() const noexcept { return sketch != nullptr && sketch->isActive(); }
    std::function<void(int firstBand)> onSketchApplied;

    // Curves of other Lindir instances drawn over the plot, dashed, in the
    // track's colour, with the track name.
    void setOverlays(const std::vector<InstanceRegistry::Picture>& pictures);
    int overlayCount() const noexcept { return static_cast<int>(overlays.size()); }
    float overlayDbAt(int overlay, int bin) const noexcept;

    // Sketch input in plot coordinates. The mouse handlers call these; tests
    // call them directly.
    void sketchBegin(juce::Point<float> position);
    void sketchMove(juce::Point<float> position);
    std::vector<int> sketchEnd();

    bool keyPressed(const juce::KeyPress&) override;

    void paint(juce::Graphics&) override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

    // Context hint for what is under the pointer.
    juce::String getTooltip() override;
    juce::String hintAt(juce::Point<float> position);

private:
    GraphMap mapFor(juce::Rectangle<float> bounds) const;
    void rebuildMarkers();
    void rebuildCurves();
    void selectBand(int index);
    void beginEdit(juce::RangedAudioParameter*);
    void endEdits();
    void setBandFrequency(int index, float hz, bool allowSnap);
    void setBandGain(int index, float db);
    void setBandQ(int index, float q);
    void setBandRange(int index, float rangeDb);
    void rebuildLiveCurves();
    void showBandMenu(int index, juce::Point<int> screenPosition);
    void applyMenuResult(int index, int result);
    void paintNode(juce::Graphics& g, int index, bool selected) const;
    void paintRangeHandle(juce::Graphics& g, int index) const;
    void paintPiano(juce::Graphics& g, const GraphMap& map) const;
    void paintCollisions(juce::Graphics& g, const GraphMap& map) const;
    void paintSketch(juce::Graphics& g, const GraphMap& map) const;
    void paintOverlays(juce::Graphics& g, const GraphMap& map) const;
    void updateCollisions();
    int pianoNoteAt(const GraphMap& map, float x, float y) const;
    bool closeToSpectrum(const GraphMap& map, float x, float y, const float*& trace) const;
    void showValueEditor(int index);
    void commitValueEditor();
    void hideValueEditor();
    void clearGroup() noexcept;
    bool isGrouped(int index) const noexcept;

    LindirEQAudioProcessor& processor;
    const float* preDecibels = nullptr;
    const float* postDecibels = nullptr;
    const float* sidechainDecibels = nullptr;
    bool showSidechainTrace = false;
    bool collisionsLive = false;
    bool sketchMode = false;
    std::unique_ptr<Sketch> sketch;

    struct Overlay
    {
        juce::String name;
        juce::Colour colour;
        std::array<float, SpectrumTap::displayBins> curveDb {};
    };

    std::vector<Overlay> overlays;
    std::array<float, SpectrumTap::displayBins> collisionNow {};
    std::array<float, SpectrumTap::displayBins> collisionShown {};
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
    juce::Path rangeFills[maxBands];
    juce::Path livePaths[maxBands];
    float liveAdded[maxBands] {};
    int liveEpoch[maxBands] {};
    int curveEpoch = 0;

    int selectedBand = -1;
    int hoverBand = -1;
    NodeMarker rangeHandles[maxBands];
    bool inGroup[maxBands] {};
    float groupHz[maxBands] {};
    float groupDb[maxBands] {};
    float groupQ[maxBands] {};
    bool dragging = false;
    bool rangeDrag = false;
    bool pressedEmpty = false;
    bool qDrag = false;
    int rangeBand = -1;
    float pressX = 0.0f;
    float pressY = 0.0f;
    float dragStartHz = 1000.0f;
    float dragStartDb = 0.0f;
    float dragStartQ = 1.0f;
    float dragStartRange = 0.0f;
    float dragStartPointerDb = 0.0f;
    float cachedGainScale = 1.0f;
    float cachedRange = 30.0f;
    juce::RangedAudioParameter* edits[maxBands * 2] {};
    int editCount = 0;

    juce::TextEditor freqEntry;
    juce::TextEditor gainEntry;
    juce::TextEditor qEntry;
    int valueEditorBand = -1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(EqDisplay)
};

} // namespace lindir
