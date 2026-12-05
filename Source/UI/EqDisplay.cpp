// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#include "EqDisplay.h"

#include "Collision.h"
#include "State/BandWriter.h"
#include "HelpHints.h"

#include "BandClipboard.h"
#include "BandEdit.h"
#include "DSP/ResponseCurve.h"
#include "DynamicDisplay.h"
#include "NoteGrid.h"
#include "SpectrumGrab.h"
#include "UiPalette.h"

#include <algorithm>
#include <cmath>

namespace lindir
{
namespace
{
juce::String hertzText(float hz)
{
    if (hz >= 1000.0f)
        return juce::String(hz / 1000.0f, hz >= 10000.0f ? 1 : 2) + " kHz";

    return juce::String(juce::roundToInt(hz)) + " Hz";
}

juce::String signedDb(float db)
{
    const juce::String digits(db, 1);
    return db >= 0.0f ? "+" + digits : digits;
}

bool sameBand(const BandTarget& left, const BandTarget& right) noexcept
{
    return left.enabled == right.enabled
        && left.solo == right.solo
        && left.type == right.type
        && left.slopeIndex == right.slopeIndex
        && std::abs(left.frequencyHz - right.frequencyHz) < 0.05f
        && std::abs(left.gainDb - right.gainDb) < 0.02f
        && std::abs(left.q - right.q) < 0.002f
        && left.dynamic.enabled == right.dynamic.enabled
        && std::abs(left.dynamic.rangeDb - right.dynamic.rangeDb) < 0.02f;
}

constexpr int curvePoints = 200;

float curveHz(int point) noexcept
{
    const float norm = static_cast<float>(point) / static_cast<float>(curvePoints - 1);
    return static_cast<float>(GraphMap::minimumHz
                             * std::pow(static_cast<double>(GraphMap::maximumHz) / GraphMap::minimumHz,
                                        static_cast<double>(norm)));
}

void appendMagnitude(juce::Path& path, const DesignedBand& designed, const GraphMap& map, double rate)
{
    for (int point = 0; point < curvePoints; ++point)
    {
        const float hz = curveHz(point);
        const float x = map.xForHz(hz);
        const float y = map.yForDb(designedMagnitudeDb(designed, static_cast<double>(hz), rate));

        if (point == 0)
            path.startNewSubPath(x, y);
        else
            path.lineTo(x, y);
    }
}

void fillBetween(juce::Path& path, const DesignedBand& resting, const DesignedBand& limit, const GraphMap& map, double rate)
{
    float x[curvePoints];
    float yResting[curvePoints];
    float yLimit[curvePoints];

    for (int point = 0; point < curvePoints; ++point)
    {
        const float hz = curveHz(point);
        x[point] = map.xForHz(hz);
        yResting[point] = map.yForDb(designedMagnitudeDb(resting, static_cast<double>(hz), rate));
        yLimit[point] = map.yForDb(designedMagnitudeDb(limit, static_cast<double>(hz), rate));
    }

    path.startNewSubPath(x[0], yResting[0]);

    for (int point = 1; point < curvePoints; ++point)
        path.lineTo(x[point], yResting[point]);

    for (int point = curvePoints - 1; point >= 0; --point)
        path.lineTo(x[point], yLimit[point]);

    path.closeSubPath();
}

juce::AudioParameterFloat* floatParam(PluginState& state, int index, const char* field)
{
    return dynamic_cast<juce::AudioParameterFloat*>(state.apvts.getParameter(ParameterIDs::bandId(index, field)));
}
} // namespace

EqDisplay::EqDisplay(LindirEQAudioProcessor& processorIn)
    : processor(processorIn)
{
    setOpaque(true);
    setRepaintsOnMouseActivity(true);
    setWantsKeyboardFocus(true);

    auto styleEntry = [] (juce::TextEditor& editor)
    {
        editor.setColour(juce::TextEditor::backgroundColourId, palette::card);
        editor.setColour(juce::TextEditor::textColourId, palette::ivory);
        editor.setColour(juce::TextEditor::outlineColourId, palette::copper);
        editor.setColour(juce::TextEditor::focusedOutlineColourId, palette::copper);
        editor.setJustification(juce::Justification::centredLeft);
        editor.setVisible(false);
    };

    styleEntry(freqEntry);
    styleEntry(gainEntry);
    styleEntry(qEntry);
    addChildComponent(freqEntry);
    addChildComponent(gainEntry);
    addChildComponent(qEntry);

    auto commit = [this]
    {
        commitValueEditor();
    };
    auto cancel = [this]
    {
        hideValueEditor();
    };

    freqEntry.onReturnKey = commit;
    gainEntry.onReturnKey = commit;
    qEntry.onReturnKey = commit;
    freqEntry.onEscapeKey = cancel;
    gainEntry.onEscapeKey = cancel;
    qEntry.onEscapeKey = cancel;

    for (int& epoch : liveEpoch)
        epoch = -1;
}

void EqDisplay::setSpectrum(const float* newPre,
                            const float* newPost,
                            const float* newSidechain,
                            bool showSidechain,
                            AnalyzerMode mode,
                            double sampleRate)
{
    preDecibels = newPre;
    sidechainDecibels = newSidechain;
    showSidechainTrace = showSidechain;
    postDecibels = newPost;
    analyzerMode = mode;
    spectrumRate = sampleRate > 1000.0 ? sampleRate : 48000.0;
    updateCollisions();
}

bool EqDisplay::collisionsEnabled() const
{
    return static_cast<bool>(processor.getState().apvts.state.getProperty(collisionProperty, true));
}

float EqDisplay::collisionAt(int bin) const noexcept
{
    if (bin < 0 || bin >= SpectrumTap::displayBins)
        return 0.0f;

    return collisionShown[static_cast<size_t>(bin)];
}

void EqDisplay::updateCollisions()
{
    const float* mine = analyzerMode == AnalyzerMode::pre ? preDecibels : postDecibels;
    collisionsLive = showSidechainTrace && collisionsEnabled() && analyzerMode != AnalyzerMode::off
                  && mine != nullptr && sidechainDecibels != nullptr;

    if (! collisionsLive)
    {
        collisionShown.fill(0.0f);
        return;
    }

    collision::strength(mine, sidechainDecibels, SpectrumTap::displayBins, collisionNow.data());

    // Rise quickly, fall slowly, so a hit stays visible long enough to read.
    for (size_t i = 0; i < collisionShown.size(); ++i)
    {
        const float target = collisionNow[i];
        const float coefficient = target > collisionShown[i] ? 0.5f : 0.08f;
        collisionShown[i] += (target - collisionShown[i]) * coefficient;
    }
}

namespace
{
float gridHz(int bin) noexcept
{
    return static_cast<float>(10.0 * std::pow(3000.0, static_cast<double>(bin) / (SpectrumTap::displayBins - 1)));
}
} // namespace

void EqDisplay::setOverlays(const std::vector<InstanceRegistry::Picture>& pictures)
{
    overlays.clear();

    for (const auto& picture : pictures)
    {
        Overlay overlay;
        overlay.name = picture.name;
        overlay.colour = picture.colour.isTransparent() ? palette::sidechainTrace : picture.colour;
        overlay.curveDb.fill(0.0f);
        const double rate = picture.sampleRate;
        const int solo = firstSoloBand(picture.bands.data(), maxBands);

        for (int index = 0; index < maxBands; ++index)
        {
            const auto& band = picture.bands[static_cast<size_t>(index)];

            if (! band.enabled || (solo >= 0 && index != solo))
                continue;

            const DesignedBand designed = designBand(band.type, band.frequencyHz, scaledGainDb(band.gainDb, picture.gainScale),
                                                     band.q, band.slopeIndex, rate);

            for (int bin = 0; bin < SpectrumTap::displayBins; ++bin)
                overlay.curveDb[static_cast<size_t>(bin)] += designedMagnitudeDb(designed, gridHz(bin), rate);
        }

        overlays.push_back(overlay);
    }

    repaint();
}

float EqDisplay::overlayDbAt(int overlay, int bin) const noexcept
{
    if (overlay < 0 || overlay >= static_cast<int>(overlays.size()) || bin < 0 || bin >= SpectrumTap::displayBins)
        return 0.0f;

    return overlays[static_cast<size_t>(overlay)].curveDb[static_cast<size_t>(bin)];
}

void EqDisplay::paintOverlays(juce::Graphics& g, const GraphMap& map) const
{
    for (const auto& overlay : overlays)
    {
        juce::Path path;
        int loudest = 0;

        for (int bin = 0; bin < SpectrumTap::displayBins; ++bin)
        {
            const float hz = gridHz(bin);

            if (static_cast<double>(hz) > spectrumRate * 0.49)
                break;

            const juce::Point<float> point { map.xForHz(hz), map.yForDb(overlay.curveDb[static_cast<size_t>(bin)]) };

            if (bin == 0)
                path.startNewSubPath(point);
            else
                path.lineTo(point);

            if (std::abs(overlay.curveDb[static_cast<size_t>(bin)]) > std::abs(overlay.curveDb[static_cast<size_t>(loudest)]))
                loudest = bin;
        }

        juce::Path dashed;
        const float dashes[] = { 6.0f, 4.0f };
        juce::PathStrokeType(1.4f).createDashedStroke(dashed, path, dashes, 2);
        g.setColour(overlay.colour.withAlpha(0.85f));
        g.fillPath(dashed);

        const float labelX = map.xForHz(gridHz(loudest));
        const float labelY = map.yForDb(overlay.curveDb[static_cast<size_t>(loudest)]);
        g.setFont(juce::Font(11.0f));
        g.drawText(overlay.name, juce::Rectangle<float>(labelX - 60.0f, labelY - 18.0f, 120.0f, 14.0f), juce::Justification::centred, true);
    }
}

void EqDisplay::setSketchMode(bool on)
{
    sketchMode = on;

    if (! on && sketch != nullptr)
        sketch->cancel();

    setMouseCursor(on ? juce::MouseCursor::CrosshairCursor : juce::MouseCursor::NormalCursor);
    repaint();
}

void EqDisplay::sketchBegin(juce::Point<float> position)
{
    if (sketch == nullptr)
    {
        std::vector<float> hz(static_cast<size_t>(SpectrumTap::displayBins));

        for (int index = 0; index < SpectrumTap::displayBins; ++index)
            hz[static_cast<size_t>(index)] = static_cast<float>(10.0 * std::pow(3000.0, static_cast<double>(index) / (SpectrumTap::displayBins - 1)));

        sketch = std::make_unique<Sketch>(std::move(hz));
    }

    const GraphMap map = mapFor(getLocalBounds().toFloat());
    sketch->begin(map.hzForX(position.x), map.dbForY(position.y));
    repaint();
}

void EqDisplay::sketchMove(juce::Point<float> position)
{
    if (! isSketching())
        return;

    const GraphMap map = mapFor(getLocalBounds().toFloat());
    sketch->add(map.hzForX(position.x), map.dbForY(position.y));
    repaint();
}

std::vector<int> EqDisplay::sketchEnd()
{
    if (! isSketching())
        return {};

    sketch->end();
    BandTarget bands[maxBands];

    for (int index = 0; index < maxBands; ++index)
        bands[index] = processor.getState().bandTarget(index);

    const double rate = processor.getSampleRate() > 1000.0 ? processor.getSampleRate() : 48000.0;
    const float scale = processor.getState().getGainScale();
    auto fitted = sketch->fit(bands, maxBands, rate, scale, sketchBandBudget);

    // The plot shows gains after the gain scale; store them before it.
    if (scale > 0.01f)
        for (auto& band : fitted)
            band.gainDb = juce::jlimit(minimumGainDb, maximumGainDb, band.gainDb / scale);

    const auto written = writeBandsIntoEmptySlots(processor.getState(), processor.getHistory(), fitted);
    sketch->cancel();
    curvesValid = false;
    repaint();

    if (! written.empty() && onSketchApplied)
        onSketchApplied(written.front());

    return written;
}

void EqDisplay::paintSketch(juce::Graphics& g, const GraphMap& map) const
{
    if (! isSketching())
        return;

    const auto& stroke = sketch->stroke();

    if (stroke.size() < 2)
        return;

    juce::Path path;
    path.startNewSubPath(map.xForHz(stroke.front().x), map.yForDb(stroke.front().y));

    for (size_t i = 1; i < stroke.size(); ++i)
        path.lineTo(map.xForHz(stroke[i].x), map.yForDb(stroke[i].y));

    g.setColour(palette::ivory.withAlpha(0.9f));
    g.strokePath(path, juce::PathStrokeType(2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void EqDisplay::paintCollisions(juce::Graphics& g, const GraphMap& map) const
{
    if (! collisionsLive)
        return;

    const float* mine = analyzerMode == AnalyzerMode::pre ? preDecibels : postDecibels;
    const double step = 1.0 / static_cast<double>(SpectrumTap::displayBins - 1);
    auto hzAt = [] (double norm) { return static_cast<float>(10.0 * std::pow(30000.0 / 10.0, norm)); };
    auto yFor = [&map] (float db) {
        const float normalised = std::max(0.0f, std::min(1.0f, (db - (-90.0f)) / 90.0f));
        return map.bottom - normalised * map.height();
    };

    for (int index = 0; index < SpectrumTap::displayBins; ++index)
    {
        const float amount = collisionShown[static_cast<size_t>(index)];

        if (amount < 0.05f)
            continue;

        const double norm = static_cast<double>(index) * step;

        if (static_cast<double>(hzAt(norm)) > spectrumRate * 0.49)
            break;

        const float left = map.xForHz(hzAt(std::max(0.0, norm - 0.5 * step)));
        const float right = map.xForHz(hzAt(std::min(1.0, norm + 0.5 * step)));
        // Up to the quieter of the two traces: the region both occupy.
        const float top = std::max(yFor(mine[index]), yFor(sidechainDecibels[index]));
        g.setColour(palette::danger.withAlpha(0.42f * amount));
        g.fillRect(juce::Rectangle<float>(left, top, std::max(1.0f, right - left), map.bottom - top));
        // A strip along the floor makes the hits easy to scan.
        g.setColour(palette::danger.withAlpha(0.9f * amount));
        g.fillRect(juce::Rectangle<float>(left, map.bottom - 4.0f, std::max(1.0f, right - left), 4.0f));
    }
}

juce::Rectangle<float> EqDisplay::getPlotBounds() const
{
    const GraphMap map = mapFor(getLocalBounds().toFloat());
    return { map.left, map.top, map.width(), map.height() };
}

GraphMap EqDisplay::mapFor(juce::Rectangle<float> bounds) const
{
    auto area = bounds.reduced(8.0f);
    GraphMap map;
    map.left = area.getX() + 46.0f;
    map.right = area.getRight() - 14.0f;
    map.top = area.getY() + 14.0f;
    map.bottom = area.getBottom() - 58.0f;
    map.visibleRangeDb = static_cast<float>(processor.getState().getDisplayRangeDb());
    return map;
}

void EqDisplay::setSelectedBand(int index)
{
    if (index < -1 || index >= maxBands)
        index = -1;

    if (selectedBand == index)
        return;

    clearGroup();
    selectedBand = index;

    if (index >= 0)
        inGroup[index] = true;

    repaint();
}

int EqDisplay::groupCount() const noexcept
{
    int count = 0;

    for (const bool member : inGroup)
        if (member)
            ++count;

    if (count == 0 && selectedBand >= 0)
        return 1;

    return count;
}

void EqDisplay::clearGroup() noexcept
{
    for (bool& member : inGroup)
        member = false;
}

bool EqDisplay::isGrouped(int index) const noexcept
{
    return index >= 0 && index < maxBands && inGroup[index];
}

void EqDisplay::selectBand(int index)
{
    if (selectedBand == index)
        return;

    selectedBand = index;

    if (onSelectionChanged != nullptr)
        onSelectionChanged(selectedBand);

    repaint();
}

void EqDisplay::beginEdit(juce::RangedAudioParameter* parameter)
{
    if (parameter == nullptr || editCount >= static_cast<int>(std::size(edits)))
        return;

    parameter->beginChangeGesture();
    edits[editCount++] = parameter;
}

void EqDisplay::endEdits()
{
    for (int index = 0; index < editCount; ++index)
        if (edits[index] != nullptr)
            edits[index]->endChangeGesture();

    editCount = 0;
}

void EqDisplay::setBandFrequency(int index, float hz, bool allowSnap)
{
    if (allowSnap && processor.getState().isNoteSnapEnabled())
        hz = snapFrequencyToNote(hz);

    if (auto* parameter = floatParam(processor.getState(), index, ParameterIDs::frequency))
        parameter->setValueNotifyingHost(parameter->convertTo0to1(std::max(minimumFrequencyHz, std::min(maximumFrequencyHz, hz))));
}

void EqDisplay::setBandGain(int index, float db)
{
    if (auto* parameter = floatParam(processor.getState(), index, ParameterIDs::gain))
        parameter->setValueNotifyingHost(parameter->convertTo0to1(std::max(minimumGainDb, std::min(maximumGainDb, db))));
}

void EqDisplay::setBandQ(int index, float q)
{
    if (auto* parameter = floatParam(processor.getState(), index, ParameterIDs::q))
        parameter->setValueNotifyingHost(parameter->convertTo0to1(std::max(minimumQ, std::min(maximumQ, q))));
}

void EqDisplay::setBandRange(int index, float rangeDb)
{
    const float clamped = std::max(dynamicRangeMinDb, std::min(dynamicRangeMaxDb, rangeDb));

    if (auto* parameter = floatParam(processor.getState(), index, ParameterIDs::range))
        parameter->setValueNotifyingHost(parameter->convertTo0to1(clamped));
}

void EqDisplay::rebuildMarkers()
{
    const GraphMap map = mapFor(getLocalBounds().toFloat());

    for (int index = 0; index < maxBands; ++index)
    {
        const BandTarget target = processor.getState().bandTarget(index);
        markers[index].index = index;
        const float scale = processor.getState().getGainScale();
        markers[index].present = bandIsPlaced(target);
        markers[index].x = map.xForHz(target.frequencyHz);
        markers[index].y = map.yForDb(scaledGainDb(target.gainDb, scale));
        const RangeHandle handle = rangeHandleFor(map, target, scale);
        rangeHandles[index].index = index;
        rangeHandles[index].present = handle.present;
        rangeHandles[index].x = handle.x;
        rangeHandles[index].y = handle.y;
    }
}

void EqDisplay::rebuildCurves()
{
    const GraphMap map = mapFor(getLocalBounds().toFloat());
    const double rate = processor.getSampleRate() > 1000.0 ? processor.getSampleRate() : 48000.0;
    const float outputDb = processor.getState().getOutputGainDb();
    const float gainScale = processor.getState().getGainScale();
    const auto plot = juce::Rectangle<float>(map.left, map.top, map.width(), map.height());
    BandTarget targets[maxBands];
    bool changed = ! curvesValid || std::abs(cachedOutputDb - outputDb) > 0.02f
                 || std::abs(cachedGainScale - gainScale) > 0.001f
                 || std::abs(cachedRange - map.visibleRangeDb) > 0.01f
                 || std::abs(cachedRate - rate) > 0.5
                 || std::abs(cachedPlot.getX() - plot.getX()) > 0.5f
                 || std::abs(cachedPlot.getY() - plot.getY()) > 0.5f
                 || std::abs(cachedPlot.getWidth() - plot.getWidth()) > 0.5f
                 || std::abs(cachedPlot.getHeight() - plot.getHeight()) > 0.5f;

    for (int index = 0; index < maxBands; ++index)
    {
        targets[index] = processor.getState().bandTarget(index);

        if (! sameBand(targets[index], cachedTargets[index]))
            changed = true;
    }

    if (! changed)
        return;

    constexpr int pointCount = 200;
    compositePath.clear();

    for (int index = 0; index < maxBands; ++index)
    {
        bandPaths[index].clear();
        rangeFills[index].clear();

        if (! bandIsPlaced(targets[index]))
            continue;

        for (int point = 0; point < pointCount; ++point)
        {
            const float norm = static_cast<float>(point) / static_cast<float>(pointCount - 1);
            const float hz = static_cast<float>(GraphMap::minimumHz
                                               * std::pow(static_cast<double>(GraphMap::maximumHz) / GraphMap::minimumHz,
                                                          static_cast<double>(norm)));
            const float decibels = bandMagnitudeDb(targets[index], static_cast<double>(hz), rate, gainScale);
            const float x = map.xForHz(hz);
            const float y = map.yForDb(decibels);

            if (point == 0)
                bandPaths[index].startNewSubPath(x, y);
            else
                bandPaths[index].lineTo(x, y);
        }

        if (dynamicDisplayActive(targets[index]) && std::abs(targets[index].dynamic.rangeDb) > 0.04f)
        {
            const float restingGain = scaledGainDb(targets[index].gainDb, gainScale);
            const float limitGain = dynamicLimitDb(targets[index].gainDb, targets[index].dynamic.rangeDb, gainScale);
            const DesignedBand resting = designBand(targets[index].type,
                                                    targets[index].frequencyHz,
                                                    restingGain,
                                                    targets[index].q,
                                                    targets[index].slopeIndex,
                                                    rate);
            const DesignedBand limit = designBand(targets[index].type,
                                                  targets[index].frequencyHz,
                                                  limitGain,
                                                  targets[index].q,
                                                  targets[index].slopeIndex,
                                                  rate);
            fillBetween(rangeFills[index], resting, limit, map, rate);
        }
    }

    for (int point = 0; point < pointCount; ++point)
    {
        const float norm = static_cast<float>(point) / static_cast<float>(pointCount - 1);
        const float hz = static_cast<float>(GraphMap::minimumHz
                                           * std::pow(static_cast<double>(GraphMap::maximumHz) / GraphMap::minimumHz,
                                                      static_cast<double>(norm)));
        const float decibels = compositeCurveDb(targets, maxBands, outputDb, static_cast<double>(hz), rate, gainScale);
        const float x = map.xForHz(hz);
        const float y = map.yForDb(decibels);

        if (point == 0)
            compositePath.startNewSubPath(x, y);
        else
            compositePath.lineTo(x, y);
    }

    for (int index = 0; index < maxBands; ++index)
        cachedTargets[index] = targets[index];

    cachedOutputDb = outputDb;
    cachedGainScale = gainScale;
    cachedRange = map.visibleRangeDb;
    cachedRate = rate;
    cachedPlot = plot;
    curvesValid = true;
    ++curveEpoch;
}

void EqDisplay::rebuildLiveCurves()
{
    const GraphMap map = mapFor(getLocalBounds().toFloat());
    const double rate = processor.getSampleRate() > 1000.0 ? processor.getSampleRate() : 48000.0;
    const float gainScale = processor.getState().getGainScale();

    for (int index = 0; index < maxBands; ++index)
    {
        const BandTarget target = processor.getState().bandTarget(index);

        if (! dynamicDisplayActive(target))
        {
            if (! livePaths[index].isEmpty())
                livePaths[index].clear();

            liveAdded[index] = 0.0f;
            liveEpoch[index] = curveEpoch;
            continue;
        }

        const float added = processor.getDynamicGainDb(index);

        if (liveEpoch[index] == curveEpoch && std::abs(added - liveAdded[index]) < 0.04f)
            continue;

        livePaths[index].clear();
        const float gain = gainWithAddedDb(target.gainDb, added, gainScale);
        const DesignedBand designed = designBand(target.type,
                                                 target.frequencyHz,
                                                 gain,
                                                 target.q,
                                                 target.slopeIndex,
                                                 rate);
        appendMagnitude(livePaths[index], designed, map, rate);
        liveAdded[index] = added;
        liveEpoch[index] = curveEpoch;
    }
}

void EqDisplay::paint(juce::Graphics& g)
{
    g.fillAll(palette::canvas);
    rebuildMarkers();
    rebuildCurves();
    rebuildLiveCurves();

    const GraphMap map = mapFor(getLocalBounds().toFloat());
    const auto plot = juce::Rectangle<float>(map.left, map.top, map.width(), map.height());
    g.setColour(palette::plot);
    g.fillRoundedRectangle(plot.expanded(6.0f, 4.0f), 8.0f);

    const float gridHz[] = { 20.0f, 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f, 20000.0f };
    const float labelHz[] = { 10.0f, 20.0f, 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f, 20000.0f, 30000.0f };
    const float rangeDb = map.visibleRangeDb;
    const float gridDb[] = { -rangeDb, -rangeDb * 0.5f, rangeDb * 0.5f, rangeDb };

    g.setColour(palette::grid);

    for (const float hz : gridHz)
        g.drawVerticalLine(juce::roundToInt(map.xForHz(hz)), map.top, map.bottom);

    for (const float db : gridDb)
        g.drawHorizontalLine(juce::roundToInt(map.yForDb(db)), map.left, map.right);

    g.setColour(palette::gridStrong);
    g.drawHorizontalLine(juce::roundToInt(map.yForDb(0.0f)), map.left, map.right);

    auto strokeSpectrum = [&] (const float* values, juce::Colour colour, float alpha, float openAlpha)
    {
        if (values == nullptr || analyzerMode == AnalyzerMode::off)
            return;

        juce::Path filled;
        juce::Path line;
        bool started = false;
        float lastX = map.left;

        for (int index = 0; index < SpectrumTap::displayBins; ++index)
        {
            const float hz = static_cast<float>(10.0 * std::pow(30000.0 / 10.0,
                                                                 static_cast<double>(index) / static_cast<double>(SpectrumTap::displayBins - 1)));

            if (static_cast<double>(hz) > spectrumRate * 0.49)
                break;

            const float x = map.xForHz(hz);
            const float normalised = std::max(0.0f, std::min(1.0f, (values[index] - (-90.0f)) / 90.0f));
            const float y = map.bottom - normalised * map.height();
            lastX = x;

            if (! started)
            {
                filled.startNewSubPath(x, map.bottom);
                filled.lineTo(x, y);
                line.startNewSubPath(x, y);
                started = true;
            }
            else
            {
                filled.lineTo(x, y);
                line.lineTo(x, y);
            }
        }

        if (! started)
            return;

        filled.lineTo(lastX, map.bottom);
        filled.closeSubPath();
        g.setColour(colour.withAlpha(alpha));
        g.fillPath(filled);
        g.setColour(colour.withAlpha(openAlpha));
        g.strokePath(line, juce::PathStrokeType(1.3f));
    };

    const bool drawPre = analyzerMode == AnalyzerMode::pre || analyzerMode == AnalyzerMode::both;
    const bool drawPost = analyzerMode == AnalyzerMode::post || analyzerMode == AnalyzerMode::both;

    if (drawPre)
        strokeSpectrum(preDecibels, palette::preTrace, 0.16f, 0.45f);

    if (showSidechainTrace)
        strokeSpectrum(sidechainDecibels, palette::sidechainTrace, 0.14f, 0.72f);

    if (drawPost)
        strokeSpectrum(postDecibels, palette::copper, 0.22f, 0.85f);

    paintCollisions(g, map);
    paintOverlays(g, map);
    paintSketch(g, map);

    for (int index = 0; index < maxBands; ++index)
    {
        if (rangeFills[index].isEmpty())
            continue;

        g.setColour(palette::band(index).withAlpha(index == selectedBand ? 0.34f : 0.22f));
        g.fillPath(rangeFills[index]);
    }

    for (int index = 0; index < maxBands; ++index)
    {
        if (! markers[index].present)
            continue;

        g.setColour(palette::band(index).withAlpha(index == selectedBand ? 0.55f : 0.28f));
        const auto place = processor.getState().bandTarget(index).placement;

        if (place == StereoPlacement::stereo)
        {
            g.strokePath(bandPaths[index], juce::PathStrokeType(index == selectedBand ? 1.6f : 1.15f));
        }
        else
        {
            juce::Path dashed;
            const float dashes[] = { 6.0f, 4.0f };
            juce::PathStrokeType(index == selectedBand ? 1.6f : 1.2f).createDashedStroke(dashed, bandPaths[index], dashes, 2);
            g.fillPath(dashed);
        }
    }

    const int solo = firstSoloBand(cachedTargets, maxBands);
    g.setColour(solo >= 0 ? palette::solo : palette::ivory);
    g.strokePath(compositePath, juce::PathStrokeType(2.15f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    for (int index = 0; index < maxBands; ++index)
    {
        if (livePaths[index].isEmpty())
            continue;

        g.setColour(palette::band(index).withAlpha(index == selectedBand ? 0.95f : 0.8f));
        g.strokePath(livePaths[index], juce::PathStrokeType(1.7f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    g.setColour(palette::muted);
    g.setFont(juce::Font(11.0f));

    for (const float hz : labelHz)
    {
        const juce::String label = hz >= 1000.0f ? juce::String(juce::roundToInt(hz / 1000.0f)) + "k" : juce::String(juce::roundToInt(hz));
        g.drawText(label,
                   juce::Rectangle<float>(map.xForHz(hz) - 22.0f, map.bottom + 4.0f, 44.0f, 16.0f),
                   juce::Justification::centred,
                   false);
    }

    for (const float db : { -rangeDb, -rangeDb * 0.5f, 0.0f, rangeDb * 0.5f, rangeDb })
    {
        const juce::String label = std::abs(db - std::round(db)) < 0.05f
                                      ? juce::String(juce::roundToInt(db))
                                      : juce::String(db, 1);
        g.drawText(label,
                   juce::Rectangle<float>(4.0f, map.yForDb(db) - 8.0f, map.left - 10.0f, 16.0f),
                   juce::Justification::centredRight,
                   false);
    }

    paintPiano(g, map);

    for (int index = 0; index < maxBands; ++index)
    {
        if (! markers[index].present || isGrouped(index) || index == selectedBand)
            continue;

        paintNode(g, index, false);
    }

    for (int index = 0; index < maxBands; ++index)
    {
        if (! markers[index].present || index == selectedBand || ! isGrouped(index))
            continue;

        paintNode(g, index, true);
    }

    if (selectedBand >= 0 && selectedBand < maxBands && markers[selectedBand].present)
        paintNode(g, selectedBand, true);

    for (int index = 0; index < maxBands; ++index)
        if (rangeHandles[index].present)
            paintRangeHandle(g, index);

    if (hoverBand >= 0 && hoverBand < maxBands && markers[hoverBand].present)
    {
        const BandTarget target = processor.getState().bandTarget(hoverBand);
        juce::String text = hertzText(target.frequencyHz) + "   " + signedDb(target.gainDb) + " dB   Q " + juce::String(target.q, 2);

        if (target.placement != StereoPlacement::stereo)
            text << "   " << stereoPlacementNames[static_cast<int>(target.placement)];

        if (dynamicDisplayActive(target))
            text << "   range " << signedDb(target.dynamic.rangeDb);

        const bool wide = target.placement != StereoPlacement::stereo || dynamicDisplayActive(target);
        auto box = juce::Rectangle<float>(markers[hoverBand].x + 14.0f, markers[hoverBand].y - 28.0f, wide ? 320.0f : 210.0f, 22.0f);

        if (box.getRight() > map.right)
            box.setX(markers[hoverBand].x - 14.0f - box.getWidth());

        if (box.getY() < map.top)
            box.setY(markers[hoverBand].y + 12.0f);

        g.setColour(palette::card.withAlpha(0.94f));
        g.fillRoundedRectangle(box, 5.0f);
        g.setColour(palette::ivory);
        g.setFont(juce::Font(12.0f));
        g.drawText(text, box.reduced(8.0f, 0.0f), juce::Justification::centredLeft, false);
    }

    if (solo >= 0)
    {
        auto badge = juce::Rectangle<float>(map.left + 10.0f, map.top + 8.0f, 64.0f, 20.0f);
        g.setColour(palette::solo);
        g.fillRoundedRectangle(badge, 4.0f);
        g.setColour(palette::canvas);
        g.setFont(juce::Font(12.0f, juce::Font::bold));
        g.drawText("SOLO", badge, juce::Justification::centred, false);
    }

    bool anyPlaced = false;

    for (const auto& marker : markers)
        if (marker.present)
            anyPlaced = true;

    if (! anyPlaced)
    {
        g.setColour(palette::muted);
        g.setFont(juce::Font(15.0f));
        g.drawText("Click the grid to add a band", plot, juce::Justification::centred, false);
    }
}

void EqDisplay::paintNode(juce::Graphics& g, int index, bool selected) const
{
    const BandTarget target = processor.getState().bandTarget(index);
    const float x = markers[index].x;
    const float y = markers[index].y;
    const juce::Colour colour = palette::band(index);
    const float glow = selected || index == hoverBand ? 15.0f : 10.0f;
    g.setColour(colour.withAlpha(selected ? 0.28f : 0.14f));
    g.fillEllipse(x - glow, y - glow, glow * 2.0f, glow * 2.0f);
    g.setColour(colour.withAlpha(0.45f));
    g.fillEllipse(x - 8.0f, y - 8.0f, 16.0f, 16.0f);

    if (target.enabled)
    {
        g.setColour(colour);
        g.fillEllipse(x - 5.5f, y - 5.5f, 11.0f, 11.0f);
    }
    else
    {
        g.setColour(palette::plot);
        g.fillEllipse(x - 5.0f, y - 5.0f, 10.0f, 10.0f);
        g.setColour(colour);
        g.drawEllipse(x - 5.5f, y - 5.5f, 11.0f, 11.0f, 1.4f);
    }

    if (selected)
    {
        g.setColour(palette::ivory);
        g.fillEllipse(x - 2.0f, y - 2.0f, 4.0f, 4.0f);
    }

    if (target.placement != StereoPlacement::stereo)
    {
        const int placementIndex = static_cast<int>(target.placement);
        const juce::String mark = placementIndex >= 0 && placementIndex < stereoPlacementCount
                                      ? juce::String::charToString(stereoPlacementNames[placementIndex][0])
                                      : juce::String();
        auto tab = juce::Rectangle<float>(x - 7.0f, y + 9.0f, 14.0f, 12.0f);
        g.setColour(palette::canvas.withAlpha(0.92f));
        g.fillRoundedRectangle(tab, 3.0f);
        g.setColour(colour);
        g.setFont(juce::Font(9.0f, juce::Font::bold));
        g.drawText(mark, tab, juce::Justification::centred, false);

        g.setColour(colour);
        const float tick = 7.0f;

        if (target.placement == StereoPlacement::left)
            g.fillRoundedRectangle(x - tick - 2.0f, y - 4.0f, 2.2f, 8.0f, 1.0f);
        else if (target.placement == StereoPlacement::right)
            g.fillRoundedRectangle(x + tick, y - 4.0f, 2.2f, 8.0f, 1.0f);
        else if (target.placement == StereoPlacement::mid)
            g.fillRoundedRectangle(x - 4.0f, y - 1.1f, 8.0f, 2.2f, 1.0f);
        else if (target.placement == StereoPlacement::side)
        {
            g.fillRoundedRectangle(x - tick, y - 1.1f, 3.0f, 2.2f, 1.0f);
            g.fillRoundedRectangle(x + tick - 3.0f, y - 1.1f, 3.0f, 2.2f, 1.0f);
        }
    }

    if (! dynamicDisplayActive(target))
        return;

    // Two short ticks to the left of the node: dynamics is armed. The upper
    // tick lights when the detector is adding gain, the lower when it is cutting.
    const float live = processor.getDynamicGainDb(index);
    auto mark = juce::Rectangle<float>(x - 19.0f, y - 7.0f, 4.5f, 14.0f);
    g.setColour(colour.withAlpha(0.95f));
    g.fillRoundedRectangle(mark, 1.6f);
    g.setColour(palette::plot);
    g.fillRect(mark.getX(), y - 1.1f, mark.getWidth(), 2.2f);

    if (std::abs(live) > 0.35f)
    {
        g.setColour(palette::ivory.withAlpha(0.92f));
        const float lit = live > 0.0f ? y - 6.2f : y + 1.6f;
        g.fillRoundedRectangle(x - 18.2f, lit, 2.9f, 3.0f, 1.0f);
    }
}

void EqDisplay::paintRangeHandle(juce::Graphics& g, int index) const
{
    if (! rangeHandles[index].present || ! markers[index].present)
        return;

    const float x = rangeHandles[index].x;
    const float y = rangeHandles[index].y;
    const juce::Colour colour = palette::band(index);
    g.setColour(colour.withAlpha(index == selectedBand || index == hoverBand ? 0.9f : 0.65f));
    g.drawLine(markers[index].x, markers[index].y, x, y, 1.25f);
    g.setColour(palette::canvas);
    g.fillEllipse(x - 5.0f, y - 5.0f, 10.0f, 10.0f);
    g.setColour(colour);
    g.fillEllipse(x - 3.1f, y - 3.1f, 6.2f, 6.2f);
}

void EqDisplay::mouseMove(const juce::MouseEvent& event)
{
    rebuildMarkers();
    const int handleHit = hitTestNode(rangeHandles, maxBands, event.position.x, event.position.y, 8.0f);
    const int hit = handleHit >= 0 ? handleHit : hitTestNode(markers, maxBands, event.position.x, event.position.y, 14.0f);

    if (hit != hoverBand)
    {
        hoverBand = hit;
        repaint();
    }
}

juce::String EqDisplay::hintAt(juce::Point<float> position)
{
    rebuildMarkers();

    if (hitTestNode(rangeHandles, maxBands, position.x, position.y, 8.0f) >= 0)
        return hints::plotRangeHandle;

    if (hitTestNode(markers, maxBands, position.x, position.y, 14.0f) >= 0)
        return hints::plotNode;

    const GraphMap map = mapFor(getLocalBounds().toFloat());

    if (pianoNoteAt(map, position.x, position.y) >= 0)
        return hints::plotPiano;

    if (getPlotBounds().contains(position))
        return hints::plotEmpty;

    return {};
}

juce::String EqDisplay::getTooltip()
{
    // No hints while a drag or the value editor is in progress.
    if (dragging || rangeDrag || valueEditorBand >= 0 || isSketching())
        return {};

    if (sketchMode)
        return getPlotBounds().contains(getMouseXYRelative().toFloat()) ? hints::plotSketch : juce::String();

    return hintAt(getMouseXYRelative().toFloat());
}

void EqDisplay::mouseExit(const juce::MouseEvent&)
{
    hoverBand = -1;
    repaint();
}

void EqDisplay::mouseDown(const juce::MouseEvent& event)
{
    if (valueEditorBand >= 0)
        commitValueEditor();

    if (sketchMode && ! event.mods.isPopupMenu() && getPlotBounds().contains(event.position))
    {
        endEdits();
        sketchBegin(event.position);
        return;
    }

    endEdits();
    rangeDrag = false;
    rangeBand = -1;
    rebuildMarkers();
    const GraphMap map = mapFor(getLocalBounds().toFloat());
    const int note = pianoNoteAt(map, event.position.x, event.position.y);

    if (note >= 0 && ! event.mods.isPopupMenu())
    {
        const float hz = midiToHz(note);
        pressedEmpty = false;
        dragging = false;

        if (selectedBand >= 0 && markers[selectedBand].present)
        {
            beginEdit(floatParam(processor.getState(), selectedBand, ParameterIDs::frequency));
            setBandFrequency(selectedBand, hz, true);
            endEdits();
        }
        else
        {
            const int slot = firstEmptyBand(processor.getState());

            if (slot >= 0)
            {
                applyDraft(processor.getState(), slot, draftAt(hz, 0.0f));
                curvesValid = false;
                selectBand(slot);
            }
        }

        repaint();
        return;
    }

    const int handleHit = hitTestNode(rangeHandles, maxBands, event.position.x, event.position.y, 8.0f);
    const int hit = handleHit >= 0 ? handleHit : hitTestNode(markers, maxBands, event.position.x, event.position.y, 14.0f);

    if (event.mods.isPopupMenu())
    {
        pressedEmpty = false;

        if (hit >= 0 && ! isGrouped(hit))
        {
            clearGroup();
            inGroup[hit] = true;
            selectBand(hit);
        }

        showBandMenu(hit, event.getScreenPosition());
        return;
    }

    if (hit >= 0 && event.mods.isShiftDown())
    {
        inGroup[hit] = ! inGroup[hit];
        pressedEmpty = false;

        if (inGroup[hit])
            selectBand(hit);
        else if (selectedBand == hit)
        {
            int next = -1;

            for (int index = 0; index < maxBands; ++index)
                if (inGroup[index])
                    next = index;

            selectBand(next);
        }

        repaint();
        return;
    }

    if (handleHit >= 0)
    {
        if (! isGrouped(handleHit))
        {
            clearGroup();
            inGroup[handleHit] = true;
        }

        selectBand(handleHit);
        pressedEmpty = false;
        dragging = false;
        qDrag = false;
        rangeDrag = true;
        rangeBand = handleHit;
        pressX = event.position.x;
        pressY = event.position.y;
        const BandTarget primary = processor.getState().bandTarget(handleHit);
        dragStartRange = primary.dynamic.rangeDb;
        dragStartPointerDb = map.dbForY(event.position.y);
        beginEdit(floatParam(processor.getState(), handleHit, ParameterIDs::range));
        return;
    }

    if (hit >= 0)
    {
        if (! isGrouped(hit))
        {
            clearGroup();
            inGroup[hit] = true;
        }

        selectBand(hit);
        pressedEmpty = false;

        if (event.mods.isAltDown())
        {
            for (int index = 0; index < maxBands; ++index)
                if (isGrouped(index))
                    resetBandGainAndQ(processor.getState(), index);

            curvesValid = false;
            repaint();
            return;
        }

        dragging = true;
        qDrag = event.mods.isCommandDown();
        pressX = event.position.x;
        pressY = event.position.y;
        const float scale = processor.getState().getGainScale();
        const BandTarget primary = processor.getState().bandTarget(hit);
        dragStartHz = primary.frequencyHz;
        dragStartDb = scaledGainDb(primary.gainDb, scale);
        dragStartQ = primary.q;

        for (int index = 0; index < maxBands; ++index)
        {
            if (! isGrouped(index))
                continue;

            const BandTarget target = processor.getState().bandTarget(index);
            groupHz[index] = target.frequencyHz;
            groupDb[index] = target.gainDb;
            groupQ[index] = target.q;

            if (qDrag)
                beginEdit(floatParam(processor.getState(), index, ParameterIDs::q));
            else
            {
                beginEdit(floatParam(processor.getState(), index, ParameterIDs::frequency));
                beginEdit(floatParam(processor.getState(), index, ParameterIDs::gain));
            }
        }

        return;
    }

    pressedEmpty = true;
    dragging = false;
    pressX = event.position.x;
    pressY = event.position.y;
}

void EqDisplay::mouseDrag(const juce::MouseEvent& event)
{
    if (isSketching())
    {
        sketchMove(event.position);
        return;
    }

    const GraphMap map = mapFor(getLocalBounds().toFloat());
    const bool fine = event.mods.isShiftDown();
    const float scale = processor.getState().getGainScale();

    if (rangeDrag && rangeBand >= 0)
    {
        const float pointerDb = fineBlend(dragStartPointerDb, map.dbForY(event.position.y), fine, false);
        setBandRange(rangeBand, rangeDbFromDrag(dragStartRange, dragStartPointerDb, pointerDb, scale));
        curvesValid = false;
        repaint();
        return;
    }

    if (! dragging || selectedBand < 0)
        return;

    if (qDrag || event.mods.isCommandDown())
    {
        const float travel = (pressY - event.position.y) * (fine ? 0.0045f : 0.018f);
        const float factor = std::exp(travel);

        for (int index = 0; index < maxBands; ++index)
            if (isGrouped(index))
                setBandQ(index, groupQ[index] * factor);
    }
    else
    {
        const float hz = fineBlend(dragStartHz, map.hzForX(event.position.x), fine, true);
        const float db = fineBlend(dragStartDb, map.dbForY(event.position.y), fine, false);
        const float ratio = dragStartHz > 1.0f ? hz / dragStartHz : 1.0f;
        const float delta = db - dragStartDb;

        for (int index = 0; index < maxBands; ++index)
        {
            if (! isGrouped(index))
                continue;

            setBandFrequency(index, groupHz[index] * ratio, true);

            if (std::abs(scale) >= 0.05f)
                setBandGain(index, groupDb[index] + delta / scale);
        }
    }

    curvesValid = false;
    repaint();
}

void EqDisplay::mouseUp(const juce::MouseEvent& event)
{
    if (isSketching())
    {
        sketchEnd();
        return;
    }

    const float travel = std::abs(event.position.x - pressX) + std::abs(event.position.y - pressY);
    endEdits();

    if (pressedEmpty && ! event.mods.isPopupMenu() && travel < 6.0f)
    {
        const GraphMap map = mapFor(getLocalBounds().toFloat());
        const int slot = firstEmptyBand(processor.getState());

        if (slot >= 0)
        {
            float hz = map.hzForX(event.position.x);
            const float* trace = nullptr;

            if (closeToSpectrum(map, event.position.x, event.position.y, trace) && trace != nullptr)
                hz = nearestSpectrumPeakHz(trace, SpectrumTap::displayBins, hz);

            if (processor.getState().isNoteSnapEnabled())
                hz = snapFrequencyToNote(hz);

            applyDraft(processor.getState(), slot, draftAt(hz, map.dbForY(event.position.y)));
            curvesValid = false;
            clearGroup();
            inGroup[slot] = true;
            selectBand(slot);
        }
    }

    pressedEmpty = false;
    dragging = false;
    rangeDrag = false;
    rangeBand = -1;
    repaint();
}

void EqDisplay::mouseDoubleClick(const juce::MouseEvent& event)
{
    rebuildMarkers();
    int index = hitTestNode(markers, maxBands, event.position.x, event.position.y, 16.0f);

    if (index < 0)
        index = selectedBand;

    if (index >= 0 && index < maxBands && markers[index].present)
        showValueEditor(index);
}

void EqDisplay::mouseWheelMove(const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel)
{
    rebuildMarkers();
    int index = hitTestNode(markers, maxBands, event.position.x, event.position.y, 18.0f);

    if (index < 0)
        index = selectedBand;

    if (index < 0 || ! markers[index].present)
        return;

    if (! isGrouped(index))
    {
        clearGroup();
        inGroup[index] = true;
    }

    selectBand(index);
    const float delta = wheel.deltaY + wheel.deltaX * 0.5f;

    if (std::abs(delta) < 0.0001f)
        return;

    const float factor = std::exp(delta * 0.85f);

    for (int member = 0; member < maxBands; ++member)
    {
        if (! isGrouped(member))
            continue;

        auto* parameter = floatParam(processor.getState(), member, ParameterIDs::q);

        if (parameter == nullptr)
            continue;

        const float current = processor.getState().bandTarget(member).q;
        parameter->beginChangeGesture();
        setBandQ(member, current * factor);
        parameter->endChangeGesture();
    }
    curvesValid = false;
    repaint();
}

void EqDisplay::showBandMenu(int index, juce::Point<int> screenPosition)
{
    if (index < 0 || index >= maxBands)
    {
        juce::PopupMenu menu;
        menu.addItem(204, "Paste");
        juce::Component::SafePointer<EqDisplay> safe(this);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetScreenArea(juce::Rectangle<int>(screenPosition.x, screenPosition.y, 1, 1)),
                           [safe] (int result)
                           {
                               if (auto* display = safe.getComponent())
                                   display->applyMenuResult(-1, result);
                           });
        return;
    }

    juce::PopupMenu types;
    const BandTarget target = processor.getState().bandTarget(index);

    for (int typeIndex = 0; typeIndex < static_cast<int>(EqType::count); ++typeIndex)
        types.addItem(typeIndex + 1, eqTypeNames[typeIndex], true, typeIndex == static_cast<int>(target.type));

    juce::PopupMenu slopes;

    for (int slopeIndex = 0; slopeIndex < slopeChoiceCount; ++slopeIndex)
        slopes.addItem(100 + slopeIndex,
                       slopeNameForIndex(slopeIndex),
                       true,
                       slopeIndex == target.slopeIndex);

    juce::PopupMenu placements;

    for (int placementIndex = 0; placementIndex < stereoPlacementCount; ++placementIndex)
        placements.addItem(300 + placementIndex,
                           stereoPlacementNames[placementIndex],
                           true,
                           placementIndex == static_cast<int>(target.placement));

    juce::PopupMenu menu;
    menu.addSubMenu("Type", types);
    menu.addSubMenu("Slope", slopes);
    menu.addSubMenu("Placement", placements);
    menu.addSeparator();
    menu.addItem(200, "Bypass", true, ! target.enabled);
    menu.addItem(201, "Solo", true, target.solo);
    menu.addSeparator();
    menu.addItem(202, "Delete");
    menu.addSeparator();
    menu.addItem(203, "Copy");
    menu.addItem(204, "Paste");

    juce::Component::SafePointer<EqDisplay> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetScreenArea(juce::Rectangle<int>(screenPosition.x, screenPosition.y, 1, 1)),
                       [safe, index] (int result)
                       {
                           if (auto* display = safe.getComponent())
                               display->applyMenuResult(index, result);
                       });
}

void EqDisplay::applyMenuResult(int index, int result)
{
    if (result == 203)
    {
        copySelection();
        return;
    }

    if (result == 204)
    {
        pasteClipboard();
        curvesValid = false;
        repaint();
        return;
    }

    if (result <= 0)
        return;

    auto& state = processor.getState();
    const bool grouped = index >= 0 && isGrouped(index);

    auto each = [&] (auto&& function)
    {
        if (! grouped && index >= 0 && index < maxBands)
        {
            function(index);
            return;
        }

        for (int member = 0; member < maxBands; ++member)
            if (isGrouped(member))
                function(member);
    };

    if (result >= 1 && result <= static_cast<int>(EqType::count))
    {
        each([&] (int member)
        {
            if (auto* type = dynamic_cast<juce::AudioParameterChoice*>(state.apvts.getParameter(ParameterIDs::bandId(member, ParameterIDs::type))))
                *type = result - 1;
        });
    }
    else if (result >= 100 && result < 100 + slopeChoiceCount)
    {
        each([&] (int member)
        {
            if (auto* slope = dynamic_cast<juce::AudioParameterChoice*>(state.apvts.getParameter(ParameterIDs::bandId(member, ParameterIDs::slope))))
                *slope = result - 100;
        });
    }
    else if (result >= 300 && result < 300 + stereoPlacementCount)
        setGroupPlacement(result - 300);
    else if (result == 200)
    {
        each([&] (int member)
        {
            setBandEnabled(state, member, ! state.bandTarget(member).enabled);
        });
    }
    else if (result == 201 && index >= 0 && index < maxBands)
        setBandSolo(state, index, ! state.bandTarget(index).solo);
    else if (result == 202)
        deleteSelection();

    curvesValid = false;
    repaint();
}

void EqDisplay::paintPiano(juce::Graphics& g, const GraphMap& map) const
{
    const auto strip = juce::Rectangle<float>(map.left, map.bottom + 20.0f, map.width(), 32.0f);
    g.setColour(palette::plot);
    g.fillRoundedRectangle(strip, 4.0f);

    int whites[128];
    int whiteCount = 0;

    for (int midi = 21; midi <= 108; ++midi)
        if (! noteIsBlack(midi))
            whites[whiteCount++] = midi;

    float centres[128];

    for (int index = 0; index < whiteCount; ++index)
        centres[index] = map.xForHz(midiToHz(whites[index]));

    g.setFont(juce::Font(10.0f));

    for (int index = 0; index < whiteCount; ++index)
    {
        const float previousGap = index > 0 ? centres[index] - centres[index - 1] : (whiteCount > 1 ? centres[1] - centres[0] : 16.0f);
        const float nextGap = index + 1 < whiteCount ? centres[index + 1] - centres[index] : previousGap;
        const float left = std::max(strip.getX(), centres[index] - previousGap * 0.5f);
        const float right = std::min(strip.getRight(), centres[index] + nextGap * 0.5f);
        auto key = juce::Rectangle<float>(left, strip.getY() + 1.0f, std::max(1.0f, right - left), strip.getHeight() - 2.0f);
        g.setColour(palette::ivory.withAlpha(0.88f));
        g.fillRect(key);
        g.setColour(palette::grid);

        if (index + 1 < whiteCount)
            g.drawVerticalLine(juce::roundToInt(right), key.getY(), key.getBottom());

        if (whites[index] % 12 == 0 && key.getWidth() > 12.0f)
        {
            g.setColour(palette::canvas.withAlpha(0.8f));
            g.drawText(noteNameForFrequency(midiToHz(whites[index])), key.removeFromBottom(12.0f), juce::Justification::centred, false);
        }
    }

    for (int midi = 21; midi <= 108; ++midi)
    {
        if (! noteIsBlack(midi))
            continue;

        const float x = map.xForHz(midiToHz(midi));
        const float width = juce::jmax(4.0f, (map.xForHz(midiToHz(midi + 1)) - map.xForHz(midiToHz(midi - 1))) * 0.28f);
        auto key = juce::Rectangle<float>(x - width * 0.5f, strip.getY() + 1.0f, width, strip.getHeight() * 0.62f);

        if (key.getRight() < strip.getX() || key.getX() > strip.getRight())
            continue;

        g.setColour(juce::Colour(0xff2c241c));
        g.fillRoundedRectangle(key, 1.5f);
    }
}

int EqDisplay::pianoNoteAt(const GraphMap& map, float x, float y) const
{
    const auto strip = juce::Rectangle<float>(map.left, map.bottom + 20.0f, map.width(), 32.0f);

    if (! strip.contains(x, y))
        return -1;

    for (int midi = 21; midi <= 108; ++midi)
    {
        if (! noteIsBlack(midi))
            continue;

        const float centre = map.xForHz(midiToHz(midi));
        const float width = juce::jmax(4.0f, (map.xForHz(midiToHz(midi + 1)) - map.xForHz(midiToHz(midi - 1))) * 0.28f);
        const auto key = juce::Rectangle<float>(centre - width * 0.5f, strip.getY() + 1.0f, width, strip.getHeight() * 0.62f);

        if (key.contains(x, y))
            return midi;
    }

    int whites[128];
    int whiteCount = 0;
    float centres[128];

    for (int midi = 21; midi <= 108; ++midi)
    {
        if (noteIsBlack(midi))
            continue;

        whites[whiteCount] = midi;
        centres[whiteCount] = map.xForHz(midi);
        ++whiteCount;
    }

    for (int index = 0; index < whiteCount; ++index)
        centres[index] = map.xForHz(midiToHz(whites[index]));

    for (int index = 0; index < whiteCount; ++index)
    {
        const float previousGap = index > 0 ? centres[index] - centres[index - 1] : (whiteCount > 1 ? centres[1] - centres[0] : 16.0f);
        const float nextGap = index + 1 < whiteCount ? centres[index + 1] - centres[index] : previousGap;
        const float left = std::max(strip.getX(), centres[index] - previousGap * 0.5f);
        const float right = std::min(strip.getRight(), centres[index] + nextGap * 0.5f);

        if (x >= left && x <= right)
            return whites[index];
    }

    return -1;
}

bool EqDisplay::closeToSpectrum(const GraphMap& map, float x, float y, const float*& trace) const
{
    trace = nullptr;

    if (analyzerMode == AnalyzerMode::off)
        return false;

    if (analyzerMode == AnalyzerMode::pre)
        trace = preDecibels;
    else
        trace = postDecibels;

    if (trace == nullptr)
        return false;

    float nearest = 100000.0f;
    float traceY = y;

    for (int index = 0; index < SpectrumTap::displayBins; ++index)
    {
        const float hz = spectrumBinHz(index, SpectrumTap::displayBins);

        if (static_cast<double>(hz) > spectrumRate * 0.49)
            break;

        const float binX = map.xForHz(hz);
        const float distance = std::abs(binX - x);

        if (distance < nearest)
        {
            nearest = distance;
            const float normalised = std::max(0.0f, std::min(1.0f, (trace[index] - (-90.0f)) / 90.0f));
            traceY = map.bottom - normalised * map.height();
        }
    }

    return std::abs(traceY - y) < 22.0f;
}

void EqDisplay::showValueEditor(int index)
{
    if (index < 0 || index >= maxBands)
        return;

    const BandTarget target = processor.getState().bandTarget(index);
    valueEditorBand = index;
    freqEntry.setText(juce::String(target.frequencyHz, 2), false);
    gainEntry.setText(juce::String(target.gainDb, 2), false);
    qEntry.setText(juce::String(target.q, 2), false);

    const GraphMap map = mapFor(getLocalBounds().toFloat());
    auto row = juce::Rectangle<float>(map.left + 8.0f, map.top + 8.0f, 96.0f, 22.0f);
    freqEntry.setBounds(row.toNearestInt());
    gainEntry.setBounds(row.translated(102.0f, 0.0f).toNearestInt());
    qEntry.setBounds(row.translated(204.0f, 0.0f).toNearestInt());
    freqEntry.setVisible(true);
    gainEntry.setVisible(true);
    qEntry.setVisible(true);
    freqEntry.grabKeyboardFocus();
}

void EqDisplay::commitValueEditor()
{
    const int index = valueEditorBand;

    if (index < 0)
        return;

    hideValueEditor();
    setBandFrequency(index, freqEntry.getText().getFloatValue(), false);
    setBandGain(index, gainEntry.getText().getFloatValue());
    setBandQ(index, qEntry.getText().getFloatValue());
    curvesValid = false;
    repaint();
}

void EqDisplay::hideValueEditor()
{
    valueEditorBand = -1;
    freqEntry.setVisible(false);
    gainEntry.setVisible(false);
    qEntry.setVisible(false);
}

void EqDisplay::setGroupPlacement(int placementIndex)
{
    if (placementIndex < 0 || placementIndex >= stereoPlacementCount)
        return;

    const auto placement = static_cast<StereoPlacement>(placementIndex);
    bool wrote = false;

    for (int index = 0; index < maxBands; ++index)
    {
        if (! isGrouped(index))
            continue;

        setBandPlacement(processor.getState(), index, placement);
        wrote = true;
    }

    if (! wrote && selectedBand >= 0)
        setBandPlacement(processor.getState(), selectedBand, placement);

    curvesValid = false;
    repaint();
}

void EqDisplay::copySelection()
{
    int indices[maxBands];
    int count = 0;

    for (int index = 0; index < maxBands; ++index)
        if (isGrouped(index) && bandIsPlaced(processor.getState().bandTarget(index)))
            indices[count++] = index;

    if (count == 0 && selectedBand >= 0)
        indices[count++] = selectedBand;

    if (count == 0)
        return;

    juce::SystemClipboard::copyTextToClipboard(bandsToClipboard(processor.getState(), indices, count));
}

void EqDisplay::pasteClipboard()
{
    const int pasted = pasteBandsFromClipboard(processor.getState(), juce::SystemClipboard::getTextFromClipboard());

    if (pasted > 0)
    {
        curvesValid = false;
        repaint();
    }
}

void EqDisplay::deleteSelection()
{
    bool removed = false;

    for (int index = 0; index < maxBands; ++index)
    {
        if (! isGrouped(index))
            continue;

        deleteBand(processor.getState(), index);
        removed = true;
    }

    if (! removed && selectedBand >= 0)
        deleteBand(processor.getState(), selectedBand);

    clearGroup();
    selectBand(-1);
    curvesValid = false;
    repaint();
}

bool EqDisplay::keyPressed(const juce::KeyPress& key)
{
    if (key == juce::KeyPress('c', juce::ModifierKeys::commandModifier, 0))
    {
        copySelection();
        return true;
    }

    if (key == juce::KeyPress('v', juce::ModifierKeys::commandModifier, 0))
    {
        pasteClipboard();
        return true;
    }

    if (key == juce::KeyPress::escapeKey)
    {
        if (sketch != nullptr && sketch->isActive())
            sketch->cancel();

        hideValueEditor();
        return true;
    }

    return false;
}

} // namespace lindir
