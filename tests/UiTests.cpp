// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#include "DSP/ResponseCurve.h"
#include "PluginProcessor.h"
#include "UI/BandEdit.h"
#include "UI/DynamicDisplay.h"
#include "UI/GraphGeometry.h"

#include <catch2/catch_test_macros.hpp>

#include <cmath>

namespace
{

constexpr double pi = 3.14159265358979323846;

void prepare(lindir::LindirEQAudioProcessor& processor, double sampleRate, int blockSize)
{
    juce::AudioProcessor::BusesLayout layout;
    layout.inputBuses.add(juce::AudioChannelSet::stereo());
    layout.inputBuses.add(juce::AudioChannelSet::disabled());
    layout.outputBuses.add(juce::AudioChannelSet::stereo());
    REQUIRE(processor.setBusesLayout(layout));
    processor.setRateAndBufferSizeDetails(sampleRate, blockSize);
    processor.prepareToPlay(sampleRate, blockSize);
}

template <typename Parameter>
Parameter* parameter(lindir::LindirEQAudioProcessor& processor, const juce::String& id)
{
    auto* value = dynamic_cast<Parameter*>(processor.getState().apvts.getParameter(id));
    REQUIRE(value != nullptr);
    return value;
}

void setBand(lindir::LindirEQAudioProcessor& processor, int index, bool enabled, lindir::EqType type,
             float frequency, float gain, float q, int slopeDb)
{
    *parameter<juce::AudioParameterBool>(processor, lindir::ParameterIDs::bandId(index, lindir::ParameterIDs::enabled)) = enabled;
    *parameter<juce::AudioParameterChoice>(processor, lindir::ParameterIDs::bandId(index, lindir::ParameterIDs::type)) = static_cast<int>(type);
    *parameter<juce::AudioParameterFloat>(processor, lindir::ParameterIDs::bandId(index, lindir::ParameterIDs::frequency)) = frequency;
    *parameter<juce::AudioParameterFloat>(processor, lindir::ParameterIDs::bandId(index, lindir::ParameterIDs::gain)) = gain;
    *parameter<juce::AudioParameterFloat>(processor, lindir::ParameterIDs::bandId(index, lindir::ParameterIDs::q)) = q;
    *parameter<juce::AudioParameterChoice>(processor, lindir::ParameterIDs::bandId(index, lindir::ParameterIDs::slope)) = lindir::slopeIndexForDb(slopeDb);
}

float measureDb(lindir::LindirEQAudioProcessor& processor, double frequency, double sampleRate,
                int settleSamples, int measureSamples)
{
    constexpr int blockSize = 256;
    juce::MidiBuffer midi;
    double inputEnergy = 0.0;
    double outputEnergy = 0.0;
    const int total = settleSamples + measureSamples;
    int done = 0;

    while (done < total)
    {
        const int count = std::min(blockSize, total - done);
        juce::AudioBuffer<float> buffer(2, count);

        for (int sample = 0; sample < count; ++sample)
        {
            const float value = 0.1f * static_cast<float>(std::sin(2.0 * pi * frequency * static_cast<double>(done + sample) / sampleRate));
            buffer.setSample(0, sample, value);
            buffer.setSample(1, sample, value);
        }

        processor.processBlock(buffer, midi);

        for (int sample = 0; sample < count; ++sample)
        {
            if (done + sample < settleSamples)
                continue;

            const double dry = 0.1 * std::sin(2.0 * pi * frequency * static_cast<double>(done + sample) / sampleRate);
            const double heard = static_cast<double>(buffer.getSample(0, sample));
            inputEnergy += dry * dry;
            outputEnergy += heard * heard;
        }

        done += count;
    }

    REQUIRE(inputEnergy > 0.0);
    return static_cast<float>(10.0 * std::log10(outputEnergy / inputEnergy));
}

void expectCurve(lindir::LindirEQAudioProcessor& processor, double frequency, double sampleRate, float tolerance)
{
    const float measured = measureDb(processor, frequency, sampleRate, 14000, 8000);
    const auto target = processor.getState().bandTarget(0);
    const float drawn = lindir::compositeCurveDb(&target,
                                                 1,
                                                 processor.getState().getOutputGainDb(),
                                                 frequency,
                                                 sampleRate);
    lindir::BandTarget bands[lindir::maxBands];

    for (int index = 0; index < lindir::maxBands; ++index)
        bands[index] = processor.getState().bandTarget(index);

    const float composite = lindir::compositeCurveDb(bands,
                                                     lindir::maxBands,
                                                     processor.getState().getOutputGainDb(),
                                                     frequency,
                                                     sampleRate);
    REQUIRE(std::abs(measured - drawn) < tolerance);
    REQUIRE(std::abs(composite - drawn) < 0.02f);
}

} // namespace

