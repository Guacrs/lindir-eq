// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#include "PluginProcessor.h"
#include "UI/BandClipboard.h"
#include "UI/BandEdit.h"

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <vector>

namespace
{

constexpr double pi = 3.14159265358979323846;

void layout(lindir::LindirEQAudioProcessor& processor, int mainChannels, int sidechainChannels)
{
    juce::AudioProcessor::BusesLayout buses;
    const auto main = mainChannels == 1 ? juce::AudioChannelSet::mono() : juce::AudioChannelSet::stereo();
    buses.inputBuses.add(main);
    buses.inputBuses.add(sidechainChannels <= 0
                             ? juce::AudioChannelSet::disabled()
                             : (sidechainChannels == 1 ? juce::AudioChannelSet::mono() : juce::AudioChannelSet::stereo()));
    buses.outputBuses.add(main);
    REQUIRE(processor.setBusesLayout(buses));
    REQUIRE(processor.getMainBusNumInputChannels() == mainChannels);
    REQUIRE(processor.getMainBusNumOutputChannels() == mainChannels);
    REQUIRE(processor.isSidechainConnected() == (sidechainChannels > 0));
}

void prepare(lindir::LindirEQAudioProcessor& processor, int mainChannels, int sidechainChannels, double sampleRate)
{
    layout(processor, mainChannels, sidechainChannels);
    processor.setRateAndBufferSizeDetails(sampleRate, 64);
    processor.prepareToPlay(sampleRate, 64);
}

void setBell(lindir::LindirEQAudioProcessor& processor, float gain)
{
    auto parameter = [&] (const char* field) {
        return processor.getState().apvts.getParameter(lindir::ParameterIDs::bandId(0, field));
    };

    *dynamic_cast<juce::AudioParameterBool*>(parameter(lindir::ParameterIDs::enabled)) = true;
    *dynamic_cast<juce::AudioParameterChoice*>(parameter(lindir::ParameterIDs::type)) = static_cast<int>(lindir::EqType::bell);
    *dynamic_cast<juce::AudioParameterFloat*>(parameter(lindir::ParameterIDs::frequency)) = 1000.0f;
    *dynamic_cast<juce::AudioParameterFloat*>(parameter(lindir::ParameterIDs::gain)) = gain;
    *dynamic_cast<juce::AudioParameterFloat*>(parameter(lindir::ParameterIDs::q)) = 1.0f;
    *dynamic_cast<juce::AudioParameterChoice*>(parameter(lindir::ParameterIDs::slope)) = lindir::slopeIndexForDb(12);
}

float levelDb(lindir::LindirEQAudioProcessor& processor,
              float mainAmplitude,
              float sideAmplitude,
              double sideFrequency,
              int mainChannels,
              int sidechainChannels,
              int settle,
              int measure)
{
    const double sampleRate = 48000.0;
    const int total = settle + measure;
    const int bufferChannels = std::max(processor.getTotalNumInputChannels(), processor.getTotalNumOutputChannels());
    juce::AudioBuffer<float> buffer(bufferChannels, 64);
    juce::MidiBuffer midi;
    double mainPhase = 0.0;
    double sidePhase = 0.0;
    double energy = 0.0;
    int captured = 0;
    int done = 0;

    while (done < total)
    {
        const int count = std::min(64, total - done);
        buffer.clear();

        for (int sample = 0; sample < count; ++sample)
        {
            const float main = mainAmplitude * static_cast<float>(std::sin(mainPhase));
            const float side = sideAmplitude * static_cast<float>(std::sin(sidePhase));
            mainPhase += 2.0 * pi * 1000.0 / sampleRate;
            sidePhase += 2.0 * pi * sideFrequency / sampleRate;

            for (int channel = 0; channel < mainChannels; ++channel)
                buffer.setSample(channel, sample, main);

            for (int channel = 0; channel < sidechainChannels; ++channel)
                buffer.setSample(mainChannels + channel, sample, side);
        }

        juce::AudioBuffer<float> slice(buffer.getArrayOfWritePointers(), bufferChannels, count);
        processor.processBlock(slice, midi);

        for (int sample = 0; sample < count; ++sample)
        {
            if (done + sample < settle)
                continue;

            for (int channel = 0; channel < mainChannels; ++channel)
            {
                const float value = slice.getSample(channel, sample);
                REQUIRE(std::isfinite(value));
                energy += static_cast<double>(value) * static_cast<double>(value);
            }

            ++captured;
        }

        done += count;
    }

    REQUIRE(captured > 0);
    const double rms = std::sqrt(energy / static_cast<double>(captured * mainChannels));
    const double inputRms = static_cast<double>(mainAmplitude) / std::sqrt(2.0);
    REQUIRE(rms > 1.0e-8);
    return static_cast<float>(20.0 * std::log10(rms / inputRms));
}

} // namespace

