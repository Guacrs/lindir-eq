// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#include "PluginProcessor.h"
#include "UI/PluginEditor.h"

#include <catch2/catch_session.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <cstdlib>

namespace
{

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
    REQUIRE(processor.getTotalNumInputChannels() == channels);
    REQUIRE(processor.getTotalNumOutputChannels() == channels);
}

juce::AudioParameterFloat* outputGainParameter(lindir::LindirEQAudioProcessor& processor)
{
    auto* parameter = dynamic_cast<juce::AudioParameterFloat*>(
        processor.getState().apvts.getParameter(lindir::ParameterIDs::outputGain));
    REQUIRE(parameter != nullptr);
    return parameter;
}

juce::AudioParameterBool* bypassParameter(lindir::LindirEQAudioProcessor& processor)
{
    auto* parameter = dynamic_cast<juce::AudioParameterBool*>(processor.getBypassParameter());
    REQUIRE(parameter != nullptr);
    return parameter;
}

juce::AudioBuffer<float> makeSignal(int channels, int samples, float amplitude)
{
    juce::AudioBuffer<float> buffer(channels, samples);

    for (int channel = 0; channel < channels; ++channel)
    {
        auto* data = buffer.getWritePointer(channel);

        for (int sample = 0; sample < samples; ++sample)
        {
            const float phase = 0.017f * static_cast<float>(sample + channel * 13);
            data[sample] = amplitude * std::sin(phase);
        }
    }

    return buffer;
}

float maxAbsDiff(const juce::AudioBuffer<float>& left, const juce::AudioBuffer<float>& right)
{
    REQUIRE(left.getNumChannels() == right.getNumChannels());
    REQUIRE(left.getNumSamples() == right.getNumSamples());

    float difference = 0.0f;

    for (int channel = 0; channel < left.getNumChannels(); ++channel)
        for (int sample = 0; sample < left.getNumSamples(); ++sample)
            difference = std::max(difference, std::abs(left.getSample(channel, sample) - right.getSample(channel, sample)));

    return difference;
}

} // namespace

TEST_CASE("Output gain of +6 dB approximately doubles amplitude")
{
    lindir::LindirEQAudioProcessor processor;
    *outputGainParameter(processor) = 6.0f;
    prepare(processor, 2, 48000.0, 256);

    constexpr int numSamples = 256;
    auto output = makeSignal(2, numSamples, 0.2f);
    auto expected = output;
    const float linear = juce::Decibels::decibelsToGain(6.0f);

    for (int channel = 0; channel < expected.getNumChannels(); ++channel)
        juce::FloatVectorOperations::multiply(expected.getWritePointer(channel), linear, numSamples);

    juce::MidiBuffer midi;
    processor.processBlock(output, midi);

    REQUIRE(std::abs(linear - 2.0f) < 0.01f);
    REQUIRE(maxAbsDiff(output, expected) < 1.0e-4f);
}

TEST_CASE("Output gain of 0 dB nulls against the input")
{
    lindir::LindirEQAudioProcessor processor;
    *outputGainParameter(processor) = 0.0f;
    prepare(processor, 2, 48000.0, 256);

    const auto input = makeSignal(2, 256, 0.45f);
    auto output = input;
    juce::MidiBuffer midi;
    processor.processBlock(output, midi);

    REQUIRE(maxAbsDiff(output, input) == 0.0f);
}

TEST_CASE("Mono 0 dB nulls against the input")
{
    lindir::LindirEQAudioProcessor processor;
    *outputGainParameter(processor) = 0.0f;
    prepare(processor, 1, 44100.0, 128);

    const auto input = makeSignal(1, 128, 0.3f);
    auto output = input;
    juce::MidiBuffer midi;
    processor.processBlock(output, midi);

    REQUIRE(maxAbsDiff(output, input) == 0.0f);
}

TEST_CASE("Bypass nulls against the input")
{
    lindir::LindirEQAudioProcessor processor;
    *outputGainParameter(processor) = 24.0f;
    *bypassParameter(processor) = true;
    prepare(processor, 2, 48000.0, 256);

    const auto input = makeSignal(2, 256, 0.35f);
    auto output = input;
    juce::MidiBuffer midi;
    processor.processBlock(output, midi);

    REQUIRE(maxAbsDiff(output, input) == 0.0f);
    REQUIRE(processor.getBypassParameter() == processor.getState().apvts.getParameter(lindir::ParameterIDs::bypass));
}