TEST_CASE("Graph maps frequency and gain both ways")
{
    lindir::GraphMap map;
    map.left = 40.0f;
    map.right = 1000.0f;
    map.top = 20.0f;
    map.bottom = 500.0f;

    REQUIRE(std::abs(map.xForHz(lindir::GraphMap::minimumHz) - map.left) < 0.01f);
    REQUIRE(std::abs(map.xForHz(lindir::GraphMap::maximumHz) - map.right) < 0.01f);
    REQUIRE(std::abs(map.yForDb(lindir::GraphMap::maximumDb) - map.top) < 0.01f);
    REQUIRE(std::abs(map.yForDb(lindir::GraphMap::minimumDb) - map.bottom) < 0.01f);
    REQUIRE(std::abs(map.yForDb(0.0f) - (map.top + map.height() * 0.5f)) < 0.05f);

    REQUIRE(std::abs(map.hzForX(map.xForHz(440.0f)) - 440.0f) < 0.05f);
    REQUIRE(std::abs(map.dbForY(map.yForDb(-6.5f)) - (-6.5f)) < 0.01f);
    REQUIRE(map.hzForX(map.left - 40.0f) >= lindir::GraphMap::minimumHz);
    REQUIRE(map.dbForY(map.top - 30.0f) <= lindir::GraphMap::maximumDb);
}

TEST_CASE("Node hit testing picks the nearest marker")
{
    lindir::NodeMarker nodes[3];
    nodes[0] = { 0, 10.0f, 10.0f, true };
    nodes[1] = { 3, 40.0f, 20.0f, true };
    nodes[2] = { 2, 12.0f, 11.0f, false };

    REQUIRE(lindir::hitTestNode(nodes, 3, 100.0f, 100.0f, 12.0f) == -1);
    REQUIRE(lindir::hitTestNode(nodes, 3, 11.0f, 10.0f, 8.0f) == 0);
    REQUIRE(lindir::hitTestNode(nodes, 3, 36.0f, 18.0f, 10.0f) == 3);
    REQUIRE(lindir::hitTestNode(nodes, 3, 12.0f, 11.0f, 2.0f) == -1);
    REQUIRE(lindir::hitTestNode(nullptr, 3, 0.0f, 0.0f, 8.0f) == -1);
}

TEST_CASE("Fine drag and new-band suggestions stay in range")
{
    REQUIRE(std::abs(lindir::fineBlend(1000.0f, 2000.0f, false, true) - 2000.0f) < 0.01f);

    const float fineHz = lindir::fineBlend(1000.0f, 2000.0f, true, true);
    REQUIRE(fineHz > 1000.0f);
    REQUIRE(fineHz < 1200.0f);

    const float fineDb = lindir::fineBlend(0.0f, 10.0f, true, false);
    REQUIRE(std::abs(fineDb - 1.8f) < 0.01f);

    REQUIRE(lindir::suggestedType(80.0f, -12.0f) == lindir::EqType::lowCut);
    REQUIRE(lindir::suggestedType(200.0f, 1.0f) == lindir::EqType::lowShelf);
    REQUIRE(lindir::suggestedType(1000.0f, -3.0f) == lindir::EqType::bell);
    REQUIRE(lindir::suggestedType(9000.0f, 2.0f) == lindir::EqType::highShelf);
    REQUIRE(lindir::suggestedType(14000.0f, -15.0f) == lindir::EqType::highCut);
    REQUIRE(lindir::suggestedSlopeDb(lindir::EqType::lowCut) == 24);
    REQUIRE(lindir::suggestedSlopeDb(lindir::EqType::bell) == 12);
    REQUIRE(std::abs(lindir::suggestedQ(lindir::EqType::notch) - 4.0f) < 0.001f);
}

