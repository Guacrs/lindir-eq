// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#include "PluginProcessor.h"

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <cstring>

namespace
{

constexpr double pi = 3.14159265358979323846;

void prepare(lindir::LindirEQAudioProcessor& processor, double sampleRate, int blockSize, int channels = 2)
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

void setAuto(lindir::LindirEQAudioProcessor& processor, bool enabled)
{
    *parameter<juce::AudioParameterBool>(processor, lindir::ParameterIDs::autoGain) = enabled;
}

void setBand(lindir::LindirEQAudioProcessor& processor, int index, lindir::EqType type,
             float frequency, float gain, float q, int slopeDb)
{
    *parameter<juce::AudioParameterBool>(processor, lindir::ParameterIDs::bandId(index, lindir::ParameterIDs::enabled)) = true;
    *parameter<juce::AudioParameterChoice>(processor, lindir::ParameterIDs::bandId(index, lindir::ParameterIDs::type)) = static_cast<int>(type);
    *parameter<juce::AudioParameterFloat>(processor, lindir::ParameterIDs::bandId(index, lindir::ParameterIDs::frequency)) = frequency;
    *parameter<juce::AudioParameterFloat>(processor, lindir::ParameterIDs::bandId(index, lindir::ParameterIDs::gain)) = gain;
    *parameter<juce::AudioParameterFloat>(processor, lindir::ParameterIDs::bandId(index, lindir::ParameterIDs::q)) = q;
    *parameter<juce::AudioParameterChoice>(processor, lindir::ParameterIDs::bandId(index, lindir::ParameterIDs::slope)) = lindir::slopeIndexForDb(slopeDb);
}

lindir::BandTarget shelfTarget(float frequency, float gain)
{
    lindir::BandTarget band;
    band.enabled = true;
    band.type = lindir::EqType::highShelf;
    band.frequencyHz = frequency;
    band.gainDb = gain;
    band.q = lindir::butterworthQ;
    band.slopeIndex = lindir::slopeIndexForDb(12);
    return band;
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
            const double wet = static_cast<double>(buffer.getSample(0, sample));
            inputEnergy += dry * dry;
            outputEnergy += wet * wet;
        }

        done += count;
    }

    REQUIRE(inputEnergy > 0.0);
    return static_cast<float>(10.0 * std::log10(outputEnergy / inputEnergy));
}

} // namespace

TEST_CASE("Auto gain is off by default, automatable, and recalled")
{
    lindir::LindirEQAudioProcessor processor;
    auto* toggle = parameter<juce::AudioParameterBool>(processor, lindir::ParameterIDs::autoGain);
    REQUIRE_FALSE(processor.getState().isAutoGainEnabled());
    REQUIRE(toggle->isAutomatable());
    REQUIRE(std::strcmp(lindir::ParameterIDs::autoGain, "autoGain") == 0);

    setAuto(processor, true);
    setBand(processor, 0, lindir::EqType::bell, 1000.0f, 6.0f, 1.0f, 12);
    juce::MemoryBlock stored;
    processor.getStateInformation(stored);

    lindir::LindirEQAudioProcessor restored;
    restored.setStateInformation(stored.getData(), static_cast<int>(stored.getSize()));
    REQUIRE(restored.getState().isAutoGainEnabled());
    REQUIRE(restored.getState().bandTarget(0).enabled);
    REQUIRE(std::abs(restored.getState().bandTarget(0).gainDb - 6.0f) < 0.05f);

    auto legacy = processor.getState().copyState();

    for (int index = legacy.getNumChildren() - 1; index >= 0; --index)
        if (legacy.getChild(index).getProperty("id").toString() == lindir::ParameterIDs::autoGain)
            legacy.removeChild(index, nullptr);

    legacy.setProperty("schemaVersion", 9, nullptr);
    lindir::LindirEQAudioProcessor opened;
    setAuto(opened, true);
    opened.getState().replaceState(legacy);
    REQUIRE_FALSE(opened.getState().isAutoGainEnabled());
    REQUIRE(std::abs(opened.getState().bandTarget(0).gainDb - 6.0f) < 0.05f);
}