TEST_CASE("Buses accept main layouts with and without a sidechain")
{
    lindir::LindirEQAudioProcessor processor;

    layout(processor, 2, 0);
    layout(processor, 1, 0);
    layout(processor, 2, 2);
    layout(processor, 1, 1);
    layout(processor, 2, 1);
    layout(processor, 1, 2);

    juce::AudioProcessor::BusesLayout mismatch;
    mismatch.inputBuses.add(juce::AudioChannelSet::stereo());
    mismatch.inputBuses.add(juce::AudioChannelSet::disabled());
    mismatch.outputBuses.add(juce::AudioChannelSet::mono());
    REQUIRE_FALSE(processor.isBusesLayoutSupported(mismatch));

    prepare(processor, 2, 2, 48000.0);
    juce::AudioBuffer<float> buffer(processor.getTotalNumInputChannels(), 32);
    buffer.clear();
    juce::MidiBuffer midi;
    processor.processBlock(buffer, midi);

    for (int channel = 0; channel < processor.getMainBusNumOutputChannels(); ++channel)
        for (int sample = 0; sample < buffer.getNumSamples(); ++sample)
            REQUIRE(std::isfinite(buffer.getSample(channel, sample)));

    prepare(processor, 1, 0, 48000.0);
    juce::AudioBuffer<float> mono(1, 32);
    mono.clear();
    processor.processBlock(mono, midi);
    REQUIRE(std::isfinite(mono.getSample(0, 0)));
}

TEST_CASE("External sidechain drives dynamic gain while the main input stays quiet")
{
    constexpr double sampleRate = 48000.0;
    constexpr float mainAmplitude = 0.02f;
    constexpr float sideAmplitude = 0.35f;

    lindir::LindirEQAudioProcessor external;
    setBell(external, 0.0f);
    lindir::setBandDynamics(external.getState(), 0, true, -30.0f, 6.0f, 5.0f, 80.0f);
    lindir::setBandTrigger(external.getState(), 0, true);
    prepare(external, 2, 2, sampleRate);

    lindir::LindirEQAudioProcessor boosted;
    setBell(boosted, 6.0f);
    prepare(boosted, 2, 0, sampleRate);

    const float driven = levelDb(external, mainAmplitude, sideAmplitude, 1000.0, 2, 2, 24000, 4800);
    const float staticDb = levelDb(boosted, mainAmplitude, 0.0f, 1000.0, 2, 0, 24000, 4800);
    REQUIRE(std::abs(driven - staticDb) < 0.45f);
    REQUIRE(std::abs(driven - 6.0f) < 0.55f);

    lindir::LindirEQAudioProcessor internal;
    setBell(internal, 0.0f);
    lindir::setBandDynamics(internal.getState(), 0, true, -30.0f, 6.0f, 5.0f, 80.0f);
    prepare(internal, 2, 2, sampleRate);
    const float ignored = levelDb(internal, mainAmplitude, sideAmplitude, 1000.0, 2, 2, 12000, 4800);
    REQUIRE(std::abs(ignored) < 0.35f);

    lindir::LindirEQAudioProcessor unplugged;
    setBell(unplugged, 0.0f);
    lindir::setBandDynamics(unplugged.getState(), 0, true, -24.0f, 6.0f, 5.0f, 40.0f);
    lindir::setBandTrigger(unplugged.getState(), 0, true);
    prepare(unplugged, 2, 0, sampleRate);
    const float open = levelDb(unplugged, 0.25f, 0.0f, 1000.0, 2, 0, 12000, 2400);
    REQUIRE(std::abs(open) < 0.4f);

    lindir::LindirEQAudioProcessor mono;
    setBell(mono, 0.0f);
    lindir::setBandDynamics(mono.getState(), 0, true, -30.0f, 6.0f, 5.0f, 80.0f);
    lindir::setBandTrigger(mono.getState(), 0, true);
    prepare(mono, 1, 1, sampleRate);
    const float monoDriven = levelDb(mono, mainAmplitude, sideAmplitude, 1000.0, 1, 1, 24000, 2400);
    REQUIRE(std::abs(monoDriven - 6.0f) < 0.55f);
}

