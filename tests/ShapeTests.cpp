// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#include "DSP/ResponseCurve.h"
#include "PluginProcessor.h"
#include "UI/BandClipboard.h"
#include "UI/NoteGrid.h"
#include "UI/SpectrumGrab.h"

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

float measureDb(lindir::LindirEQAudioProcessor& processor, double frequency, double sampleRate)
{
    constexpr int blockSize = 256;
    constexpr int settleSamples = 16000;
    constexpr int measureSamples = 8000;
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

float drawnDb(lindir::LindirEQAudioProcessor& processor, double frequency, double sampleRate)
{
    lindir::BandTarget bands[lindir::maxBands];

    for (int index = 0; index < lindir::maxBands; ++index)
        bands[index] = processor.getState().bandTarget(index);

    return lindir::compositeCurveDb(bands,
                                    lindir::maxBands,
                                    processor.getState().getOutputGainDb(),
                                    frequency,
                                    sampleRate,
                                    processor.getState().getGainScale());
}

} // namespace

TEST_CASE("Brickwall cut falls faster than 96 dB per octave")
{
    constexpr double sampleRate = 48000.0;
    lindir::LindirEQAudioProcessor steep;
    lindir::LindirEQAudioProcessor wall;
    setBand(steep, 0, true, lindir::EqType::lowCut, 1000.0f, 0.0f, lindir::butterworthQ, 96);
    setBand(wall, 0, true, lindir::EqType::lowCut, 1000.0f, 0.0f, lindir::butterworthQ, lindir::brickwallSlopeDb);
    prepare(steep, sampleRate, 256);
    prepare(wall, sampleRate, 256);

    const float steepDrawn = drawnDb(steep, 700.0, sampleRate);
    const float wallDrawn = drawnDb(wall, 700.0, sampleRate);
    const float wallHeard = measureDb(wall, 700.0, sampleRate);

    REQUIRE(steepDrawn > -50.0f);
    REQUIRE(wallDrawn < steepDrawn - 6.0f);
    REQUIRE(std::abs(wallHeard - wallDrawn) < 0.6f);
    REQUIRE(std::abs(measureDb(wall, 4000.0, sampleRate)) < 0.4f);
}

TEST_CASE("All-pass keeps the level and moves the phase")
{
    constexpr double sampleRate = 48000.0;
    lindir::LindirEQAudioProcessor processor;
    setBand(processor, 0, true, lindir::EqType::allPass, 1000.0f, 0.0f, 0.707f, 12);
    prepare(processor, sampleRate, 256);

    for (const double frequency : { 100.0, 1000.0, 8000.0 })
    {
        const float heard = measureDb(processor, frequency, sampleRate);
        REQUIRE(std::abs(heard) < 0.35f);
        REQUIRE(std::abs(heard - drawnDb(processor, frequency, sampleRate)) < 0.35f);
    }

    juce::AudioBuffer<float> buffer(2, 256);
    juce::MidiBuffer midi;

    for (int sample = 0; sample < buffer.getNumSamples(); ++sample)
    {
        const float value = 0.2f * std::sin(2.0f * static_cast<float>(pi) * 1000.0f * static_cast<float>(sample) / static_cast<float>(sampleRate));
        buffer.setSample(0, sample, value);
        buffer.setSample(1, sample, value);
    }

    auto dry = buffer;
    processor.processBlock(buffer, midi);
    float difference = 0.0f;

    for (int sample = 0; sample < buffer.getNumSamples(); ++sample)
        difference = std::max(difference, std::abs(buffer.getSample(0, sample) - dry.getSample(0, sample)));

    REQUIRE(difference > 0.01f);
}

TEST_CASE("Flat tilt slopes across its pivot")
{
    constexpr double sampleRate = 48000.0;
    lindir::LindirEQAudioProcessor processor;
    setBand(processor, 0, true, lindir::EqType::flatTilt, 1000.0f, 6.0f, lindir::butterworthQ, 12);
    prepare(processor, sampleRate, 256);

    const float atPivot = measureDb(processor, 1000.0, sampleRate);
    const float above = measureDb(processor, 2000.0, sampleRate);
    const float below = measureDb(processor, 500.0, sampleRate);
    const float further = measureDb(processor, 4000.0, sampleRate);

    REQUIRE(std::abs(atPivot) < 0.45f);
    REQUIRE(std::abs(atPivot - drawnDb(processor, 1000.0, sampleRate)) < 0.45f);
    REQUIRE(above > atPivot + 2.5f);
    REQUIRE(below < atPivot - 2.5f);
    REQUIRE(further > above + 2.0f);
    REQUIRE(std::abs((above - atPivot) - (atPivot - below)) < 1.5f);
}