TEST_CASE("Auto gain off leaves the previous bell level, and a boost is pulled back within a bound")
{
    constexpr double sampleRate = 48000.0;

    lindir::LindirEQAudioProcessor flat;
    setAuto(flat, false);
    prepare(flat, sampleRate, 256);
    const auto dry = []
    {
        juce::AudioBuffer<float> buffer(2, 256);

        for (int sample = 0; sample < buffer.getNumSamples(); ++sample)
        {
            const float value = 0.2f * std::sin(0.07f * static_cast<float>(sample));
            buffer.setSample(0, sample, value);
            buffer.setSample(1, sample, value);
        }

        return buffer;
    }();
    auto wet = dry;
    juce::MidiBuffer midi;
    flat.processBlock(wet, midi);

    for (int channel = 0; channel < dry.getNumChannels(); ++channel)
        for (int sample = 0; sample < dry.getNumSamples(); ++sample)
            REQUIRE(wet.getSample(channel, sample) == dry.getSample(channel, sample));

    lindir::LindirEQAudioProcessor bellOff;
    setAuto(bellOff, false);
    setBand(bellOff, 0, lindir::EqType::bell, 1000.0f, 6.0f, 1.0f, 12);
    prepare(bellOff, sampleRate, 256);
    const float bellDb = measureDb(bellOff, 1000.0, sampleRate);
    REQUIRE(std::abs(bellDb - 6.0f) < 0.25f);

    const auto curve = shelfTarget(80.0f, 12.0f);
    const float makeup = lindir::autoGainMakeupDb(&curve, 1, sampleRate, 1.0f);
    REQUIRE(makeup < -1.0f);
    REQUIRE(makeup >= -lindir::autoGainMakeupLimitDb);

    lindir::LindirEQAudioProcessor shelfOff;
    setAuto(shelfOff, false);
    setBand(shelfOff, 0, lindir::EqType::highShelf, 80.0f, 12.0f, lindir::butterworthQ, 12);
    prepare(shelfOff, sampleRate, 256);

    lindir::LindirEQAudioProcessor shelfOn;
    setAuto(shelfOn, true);
    setBand(shelfOn, 0, lindir::EqType::highShelf, 80.0f, 12.0f, lindir::butterworthQ, 12);
    prepare(shelfOn, sampleRate, 256);

    const float offDb = measureDb(shelfOff, 4000.0, sampleRate);
    const float onDb = measureDb(shelfOn, 4000.0, sampleRate);
    REQUIRE(std::abs(shelfOn.getAutoGainDecibels() - makeup) < 0.05f);
    REQUIRE(onDb < offDb - 1.0f);
    REQUIRE(onDb > offDb - lindir::autoGainMakeupLimitDb);
    REQUIRE(std::abs((onDb - offDb) - makeup) < 0.4f);

    *parameter<juce::AudioParameterFloat>(shelfOn, lindir::ParameterIDs::outputGain) = 6.0f;
    shelfOn.prepareToPlay(sampleRate, 256);
    const float trimmed = measureDb(shelfOn, 4000.0, sampleRate);
    REQUIRE(std::abs((trimmed - onDb) - 6.0f) < 0.4f);
}

TEST_CASE("Auto gain ramps instead of stepping when it is enabled")
{
    constexpr double sampleRate = 48000.0;
    constexpr int blockSize = 64;
    lindir::LindirEQAudioProcessor processor;
    setAuto(processor, false);
    setBand(processor, 0, lindir::EqType::highShelf, 80.0f, 12.0f, lindir::butterworthQ, 12);
    prepare(processor, sampleRate, blockSize);

    const auto curve = shelfTarget(80.0f, 12.0f);
    const float makeup = lindir::autoGainMakeupDb(&curve, 1, sampleRate, 1.0f);
    const float makeupLinear = juce::Decibels::decibelsToGain(makeup);
    juce::MidiBuffer midi;
    float baseline = 0.0f;

    for (int block = 0; block < 160; ++block)
    {
        juce::AudioBuffer<float> buffer(2, blockSize);

        for (int channel = 0; channel < 2; ++channel)
            juce::FloatVectorOperations::fill(buffer.getWritePointer(channel), 0.25f, blockSize);

        processor.processBlock(buffer, midi);
        baseline = buffer.getSample(0, blockSize - 1);
    }

    setAuto(processor, true);
    juce::AudioBuffer<float> firstBlock(2, blockSize);

    for (int channel = 0; channel < 2; ++channel)
        juce::FloatVectorOperations::fill(firstBlock.getWritePointer(channel), 0.25f, blockSize);

    processor.processBlock(firstBlock, midi);
    const float first = firstBlock.getSample(0, 0);
    const float target = baseline * makeupLinear;
    REQUIRE(std::abs(first - baseline) < std::abs(target - baseline) * 0.25f);
    REQUIRE((first - baseline) * (target - baseline) > 0.0f);

    const int tail = static_cast<int>(sampleRate * lindir::AutoGain::rampSeconds) + blockSize;
    juce::AudioBuffer<float> settled(2, tail);

    for (int channel = 0; channel < 2; ++channel)
        juce::FloatVectorOperations::fill(settled.getWritePointer(channel), 0.25f, tail);

    processor.processBlock(settled, midi);
    REQUIRE(std::abs(settled.getSample(0, tail - 1) - target) < 2.0e-3f);
}

