// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#include "EqDisplay.h"

#include "BandEdit.h"
#include "DSP/ResponseCurve.h"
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
        && std::abs(left.q - right.q) < 0.002f;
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
}

void EqDisplay::setSpectrum(const float* newPre, const float* newPost, AnalyzerMode mode, double sampleRate)
{
    preDecibels = newPre;
    postDecibels = newPost;
    analyzerMode = mode;
    spectrumRate = sampleRate > 1000.0 ? sampleRate : 48000.0;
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
    map.bottom = area.getBottom() - 28.0f;
    return map;
}

void EqDisplay::setSelectedBand(int index)
{
    if (index < -1 || index >= maxBands)
        index = -1;

    if (selectedBand == index)
        return;

    selectedBand = index;
    repaint();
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
    if (parameter == nullptr || editCount >= 4)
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

void EqDisplay::setBandFrequency(int index, float hz)
{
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

void EqDisplay::rebuildMarkers()
{
    const GraphMap map = mapFor(getLocalBounds().toFloat());

    for (int index = 0; index < maxBands; ++index)
    {
        const BandTarget target = processor.getState().bandTarget(index);
        markers[index].index = index;
        markers[index].present = bandIsPlaced(target);
        markers[index].x = map.xForHz(target.frequencyHz);
        markers[index].y = map.yForDb(target.gainDb);
    }
}

void EqDisplay::rebuildCurves()
{
    const GraphMap map = mapFor(getLocalBounds().toFloat());
    const double rate = processor.getSampleRate() > 1000.0 ? processor.getSampleRate() : 48000.0;
    const float outputDb = processor.getState().getOutputGainDb();
    const auto plot = juce::Rectangle<float>(map.left, map.top, map.width(), map.height());
    BandTarget targets[maxBands];
    bool changed = ! curvesValid || std::abs(cachedOutputDb - outputDb) > 0.02f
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

        if (! bandIsPlaced(targets[index]))
            continue;

        for (int point = 0; point < pointCount; ++point)
        {
            const float norm = static_cast<float>(point) / static_cast<float>(pointCount - 1);
            const float hz = static_cast<float>(GraphMap::minimumHz
                                               * std::pow(static_cast<double>(GraphMap::maximumHz) / GraphMap::minimumHz,
                                                          static_cast<double>(norm)));
            const float decibels = bandMagnitudeDb(targets[index], static_cast<double>(hz), rate);
            const float x = map.xForHz(hz);
            const float y = map.yForDb(decibels);

            if (point == 0)
                bandPaths[index].startNewSubPath(x, y);
            else
                bandPaths[index].lineTo(x, y);
        }
    }

    for (int point = 0; point < pointCount; ++point)
    {
        const float norm = static_cast<float>(point) / static_cast<float>(pointCount - 1);
        const float hz = static_cast<float>(GraphMap::minimumHz
                                           * std::pow(static_cast<double>(GraphMap::maximumHz) / GraphMap::minimumHz,
                                                      static_cast<double>(norm)));
        const float decibels = compositeCurveDb(targets, maxBands, outputDb, static_cast<double>(hz), rate);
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
    cachedRate = rate;
    cachedPlot = plot;
    curvesValid = true;
}

void EqDisplay::paint(juce::Graphics& g)
{
    g.fillAll(palette::canvas);
    rebuildMarkers();
    rebuildCurves();

    const GraphMap map = mapFor(getLocalBounds().toFloat());
    const auto plot = juce::Rectangle<float>(map.left, map.top, map.width(), map.height());
    g.setColour(palette::plot);
    g.fillRoundedRectangle(plot.expanded(6.0f, 4.0f), 8.0f);

    const float gridHz[] = { 20.0f, 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f, 20000.0f };
    const float labelHz[] = { 10.0f, 20.0f, 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f, 20000.0f, 30000.0f };
    const float gridDb[] = { -24.0f, -12.0f, 12.0f, 24.0f };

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

    if (drawPost)
        strokeSpectrum(postDecibels, palette::copper, 0.22f, 0.85f);

    for (int index = 0; index < maxBands; ++index)
    {
        if (! markers[index].present)
            continue;

        g.setColour(palette::band(index).withAlpha(index == selectedBand ? 0.55f : 0.28f));
        g.strokePath(bandPaths[index], juce::PathStrokeType(index == selectedBand ? 1.6f : 1.15f));
    }

    const int solo = firstSoloBand(cachedTargets, maxBands);
    g.setColour(solo >= 0 ? palette::solo : palette::ivory);
    g.strokePath(compositePath, juce::PathStrokeType(2.15f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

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

    for (const float db : { -24.0f, -12.0f, 0.0f, 12.0f, 24.0f })
    {
        g.drawText(juce::String(juce::roundToInt(db)),
                   juce::Rectangle<float>(4.0f, map.yForDb(db) - 8.0f, map.left - 10.0f, 16.0f),
                   juce::Justification::centredRight,
                   false);
    }

    for (int index = 0; index < maxBands; ++index)
    {
        if (! markers[index].present || index == selectedBand)
            continue;

        paintNode(g, index, false);
    }

    if (selectedBand >= 0 && selectedBand < maxBands && markers[selectedBand].present)
        paintNode(g, selectedBand, true);

    if (hoverBand >= 0 && hoverBand < maxBands && markers[hoverBand].present)
    {
        const BandTarget target = processor.getState().bandTarget(hoverBand);
        const juce::String text = hertzText(target.frequencyHz) + "   " + signedDb(target.gainDb) + " dB   Q " + juce::String(target.q, 2);
        auto box = juce::Rectangle<float>(markers[hoverBand].x + 14.0f, markers[hoverBand].y - 28.0f, 210.0f, 22.0f);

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
}

void EqDisplay::mouseMove(const juce::MouseEvent& event)
{
    rebuildMarkers();
    const int hit = hitTestNode(markers, maxBands, event.position.x, event.position.y, 14.0f);

    if (hit != hoverBand)
    {
        hoverBand = hit;
        repaint();
    }
}

void EqDisplay::mouseExit(const juce::MouseEvent&)
{
    hoverBand = -1;
    repaint();
}

void EqDisplay::mouseDown(const juce::MouseEvent& event)
{
    endEdits();
    rebuildMarkers();
    const int hit = hitTestNode(markers, maxBands, event.position.x, event.position.y, 14.0f);

    if (event.mods.isPopupMenu())
    {
        if (hit >= 0)
        {
            selectBand(hit);
            showBandMenu(hit, event.getScreenPosition());
        }

        pressedEmpty = false;
        return;
    }

    if (hit >= 0)
    {
        selectBand(hit);
        pressedEmpty = false;

        if (event.mods.isAltDown())
        {
            resetBandGainAndQ(processor.getState(), hit);
            curvesValid = false;
            repaint();
            return;
        }

        dragging = true;
        qDrag = event.mods.isCommandDown();
        pressX = event.position.x;
        pressY = event.position.y;
        const BandTarget target = processor.getState().bandTarget(hit);
        dragStartHz = target.frequencyHz;
        dragStartDb = target.gainDb;
        dragStartQ = target.q;

        if (qDrag)
            beginEdit(floatParam(processor.getState(), hit, ParameterIDs::q));
        else
        {
            beginEdit(floatParam(processor.getState(), hit, ParameterIDs::frequency));
            beginEdit(floatParam(processor.getState(), hit, ParameterIDs::gain));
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
    if (! dragging || selectedBand < 0)
        return;

    const GraphMap map = mapFor(getLocalBounds().toFloat());
    const bool fine = event.mods.isShiftDown();

    if (qDrag || event.mods.isCommandDown())
    {
        const float travel = (pressY - event.position.y) * (fine ? 0.0045f : 0.018f);
        setBandQ(selectedBand, dragStartQ * std::exp(travel));
    }
    else
    {
        const float hz = fineBlend(dragStartHz, map.hzForX(event.position.x), fine, true);
        const float db = fineBlend(dragStartDb, map.dbForY(event.position.y), fine, false);
        setBandFrequency(selectedBand, hz);
        setBandGain(selectedBand, db);
    }

    curvesValid = false;
    repaint();
}

void EqDisplay::mouseUp(const juce::MouseEvent& event)
{
    const float travel = std::abs(event.position.x - pressX) + std::abs(event.position.y - pressY);
    endEdits();

    if (pressedEmpty && ! event.mods.isPopupMenu() && travel < 6.0f)
    {
        const GraphMap map = mapFor(getLocalBounds().toFloat());
        const int slot = firstEmptyBand(processor.getState());

        if (slot >= 0)
        {
            applyDraft(processor.getState(), slot, draftAt(map.hzForX(event.position.x), map.dbForY(event.position.y)));
            curvesValid = false;
            selectBand(slot);
        }
    }

    pressedEmpty = false;
    dragging = false;
    repaint();
}

void EqDisplay::mouseDoubleClick(const juce::MouseEvent&)
{
    // The first click of the double-click already adds the band.
}

void EqDisplay::mouseWheelMove(const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel)
{
    rebuildMarkers();
    int index = hitTestNode(markers, maxBands, event.position.x, event.position.y, 18.0f);

    if (index < 0)
        index = selectedBand;

    if (index < 0 || ! markers[index].present)
        return;

    selectBand(index);
    const float current = processor.getState().bandTarget(index).q;
    const float delta = wheel.deltaY + wheel.deltaX * 0.5f;
    auto* parameter = floatParam(processor.getState(), index, ParameterIDs::q);

    if (parameter == nullptr || std::abs(delta) < 0.0001f)
        return;

    parameter->beginChangeGesture();
    setBandQ(index, current * std::exp(delta * 0.85f));
    parameter->endChangeGesture();
    curvesValid = false;
    repaint();
}

void EqDisplay::showBandMenu(int index, juce::Point<int> screenPosition)
{
    juce::PopupMenu types;
    const BandTarget target = processor.getState().bandTarget(index);

    for (int typeIndex = 0; typeIndex < static_cast<int>(EqType::count); ++typeIndex)
        types.addItem(typeIndex + 1, eqTypeNames[typeIndex], true, typeIndex == static_cast<int>(target.type));

    juce::PopupMenu slopes;

    for (int slopeIndex = 0; slopeIndex < slopeChoiceCount; ++slopeIndex)
        slopes.addItem(100 + slopeIndex,
                       juce::String(slopeDbPerOctave[slopeIndex]) + " dB/oct",
                       true,
                       slopeIndex == target.slopeIndex);

    juce::PopupMenu menu;
    menu.addSubMenu("Type", types);
    menu.addSubMenu("Slope", slopes);
    menu.addSeparator();
    menu.addItem(200, "Bypass", true, ! target.enabled);
    menu.addItem(201, "Solo", true, target.solo);
    menu.addSeparator();
    menu.addItem(202, "Delete");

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
    if (result <= 0 || index < 0 || index >= maxBands)
        return;

    auto& state = processor.getState();

    if (result >= 1 && result <= static_cast<int>(EqType::count))
    {
        if (auto* type = dynamic_cast<juce::AudioParameterChoice*>(state.apvts.getParameter(ParameterIDs::bandId(index, ParameterIDs::type))))
            *type = result - 1;
    }
    else if (result >= 100 && result < 100 + slopeChoiceCount)
    {
        if (auto* slope = dynamic_cast<juce::AudioParameterChoice*>(state.apvts.getParameter(ParameterIDs::bandId(index, ParameterIDs::slope))))
            *slope = result - 100;
    }
    else if (result == 200)
        setBandEnabled(state, index, ! state.bandTarget(index).enabled);
    else if (result == 201)
        setBandSolo(state, index, ! state.bandTarget(index).solo);
    else if (result == 202)
    {
        deleteBand(state, index);
        selectBand(-1);
    }

    curvesValid = false;
    repaint();
}

} // namespace lindir