TEST_CASE("Phase invert nulls against the dry signal")
{
    lindir::LindirEQAudioProcessor processor;
    *parameter<juce::AudioParameterBool>(processor, lindir::ParameterIDs::phaseInvert) = true;
    prepare(processor, 48000.0, 128);

    juce::AudioBuffer<float> buffer(2, 128);
    juce::MidiBuffer midi;

    for (int sample = 0; sample < buffer.getNumSamples(); ++sample)
    {
        const float value = 0.3f * std::sin(0.17f * static_cast<float>(sample));
        buffer.setSample(0, sample, value);
        buffer.setSample(1, sample, -0.4f * value);
    }

    auto dry = buffer;
    processor.processBlock(buffer, midi);

    for (int channel = 0; channel < 2; ++channel)
        for (int sample = 0; sample < buffer.getNumSamples(); ++sample)
            REQUIRE(std::abs(buffer.getSample(channel, sample) + dry.getSample(channel, sample)) < 1.0e-6f);
}

TEST_CASE("Gain scale multiplies every band gain")
{
    constexpr double sampleRate = 48000.0;
    lindir::LindirEQAudioProcessor processor;
    setBand(processor, 0, true, lindir::EqType::bell, 1000.0f, 6.0f, 1.0f, 12);
    *parameter<juce::AudioParameterFloat>(processor, lindir::ParameterIDs::gainScale) = 50.0f;
    prepare(processor, sampleRate, 256);

    const float heard = measureDb(processor, 1000.0, sampleRate);
    const float drawn = drawnDb(processor, 1000.0, sampleRate);
    REQUIRE(std::abs(heard - 3.0f) < 0.35f);
    REQUIRE(std::abs(heard - drawn) < 0.35f);

    *parameter<juce::AudioParameterFloat>(processor, lindir::ParameterIDs::gainScale) = 0.0f;
    REQUIRE(std::abs(measureDb(processor, 1000.0, sampleRate)) < 0.35f);
}

TEST_CASE("Note snap, display range, and band clipboard round-trip")
{
    const float spectrum[] = { -80.0f, -70.0f, -40.0f, -55.0f, -60.0f, -30.0f, -50.0f, -70.0f };
    const float click = lindir::spectrumBinHz(2, 8);
    REQUIRE(std::abs(lindir::nearestSpectrumPeakHz(spectrum, 8, click) - lindir::spectrumBinHz(2, 8)) < 0.1f);

    REQUIRE(std::abs(lindir::snapFrequencyToNote(440.0f) - 440.0f) < 0.05f);
    REQUIRE(std::abs(lindir::snapFrequencyToNote(400.0f) - 391.995f) < 0.05f);
    REQUIRE(lindir::noteNameForFrequency(261.626f).startsWith("C"));

    lindir::GraphMap map;
    map.left = 0.0f;
    map.right = 100.0f;
    map.top = 0.0f;
    map.bottom = 100.0f;
    map.visibleRangeDb = 6.0f;
    REQUIRE(std::abs(map.yForDb(6.0f) - map.top) < 0.01f);
    REQUIRE(std::abs(map.dbForY(map.yForDb(-3.0f)) - (-3.0f)) < 0.01f);
    REQUIRE(std::abs(lindir::scaledGainDb(6.0f, 0.5f) - 3.0f) < 0.001f);

    lindir::LindirEQAudioProcessor processor;
    setBand(processor, 0, true, lindir::EqType::bell, 440.0f, -2.5f, 1.4f, 24);
    const int selected[] = { 0 };
    const auto text = lindir::bandsToClipboard(processor.getState(), selected, 1);
    lindir::deleteBand(processor.getState(), 0);
    REQUIRE_FALSE(lindir::bandIsPlaced(processor.getState().bandTarget(0)));
    REQUIRE(lindir::pasteBandsFromClipboard(processor.getState(), text) == 1);
    const auto restored = processor.getState().bandTarget(0);
    REQUIRE(restored.enabled);
    REQUIRE(restored.type == lindir::EqType::bell);
    REQUIRE(std::abs(restored.frequencyHz - 440.0f) < 0.5f);
    REQUIRE(std::abs(restored.gainDb - (-2.5f)) < 0.02f);
    REQUIRE(std::abs(restored.q - 1.4f) < 0.02f);
}