TEST_CASE("Internal dynamics ignore a connected sidechain")
{
    constexpr double sampleRate = 48000.0;
    constexpr float amplitude = 0.2f;

    lindir::LindirEQAudioProcessor plain;
    setBell(plain, 0.0f);
    lindir::setBandDynamics(plain.getState(), 0, true, -20.0f, 6.0f, 5.0f, 80.0f);
    prepare(plain, 2, 0, sampleRate);

    lindir::LindirEQAudioProcessor withSidechain;
    setBell(withSidechain, 0.0f);
    lindir::setBandDynamics(withSidechain.getState(), 0, true, -20.0f, 6.0f, 5.0f, 80.0f);
    prepare(withSidechain, 2, 2, sampleRate);

    const float alone = levelDb(plain, amplitude, 0.0f, 80.0, 2, 0, 24000, 2400);
    const float beside = levelDb(withSidechain, amplitude, 0.4f, 80.0, 2, 2, 24000, 2400);
    REQUIRE(std::abs(alone - 6.0f) < 0.5f);
    REQUIRE(std::abs(beside - alone) < 0.35f);
}

TEST_CASE("Sidechain trigger and spectrum toggle recall, and an older session stays internal")
{
    lindir::LindirEQAudioProcessor original;
    setBell(original, -1.5f);
    lindir::setBandDynamics(original.getState(), 0, true, -22.0f, -8.0f, 12.0f, 160.0f);
    lindir::setBandTrigger(original.getState(), 0, true);
    *dynamic_cast<juce::AudioParameterBool*>(original.getState().apvts.getParameter(lindir::ParameterIDs::sidechainTrace)) = true;

    auto* trigger = dynamic_cast<juce::AudioParameterChoice*>(
        original.getState().apvts.getParameter(lindir::ParameterIDs::bandId(0, lindir::ParameterIDs::trigger)));
    REQUIRE(trigger != nullptr);
    REQUIRE(trigger->isAutomatable());
    REQUIRE(lindir::ParameterIDs::bandId(0, lindir::ParameterIDs::trigger) == "b01.trigger");

    juce::MemoryBlock stored;
    original.getStateInformation(stored);
    lindir::LindirEQAudioProcessor restored;
    restored.setStateInformation(stored.getData(), static_cast<int>(stored.getSize()));
    REQUIRE(restored.getState().bandTarget(0).dynamic.external);
    REQUIRE(restored.getState().isSidechainTraceEnabled());
    REQUIRE(std::abs(restored.getState().bandTarget(0).dynamic.rangeDb - (-8.0f)) < 0.05f);

    auto legacy = original.getState().copyState();

    for (int index = legacy.getNumChildren() - 1; index >= 0; --index)
    {
        const auto id = legacy.getChild(index).getProperty("id").toString();

        if (id.endsWith(".trigger") || id == lindir::ParameterIDs::sidechainTrace)
            legacy.removeChild(index, nullptr);
    }

    legacy.setProperty("schemaVersion", 6, nullptr);
    lindir::LindirEQAudioProcessor dirty;
    lindir::setBandTrigger(dirty.getState(), 0, true);
    *dynamic_cast<juce::AudioParameterBool*>(dirty.getState().apvts.getParameter(lindir::ParameterIDs::sidechainTrace)) = true;
    dirty.getState().replaceState(legacy);
    REQUIRE_FALSE(dirty.getState().bandTarget(0).dynamic.external);
    REQUIRE_FALSE(dirty.getState().isSidechainTraceEnabled());
    REQUIRE(dirty.getState().bandTarget(0).dynamic.enabled);

    const int index = 0;
    const juce::String text = lindir::bandsToClipboard(original.getState(), &index, 1);
    lindir::LindirEQAudioProcessor pasted;
    REQUIRE(lindir::pasteBandsFromClipboard(pasted.getState(), text) == 1);
    REQUIRE(pasted.getState().bandTarget(0).dynamic.external);
    REQUIRE(std::abs(pasted.getState().bandTarget(0).dynamic.rangeDb - (-8.0f)) < 0.05f);

    const juce::String withoutTrigger = "LINDIR-BANDS 1\nBell 1000.0000 0.0000 1.0000 12 1 Stereo 1 -24.0000 0.0000 10.0000 100.0000\n";
    lindir::LindirEQAudioProcessor olderPaste;
    REQUIRE(lindir::pasteBandsFromClipboard(olderPaste.getState(), withoutTrigger) == 1);
    REQUIRE_FALSE(olderPaste.getState().bandTarget(0).dynamic.external);
}