TEST_CASE("Drafts write parameters and delete clears the node")
{
    lindir::LindirEQAudioProcessor processor;
    REQUIRE(lindir::firstEmptyBand(processor.getState()) == 0);
    REQUIRE_FALSE(lindir::bandIsPlaced(processor.getState().bandTarget(0)));

    const auto draft = lindir::draftAt(250.0f, 4.5f);
    REQUIRE(draft.type == lindir::EqType::lowShelf);
    lindir::applyDraft(processor.getState(), 0, draft);

    const auto placed = processor.getState().bandTarget(0);
    REQUIRE(placed.enabled);
    REQUIRE(placed.type == lindir::EqType::lowShelf);
    REQUIRE(std::abs(placed.frequencyHz - 250.0f) < 0.5f);
    REQUIRE(std::abs(placed.gainDb - 4.5f) < 0.02f);
    REQUIRE(lindir::bandIsPlaced(placed));
    REQUIRE(lindir::firstEmptyBand(processor.getState()) == 1);

    lindir::resetBandGainAndQ(processor.getState(), 0);
    REQUIRE(std::abs(processor.getState().bandTarget(0).gainDb) < 0.02f);
    REQUIRE(std::abs(processor.getState().bandTarget(0).frequencyHz - 250.0f) < 0.5f);

    lindir::deleteBand(processor.getState(), 0);
    REQUIRE_FALSE(lindir::bandIsPlaced(processor.getState().bandTarget(0)));
    REQUIRE_FALSE(processor.getState().bandTarget(0).solo);
    REQUIRE(lindir::firstEmptyBand(processor.getState()) == 0);
}

TEST_CASE("Drawn curve matches the filter that plays")
{
    constexpr double sampleRate = 48000.0;

    lindir::LindirEQAudioProcessor bell;
    setBand(bell, 0, true, lindir::EqType::bell, 1000.0f, 6.0f, 1.0f, 12);
    prepare(bell, sampleRate, 256);
    expectCurve(bell, 1000.0, sampleRate, 0.35f);
    expectCurve(bell, 500.0, sampleRate, 0.35f);
    expectCurve(bell, 4000.0, sampleRate, 0.35f);

    lindir::LindirEQAudioProcessor shelf;
    setBand(shelf, 0, true, lindir::EqType::lowShelf, 200.0f, 4.0f, lindir::butterworthQ, 12);
    prepare(shelf, sampleRate, 256);
    expectCurve(shelf, 40.0, sampleRate, 0.35f);
    expectCurve(shelf, 2000.0, sampleRate, 0.35f);

    lindir::LindirEQAudioProcessor firstOrder;
    setBand(firstOrder, 0, true, lindir::EqType::lowShelf, 300.0f, -5.0f, lindir::butterworthQ, 6);
    prepare(firstOrder, sampleRate, 256);
    expectCurve(firstOrder, 40.0, sampleRate, 0.4f);
    expectCurve(firstOrder, 4000.0, sampleRate, 0.4f);

    lindir::LindirEQAudioProcessor cut;
    setBand(cut, 0, true, lindir::EqType::highCut, 4000.0f, 0.0f, lindir::butterworthQ, 24);
    prepare(cut, sampleRate, 256);
    expectCurve(cut, 1000.0, sampleRate, 0.4f);
    expectCurve(cut, 8000.0, sampleRate, 0.5f);

    lindir::LindirEQAudioProcessor notch;
    setBand(notch, 0, true, lindir::EqType::notch, 2000.0f, 0.0f, 4.0f, 12);
    prepare(notch, sampleRate, 256);
    const float notchMeasured = measureDb(notch, 2000.0, sampleRate, 18000, 8000);
    const float notchDrawn = lindir::bandMagnitudeDb(notch.getState().bandTarget(0), 2000.0, sampleRate);
    REQUIRE(notchMeasured < -40.0f);
    REQUIRE(notchDrawn < -40.0f);
    expectCurve(notch, 200.0, sampleRate, 0.4f);

    lindir::LindirEQAudioProcessor stack;
    *parameter<juce::AudioParameterFloat>(stack, lindir::ParameterIDs::outputGain) = 1.5f;
    setBand(stack, 0, true, lindir::EqType::lowShelf, 120.0f, 3.0f, lindir::butterworthQ, 12);
    setBand(stack, 1, true, lindir::EqType::bell, 1800.0f, -4.0f, 1.4f, 12);
    prepare(stack, sampleRate, 256);

    for (const double frequency : { 60.0, 1800.0, 8000.0 })
    {
        lindir::BandTarget bands[lindir::maxBands];

        for (int index = 0; index < lindir::maxBands; ++index)
            bands[index] = stack.getState().bandTarget(index);

        const float measured = measureDb(stack, frequency, sampleRate, 14000, 8000);
        const float drawn = lindir::compositeCurveDb(bands, lindir::maxBands, stack.getState().getOutputGainDb(), frequency, sampleRate);
        REQUIRE(std::abs(measured - drawn) < 0.45f);
    }
}