TEST_CASE("State round-trips through getStateInformation")
{
    lindir::LindirEQAudioProcessor original;
    *outputGainParameter(original) = -12.5f;
    *bypassParameter(original) = true;

    juce::MemoryBlock stored;
    original.getStateInformation(stored);
    REQUIRE(stored.getSize() > 0);

    lindir::LindirEQAudioProcessor restored;
    restored.setStateInformation(stored.getData(), static_cast<int>(stored.getSize()));
    REQUIRE(std::abs(outputGainParameter(restored)->get() - (-12.5f)) < 1.0e-3f);
    REQUIRE(restored.getState().isBypassed());

    const char garbage[] = "not-a-plugin-state";
    restored.setStateInformation(nullptr, 0);
    restored.setStateInformation(garbage, static_cast<int>(sizeof(garbage)));
    REQUIRE(restored.getState().isBypassed());
    REQUIRE(std::abs(outputGainParameter(restored)->get() - (-12.5f)) < 1.0e-3f);

    prepare(restored, 2, 48000.0, 256);
    const auto input = makeSignal(2, 256, 0.25f);
    auto output = input;
    juce::MidiBuffer midi;
    restored.processBlock(output, midi);
    REQUIRE(maxAbsDiff(output, input) == 0.0f);

    juce::MemoryBlock storedAgain;
    restored.getStateInformation(storedAgain);
    lindir::LindirEQAudioProcessor third;
    third.setStateInformation(storedAgain.getData(), static_cast<int>(storedAgain.getSize()));
    *bypassParameter(third) = false;
    prepare(third, 2, 48000.0, 128);

    auto gained = makeSignal(2, 128, 0.2f);
    auto gainedExpected = gained;
    const float linear = juce::Decibels::decibelsToGain(outputGainParameter(third)->get());

    for (int channel = 0; channel < gainedExpected.getNumChannels(); ++channel)
        juce::FloatVectorOperations::multiply(gainedExpected.getWritePointer(channel), linear, gained.getNumSamples());

    third.processBlock(gained, midi);
    REQUIRE(std::abs(linear - juce::Decibels::decibelsToGain(-12.5f)) < 1.0e-3f);
    REQUIRE(maxAbsDiff(gained, gainedExpected) < 1.0e-4f);
}

TEST_CASE("Graphic editor constructs")
{
    lindir::LindirEQAudioProcessor processor;
    REQUIRE(processor.hasEditor());

    const std::unique_ptr<juce::AudioProcessorEditor> editor(processor.createEditor());
    REQUIRE(editor != nullptr);
    REQUIRE(editor->getWidth() == lindir::PluginEditor::editorWidth);
    REQUIRE(editor->getHeight() == lindir::PluginEditor::editorHeight);
}

TEST_CASE("Editor size round-trips with the session")
{
    lindir::LindirEQAudioProcessor processor;

    {
        const std::unique_ptr<juce::AudioProcessorEditor> editor(processor.createEditor());
        editor->setSize(1000, 640);
        REQUIRE(editor->getWidth() == 1000);
        REQUIRE(editor->getHeight() == 640);
    }

    const std::unique_ptr<juce::AudioProcessorEditor> again(processor.createEditor());
    REQUIRE(again->getWidth() == 1000);
    REQUIRE(again->getHeight() == 640);

    juce::MemoryBlock stored;
    processor.getStateInformation(stored);
    lindir::LindirEQAudioProcessor restored;
    restored.setStateInformation(stored.getData(), static_cast<int>(stored.getSize()));
    const std::unique_ptr<juce::AudioProcessorEditor> restoredEditor(restored.createEditor());
    REQUIRE(restoredEditor->getWidth() == 1000);
    REQUIRE(restoredEditor->getHeight() == 640);
}

TEST_CASE("Reported latency is zero")
{
    lindir::LindirEQAudioProcessor processor;
    REQUIRE(processor.getLatencySamples() == 0);

    prepare(processor, 2, 44100.0, 128);
    REQUIRE(processor.getLatencySamples() == 0);

    prepare(processor, 2, 96000.0, 1024);
    REQUIRE(processor.getLatencySamples() == 0);

    processor.reset();
    REQUIRE(processor.getLatencySamples() == 0);
}

TEST_CASE("Output gain changes are smoothed")
{
    lindir::LindirEQAudioProcessor processor;
    *outputGainParameter(processor) = 0.0f;
    prepare(processor, 2, 48000.0, 64);
    *outputGainParameter(processor) = 6.0f;

    constexpr int shortLength = 64;
    auto ramping = makeSignal(2, shortLength, 1.0f);

    for (int channel = 0; channel < ramping.getNumChannels(); ++channel)
        juce::FloatVectorOperations::fill(ramping.getWritePointer(channel), 0.5f, shortLength);

    juce::MidiBuffer midi;
    processor.processBlock(ramping, midi);

    const float target = 0.5f * juce::Decibels::decibelsToGain(6.0f);
    const float first = ramping.getSample(0, 0);
    const float last = ramping.getSample(0, shortLength - 1);

    REQUIRE(first > 0.5f);
    REQUIRE(first < target);
    REQUIRE(last > first);
    REQUIRE(last < target);

    const int longLength = static_cast<int>(48000.0 * lindir::OutputGain::rampSeconds) + 32;
    juce::AudioBuffer<float> settled(2, longLength);

    for (int channel = 0; channel < settled.getNumChannels(); ++channel)
        juce::FloatVectorOperations::fill(settled.getWritePointer(channel), 0.5f, longLength);

    processor.processBlock(settled, midi);
    REQUIRE(std::abs(settled.getSample(0, longLength - 1) - target) < 1.0e-4f);
}

int main(int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    return Catch::Session().run(argc, argv);
}
