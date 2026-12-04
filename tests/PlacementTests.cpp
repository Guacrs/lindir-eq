// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#include "PluginProcessor.h"
#include "UI/BandClipboard.h"

#include <catch2/catch_test_macros.hpp>

#include <cmath>

namespace
{

constexpr double pi = 3.14159265358979323846;

void prepare(lindir::LindirEQAudioProcessor& processor, int channels, double sampleRate, int blockSize)
{
    juce::AudioProcessor::BusesLayout layout;
    const auto set = channels == 1 ? juce::AudioChannelSet::mono() : juce::AudioChannelSet::stereo();
    layout.inputBuses.add(set);
    layout.inputBuses.add(juce::AudioChannelSet::disabled());
    layout.outputBuses.add(set);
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

void setBell(lindir::LindirEQAudioProcessor& processor, float gain, lindir::StereoPlacement placement)
{
    *parameter<juce::AudioParameterBool>(processor, lindir::ParameterIDs::bandId(0, lindir::ParameterIDs::enabled)) = true;
    *parameter<juce::AudioParameterChoice>(processor, lindir::ParameterIDs::bandId(0, lindir::ParameterIDs::type)) = static_cast<int>(lindir::EqType::bell);
    *parameter<juce::AudioParameterFloat>(processor, lindir::ParameterIDs::bandId(0, lindir::ParameterIDs::frequency)) = 1000.0f;
    *parameter<juce::AudioParameterFloat>(processor, lindir::ParameterIDs::bandId(0, lindir::ParameterIDs::gain)) = gain;
    *parameter<juce::AudioParameterFloat>(processor, lindir::ParameterIDs::bandId(0, lindir::ParameterIDs::q)) = 1.0f;
    *parameter<juce::AudioParameterChoice>(processor, lindir::ParameterIDs::bandId(0, lindir::ParameterIDs::slope)) = lindir::slopeIndexForDb(12);
    lindir::setBandPlacement(processor.getState(), 0, placement);
}

void render(lindir::LindirEQAudioProcessor& processor, juce::AudioBuffer<float>& buffer)
{
    juce::MidiBuffer midi;
    processor.processBlock(buffer, midi);
}

bool allFinite(const juce::AudioBuffer<float>& buffer)
{
    for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
        for (int sample = 0; sample < buffer.getNumSamples(); ++sample)
            if (! std::isfinite(buffer.getSample(channel, sample)))
                return false;

    return true;
}

} // namespace

TEST_CASE("A left-only band leaves the right channel untouched")
{
    lindir::LindirEQAudioProcessor processor;
    setBell(processor, 6.0f, lindir::StereoPlacement::left);
    prepare(processor, 2, 48000.0, 256);

    juce::AudioBuffer<float> buffer(2, 256);

    for (int sample = 0; sample < buffer.getNumSamples(); ++sample)
    {
        const float phase = 0.13f * static_cast<float>(sample);
        buffer.setSample(0, sample, 0.2f * std::sin(phase));
        buffer.setSample(1, sample, 0.15f * std::cos(phase));
    }

    auto dry = buffer;
    render(processor, buffer);

    for (int sample = 0; sample < buffer.getNumSamples(); ++sample)
        REQUIRE(buffer.getSample(1, sample) == dry.getSample(1, sample));

    float leftDifference = 0.0f;

    for (int sample = 0; sample < buffer.getNumSamples(); ++sample)
        leftDifference = std::max(leftDifference, std::abs(buffer.getSample(0, sample) - dry.getSample(0, sample)));

    REQUIRE(leftDifference > 0.01f);
}

TEST_CASE("A right-only band leaves the left channel untouched")
{
    lindir::LindirEQAudioProcessor processor;
    setBell(processor, 6.0f, lindir::StereoPlacement::right);
    prepare(processor, 2, 48000.0, 256);

    juce::AudioBuffer<float> buffer(2, 256);

    for (int sample = 0; sample < buffer.getNumSamples(); ++sample)
    {
        const float phase = 0.13f * static_cast<float>(sample);
        buffer.setSample(0, sample, 0.2f * std::sin(phase));
        buffer.setSample(1, sample, -0.12f * std::sin(phase));
    }

    auto dry = buffer;
    render(processor, buffer);

    for (int sample = 0; sample < buffer.getNumSamples(); ++sample)
        REQUIRE(buffer.getSample(0, sample) == dry.getSample(0, sample));

    float rightDifference = 0.0f;

    for (int sample = 0; sample < buffer.getNumSamples(); ++sample)
        rightDifference = std::max(rightDifference, std::abs(buffer.getSample(1, sample) - dry.getSample(1, sample)));

    REQUIRE(rightDifference > 0.01f);
}

TEST_CASE("A mid-only boost leaves the side component unchanged")
{
    lindir::LindirEQAudioProcessor processor;
    setBell(processor, 6.0f, lindir::StereoPlacement::mid);
    prepare(processor, 2, 48000.0, 512);

    juce::AudioBuffer<float> buffer(2, 512);

    for (int sample = 0; sample < buffer.getNumSamples(); ++sample)
    {
        const float tone = 0.2f * std::sin(2.0f * static_cast<float>(pi) * 1000.0f * static_cast<float>(sample) / 48000.0f);
        buffer.setSample(0, sample, tone + 0.05f);
        buffer.setSample(1, sample, -tone + 0.02f);
    }

    auto dry = buffer;
    render(processor, buffer);
    REQUIRE(allFinite(buffer));

    float sideError = 0.0f;
    float midDifference = 0.0f;

    for (int sample = 0; sample < buffer.getNumSamples(); ++sample)
    {
        const float drySide = dry.getSample(0, sample) - dry.getSample(1, sample);
        const float wetSide = buffer.getSample(0, sample) - buffer.getSample(1, sample);
        const float dryMid = dry.getSample(0, sample) + dry.getSample(1, sample);
        const float wetMid = buffer.getSample(0, sample) + buffer.getSample(1, sample);
        sideError = std::max(sideError, std::abs(wetSide - drySide));
        midDifference = std::max(midDifference, std::abs(wetMid - dryMid));
    }

    REQUIRE(sideError < 1.0e-5f);
    REQUIRE(midDifference > 0.01f);
}

TEST_CASE("A side-only boost leaves the mid component unchanged")
{
    lindir::LindirEQAudioProcessor processor;
    setBell(processor, 6.0f, lindir::StereoPlacement::side);
    prepare(processor, 2, 48000.0, 512);

    juce::AudioBuffer<float> buffer(2, 512);

    for (int sample = 0; sample < buffer.getNumSamples(); ++sample)
    {
        const float tone = 0.2f * std::sin(2.0f * static_cast<float>(pi) * 1000.0f * static_cast<float>(sample) / 48000.0f);
        buffer.setSample(0, sample, 0.08f + tone);
        buffer.setSample(1, sample, 0.08f - tone);
    }

    auto dry = buffer;
    render(processor, buffer);
    REQUIRE(allFinite(buffer));

    float midError = 0.0f;
    float sideDifference = 0.0f;

    for (int sample = 0; sample < buffer.getNumSamples(); ++sample)
    {
        const float dryMid = dry.getSample(0, sample) + dry.getSample(1, sample);
        const float wetMid = buffer.getSample(0, sample) + buffer.getSample(1, sample);
        const float drySide = dry.getSample(0, sample) - dry.getSample(1, sample);
        const float wetSide = buffer.getSample(0, sample) - buffer.getSample(1, sample);
        midError = std::max(midError, std::abs(wetMid - dryMid));
        sideDifference = std::max(sideDifference, std::abs(wetSide - drySide));
    }

    REQUIRE(midError < 1.0e-5f);
    REQUIRE(sideDifference > 0.01f);
}

TEST_CASE("Stereo placement still boosts both channels together")
{
    lindir::LindirEQAudioProcessor processor;
    setBell(processor, 6.0f, lindir::StereoPlacement::stereo);
    prepare(processor, 2, 48000.0, 256);

    juce::AudioBuffer<float> buffer(2, 256);

    for (int sample = 0; sample < buffer.getNumSamples(); ++sample)
    {
        const float tone = 0.1f * std::sin(0.2f * static_cast<float>(sample));
        buffer.setSample(0, sample, tone);
        buffer.setSample(1, sample, tone);
    }

    render(processor, buffer);

    for (int sample = 0; sample < buffer.getNumSamples(); ++sample)
        REQUIRE(std::abs(buffer.getSample(0, sample) - buffer.getSample(1, sample)) < 1.0e-6f);
}

TEST_CASE("Mono placement stays finite and still filters")
{
    lindir::LindirEQAudioProcessor processor;
    setBell(processor, 6.0f, lindir::StereoPlacement::side);
    prepare(processor, 1, 48000.0, 256);

    juce::AudioBuffer<float> buffer(1, 256);
    double dryEnergy = 0.0;
    double wetEnergy = 0.0;

    for (int sample = 0; sample < buffer.getNumSamples(); ++sample)
    {
        const float tone = 0.2f * std::sin(2.0f * static_cast<float>(pi) * 1000.0f * static_cast<float>(sample) / 48000.0f);
        buffer.setSample(0, sample, tone);
        dryEnergy += static_cast<double>(tone) * static_cast<double>(tone);
    }

    render(processor, buffer);
    REQUIRE(allFinite(buffer));

    for (int sample = 0; sample < buffer.getNumSamples(); ++sample)
    {
        const float value = buffer.getSample(0, sample);
        wetEnergy += static_cast<double>(value) * static_cast<double>(value);
    }

    REQUIRE(wetEnergy > dryEnergy * 1.5);
}

TEST_CASE("Placement is saved, recalled, and pasted")
{
    lindir::LindirEQAudioProcessor processor;
    setBell(processor, -3.0f, lindir::StereoPlacement::left);
    lindir::setBandPlacement(processor.getState(), 1, lindir::StereoPlacement::side);
    REQUIRE(processor.getState().bandTarget(0).placement == lindir::StereoPlacement::left);

    juce::MemoryBlock stored;
    processor.getStateInformation(stored);
    lindir::LindirEQAudioProcessor restored;
    restored.setStateInformation(stored.getData(), static_cast<int>(stored.getSize()));
    REQUIRE(restored.getState().bandTarget(0).placement == lindir::StereoPlacement::left);
    REQUIRE(restored.getState().bandTarget(1).placement == lindir::StereoPlacement::side);

    const int selected[] = { 0 };
    const auto text = lindir::bandsToClipboard(processor.getState(), selected, 1);
    REQUIRE(text.contains("Left"));
    lindir::deleteBand(processor.getState(), 0);
    REQUIRE(lindir::pasteBandsFromClipboard(processor.getState(), text) == 1);
    REQUIRE(processor.getState().bandTarget(0).placement == lindir::StereoPlacement::left);
}