TEST_CASE("Solo audition is a band-pass around the band")
{
    constexpr double sampleRate = 48000.0;
    lindir::LindirEQAudioProcessor processor;
    setBand(processor, 2, true, lindir::EqType::bell, 1000.0f, 8.0f, 1.2f, 12);
    *parameter<juce::AudioParameterBool>(processor, lindir::ParameterIDs::bandId(2, lindir::ParameterIDs::solo)) = true;
    prepare(processor, sampleRate, 256);

    lindir::BandTarget bands[lindir::maxBands];

    for (int index = 0; index < lindir::maxBands; ++index)
        bands[index] = processor.getState().bandTarget(index);

    const float atBand = measureDb(processor, 1000.0, sampleRate, 14000, 8000);
    const float away = measureDb(processor, 100.0, sampleRate, 14000, 8000);
    const float drawn = lindir::compositeCurveDb(bands, lindir::maxBands, 0.0f, 1000.0, sampleRate);
    const float drawnAway = lindir::compositeCurveDb(bands, lindir::maxBands, 0.0f, 100.0, sampleRate);

    REQUIRE(std::abs(atBand) < 0.45f);
    REQUIRE(away < -18.0f);
    REQUIRE(std::abs(atBand - drawn) < 0.45f);
    REQUIRE(std::abs(away - drawnAway) < 1.0f);
    REQUIRE(lindir::firstSoloBand(bands, lindir::maxBands) == 2);
}