TEST_CASE("Output meter peak matches a full-scale tone")
{
    constexpr double sampleRate = 48000.0;
    lindir::LindirEQAudioProcessor processor;
    prepare(processor, sampleRate, 256);

    constexpr int numSamples = 256;
    juce::AudioBuffer<float> buffer(2, numSamples);
    float expectedLeft = 0.0f;
    float expectedRight = 0.0f;

    for (int sample = 0; sample < numSamples; ++sample)
    {
        const float cycle = std::sin(2.0 * pi * static_cast<double>(sample) / 64.0);
        const float left = cycle;
        const float right = 0.5f * cycle;
        buffer.setSample(0, sample, left);
        buffer.setSample(1, sample, right);
        expectedLeft = std::max(expectedLeft, std::abs(left));
        expectedRight = std::max(expectedRight, std::abs(right));
    }

    juce::MidiBuffer midi;
    processor.processBlock(buffer, midi);
    const auto full = processor.getOutputMeter();
    REQUIRE(full.channels == 2);
    REQUIRE(std::abs(full.blockPeak[0] - expectedLeft) < 1.0e-5f);
    REQUIRE(std::abs(full.heldPeak[0] - expectedLeft) < 1.0e-5f);
    REQUIRE(std::abs(full.blockPeak[1] - expectedRight) < 1.0e-5f);
    REQUIRE(std::abs(full.heldPeak[1] - expectedRight) < 1.0e-5f);
    REQUIRE(std::abs(juce::Decibels::gainToDecibels(full.heldPeak[0]) - juce::Decibels::gainToDecibels(expectedLeft)) < 0.05f);
    REQUIRE(std::abs(juce::Decibels::gainToDecibels(expectedLeft)) < 0.05f);

    juce::AudioBuffer<float> quieter(2, numSamples);

    for (int sample = 0; sample < numSamples; ++sample)
    {
        const float cycle = 0.25f * std::sin(2.0 * pi * static_cast<double>(sample) / 64.0);
        quieter.setSample(0, sample, cycle);
        quieter.setSample(1, sample, cycle);
    }

    processor.processBlock(quieter, midi);
    const auto held = processor.getOutputMeter();
    REQUIRE(std::abs(held.heldPeak[0] - expectedLeft) < 1.0e-5f);
    REQUIRE(held.blockPeak[0] < expectedLeft * 0.5f);

    processor.resetOutputPeakHold();
    processor.processBlock(quieter, midi);
    const auto reset = processor.getOutputMeter();
    float quietPeak = 0.0f;

    for (int sample = 0; sample < numSamples; ++sample)
        quietPeak = std::max(quietPeak, std::abs(quieter.getSample(0, sample)));

    REQUIRE(std::abs(reset.heldPeak[0] - quietPeak) < 1.0e-5f);
    REQUIRE(std::abs(reset.heldPeak[1] - quietPeak) < 1.0e-5f);
    REQUIRE(reset.heldPeak[0] < expectedLeft * 0.5f);

    lindir::LindirEQAudioProcessor mono;
    prepare(mono, sampleRate, 128, 1);
    juce::AudioBuffer<float> one(1, 128);
    one.clear();
    one.setSample(0, 32, 1.0f);
    mono.processBlock(one, midi);
    const auto monoReading = mono.getOutputMeter();
    REQUIRE(monoReading.channels == 1);
    REQUIRE(std::abs(monoReading.heldPeak[0] - 1.0f) < 1.0e-5f);
    REQUIRE(std::abs(juce::Decibels::gainToDecibels(monoReading.heldPeak[0])) < 0.05f);
}

TEST_CASE("Auto gain on a +6 dB high shelf stays inside the preview windows")
{
    constexpr double sampleRate = 48000.0;
    const auto curve = shelfTarget(400.0f, 6.0f);
    const float makeup = lindir::autoGainMakeupDb(&curve, 1, sampleRate, 1.0f);
    REQUIRE(makeup < -3.0f);
    REQUIRE(makeup > -6.0f);

    lindir::LindirEQAudioProcessor processor;
    setAuto(processor, true);
    setBand(processor, 0, lindir::EqType::highShelf, 400.0f, 6.0f, lindir::butterworthQ, 12);
    prepare(processor, sampleRate, 256);
    const float low = measureDb(processor, 100.0, sampleRate);
    const float high = measureDb(processor, 8000.0, sampleRate);
    REQUIRE(low > -5.0f);
    REQUIRE(low < -3.3f);
    REQUIRE(high > 0.9f);
    REQUIRE(high < 2.7f);
}