TEST_CASE("Range handle maps a drag back onto the range parameter")
{
    lindir::GraphMap map;
    map.left = 40.0f;
    map.right = 1000.0f;
    map.top = 20.0f;
    map.bottom = 500.0f;
    map.visibleRangeDb = 30.0f;

    lindir::BandTarget band;
    band.enabled = true;
    band.type = lindir::EqType::bell;
    band.frequencyHz = 1000.0f;
    band.gainDb = 2.0f;
    band.dynamic.enabled = true;
    band.dynamic.rangeDb = 8.0f;

    REQUIRE(std::abs(lindir::dynamicLimitDb(2.0f, 8.0f, 1.0f) - 10.0f) < 0.001f);
    REQUIRE(std::abs(lindir::dynamicLimitDb(4.0f, 6.0f, 2.0f) - 20.0f) < 0.001f);
    REQUIRE(std::abs(lindir::dynamicLimitDb(20.0f, 30.0f, 1.0f) - 50.0f) < 0.001f);
    REQUIRE(lindir::dynamicDisplayActive(band));

    const auto handle = lindir::rangeHandleFor(map, band, 1.0f);
    REQUIRE(handle.present);
    REQUIRE(std::abs(handle.x - map.xForHz(1000.0f)) < 0.05f);
    REQUIRE(std::abs(handle.y - map.yForDb(10.0f)) < 0.05f);
    REQUIRE(std::abs(lindir::rangeDbFromPointer(2.0f, map.dbForY(handle.y), 1.0f) - 8.0f) < 0.05f);

    lindir::NodeMarker markers[2];
    markers[0] = { 2, handle.x, handle.y, true };
    markers[1] = { 5, handle.x + 40.0f, handle.y, true };
    REQUIRE(lindir::hitTestNode(markers, 2, handle.x, handle.y, 8.0f) == 2);
    REQUIRE(lindir::hitTestNode(markers, 2, handle.x + 30.0f, handle.y, 8.0f) == -1);

    band.dynamic.rangeDb = 0.0f;
    const auto parked = lindir::rangeHandleFor(map, band, 1.0f);
    REQUIRE(parked.present);
    REQUIRE(std::abs(parked.y - (map.yForDb(2.0f) - lindir::rangeHandleClearance)) < 0.05f);

    band.dynamic.rangeDb = -6.0f;
    const auto cut = lindir::rangeHandleFor(map, band, 1.0f);
    REQUIRE(cut.present);
    REQUIRE(cut.y > map.yForDb(2.0f));
    REQUIRE(std::abs(lindir::rangeDbFromPointer(2.0f, map.dbForY(cut.y), 1.0f) - (-6.0f)) < 0.05f);

    band.type = lindir::EqType::notch;
    REQUIRE_FALSE(lindir::rangeHandleFor(map, band, 1.0f).present);
    band.type = lindir::EqType::bell;
    band.dynamic.enabled = false;
    REQUIRE_FALSE(lindir::dynamicDisplayActive(band));
    REQUIRE_FALSE(lindir::rangeHandleFor(map, band, 1.0f).present);

    REQUIRE(std::abs(lindir::rangeDbFromDrag(4.0f, 0.0f, 6.0f, 1.0f) - 10.0f) < 0.001f);
    REQUIRE(std::abs(lindir::rangeDbFromDrag(4.0f, 0.0f, 6.0f, 2.0f) - 7.0f) < 0.001f);
    REQUIRE(std::abs(lindir::rangeDbFromDrag(-4.0f, 1.0f, -9.0f, 1.0f) - (-14.0f)) < 0.001f);
    REQUIRE(std::abs(lindir::rangeDbFromDrag(20.0f, 0.0f, 20.0f, 1.0f) - 30.0f) < 0.001f);
    REQUIRE(std::abs(lindir::rangeDbFromDrag(-20.0f, 0.0f, -20.0f, 1.0f) - (-30.0f)) < 0.001f);
    REQUIRE(std::abs(lindir::rangeDbFromDrag(6.0f, 0.0f, 12.0f, 0.01f) - 6.0f) < 0.001f);

    lindir::LindirEQAudioProcessor processor;
    setBand(processor, 0, true, lindir::EqType::bell, 1000.0f, 2.0f, 1.0f, 12);
    lindir::setBandDynamics(processor.getState(), 0, true, -24.0f, 0.0f, 10.0f, 100.0f);
    *parameter<juce::AudioParameterFloat>(processor, lindir::ParameterIDs::bandId(0, lindir::ParameterIDs::range))
        = lindir::rangeDbFromDrag(0.0f, 0.0f, 7.5f, 1.0f);
    REQUIRE(std::abs(processor.getState().bandTarget(0).dynamic.rangeDb - 7.5f) < 0.05f);

    *parameter<juce::AudioParameterFloat>(processor, lindir::ParameterIDs::gainScale) = 200.0f;
    const float scaled = lindir::rangeDbFromDrag(1.0f, 0.0f, 10.0f, processor.getState().getGainScale());
    *parameter<juce::AudioParameterFloat>(processor, lindir::ParameterIDs::bandId(0, lindir::ParameterIDs::range)) = scaled;
    REQUIRE(std::abs(processor.getState().bandTarget(0).dynamic.rangeDb - 6.0f) < 0.05f);
}
