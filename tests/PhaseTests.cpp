// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#include "DSP/NaturalPhase.h"
#include "DSP/ResponseCurve.h"
#include "PluginProcessor.h"

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <vector>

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

void setMode(lindir::LindirEQAudioProcessor& processor, lindir::ProcessingMode mode)
{
    *parameter<juce::AudioParameterChoice>(processor, lindir::ParameterIDs::processingMode) = static_cast<int>(mode);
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
            const double wet = static_cast<double>(buffer.getSample(0, sample));
            REQUIRE(std::isfinite(wet));
            inputEnergy += dry * dry;
            outputEnergy += wet * wet;
        }

        done += count;
    }

    REQUIRE(inputEnergy > 0.0);
    REQUIRE(outputEnergy > 0.0);
    return static_cast<float>(10.0 * std::log10(outputEnergy / inputEnergy));
}

float maxAbs(const juce::AudioBuffer<float>& buffer)
{
    float peak = 0.0f;

    for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
        for (int sample = 0; sample < buffer.getNumSamples(); ++sample)
        {
            const float value = buffer.getSample(channel, sample);
            REQUIRE(std::isfinite(value));
            peak = std::max(peak, std::abs(value));
        }

    return peak;
}

lindir::BandTarget makeTarget(lindir::EqType type, float frequency, float gain, float q, int slopeDb)
{
    lindir::BandTarget target;
    target.enabled = true;
    target.type = type;
    target.frequencyHz = frequency;
    target.gainDb = gain;
    target.q = q;
    target.slopeIndex = lindir::slopeIndexForDb(slopeDb);
    return target;
}

} // namespace

TEST_CASE("Linear phase stays a reserved hook and is not selectable")
{
    static_assert(static_cast<int>(lindir::ProcessingMode::linearPhase) == 2);
    static_assert(lindir::selectableProcessingModeCount == 2);
    static_assert(lindir::processingModeCount == 3);
    REQUIRE(lindir::latencySamplesForMode(lindir::ProcessingMode::linearPhase, 48000.0) == 0);
    REQUIRE(lindir::latencySamplesForMode(lindir::ProcessingMode::zeroLatency, 48000.0) == 0);

    lindir::LindirEQAudioProcessor processor;
    auto* choice = parameter<juce::AudioParameterChoice>(processor, lindir::ParameterIDs::processingMode);
    REQUIRE(choice->choices.size() == 2);
    REQUIRE(choice->isAutomatable());
    REQUIRE(choice->getCurrentValueAsText() == "Zero Latency");
}

TEST_CASE("Natural phase latency is a fixed function of sample rate")
{
    REQUIRE(lindir::naturalPhaseLatencySamples(44100.0) == 4);
    REQUIRE(lindir::naturalPhaseLatencySamples(48000.0) == 4);
    REQUIRE(lindir::naturalPhaseLatencySamples(96000.0) == 8);
    REQUIRE(lindir::naturalPhaseMagnitudeToleranceDb == 0.05f);
}

TEST_CASE("Zero Latency reports no delay and nulls the minimum-phase path")
{
    lindir::LindirEQAudioProcessor untouched;
    REQUIRE(untouched.getLatencySamples() == 0);
    prepare(untouched, 44100.0, 128);
    REQUIRE(untouched.getLatencySamples() == 0);
    prepare(untouched, 48000.0, 256);
    REQUIRE(untouched.getLatencySamples() == 0);
    untouched.reset();
    REQUIRE(untouched.getLatencySamples() == 0);

    lindir::LindirEQAudioProcessor explicitZero;
    setMode(explicitZero, lindir::ProcessingMode::zeroLatency);
    setBand(explicitZero, 0, true, lindir::EqType::bell, 1000.0f, 6.0f, 1.2f, 12);
    setBand(explicitZero, 1, true, lindir::EqType::lowCut, 120.0f, 0.0f, lindir::butterworthQ, 24);
    setBand(explicitZero, 2, true, lindir::EqType::highShelf, 8000.0f, 3.0f, 0.7f, 12);

    lindir::LindirEQAudioProcessor reference;
    setBand(reference, 0, true, lindir::EqType::bell, 1000.0f, 6.0f, 1.2f, 12);
    setBand(reference, 1, true, lindir::EqType::lowCut, 120.0f, 0.0f, lindir::butterworthQ, 24);
    setBand(reference, 2, true, lindir::EqType::highShelf, 8000.0f, 3.0f, 0.7f, 12);

    prepare(explicitZero, 48000.0, 128);
    prepare(reference, 48000.0, 128);
    REQUIRE(explicitZero.getLatencySamples() == 0);
    REQUIRE(reference.getLatencySamples() == 0);
    REQUIRE(explicitZero.getState().getProcessingMode() == lindir::ProcessingMode::zeroLatency);

    juce::MidiBuffer midi;
    juce::Random random(17);

    for (int block = 0; block < 8; ++block)
    {
        juce::AudioBuffer<float> left(2, 128);
        juce::AudioBuffer<float> right(2, 128);

        for (int channel = 0; channel < 2; ++channel)
            for (int sample = 0; sample < 128; ++sample)
            {
                const float value = (random.nextFloat() * 2.0f - 1.0f) * 0.25f;
                left.setSample(channel, sample, value);
                right.setSample(channel, sample, value);
            }

        explicitZero.processBlock(left, midi);
        reference.processBlock(right, midi);

        for (int channel = 0; channel < 2; ++channel)
            for (int sample = 0; sample < 128; ++sample)
                REQUIRE(left.getSample(channel, sample) == right.getSample(channel, sample));
    }
}

TEST_CASE("Natural Phase delays a flat signal by the reported latency")
{
    for (const double sampleRate : { 44100.0, 48000.0, 96000.0 })
    {
        lindir::LindirEQAudioProcessor processor;
        setMode(processor, lindir::ProcessingMode::naturalPhase);
        prepare(processor, sampleRate, 128);

        const int latency = lindir::naturalPhaseLatencySamples(sampleRate);
        REQUIRE(processor.getLatencySamples() == latency);
        REQUIRE(latency == (sampleRate < 50000.0 ? 4 : 8));

        juce::AudioBuffer<float> buffer(2, 64);
        buffer.clear();
        buffer.setSample(0, 0, 0.25f);
        buffer.setSample(1, 0, -0.4f);
        juce::MidiBuffer midi;
        processor.processBlock(buffer, midi);

        for (int sample = 0; sample < buffer.getNumSamples(); ++sample)
        {
            const float expectedLeft = sample == latency ? 0.25f : 0.0f;
            const float expectedRight = sample == latency ? -0.4f : 0.0f;
            REQUIRE(buffer.getSample(0, sample) == expectedLeft);
            REQUIRE(buffer.getSample(1, sample) == expectedRight);
        }

        processor.reset();
        REQUIRE(processor.getLatencySamples() == latency);
    }
}

TEST_CASE("Natural Phase keeps bell and shelf magnitude within the documented tolerance")
{
    constexpr double sampleRate = 48000.0;

    struct Shape
    {
        lindir::EqType type;
        float frequency;
        float gain;
        float q;
        int slope;
        double probeHz;
    };

    const Shape shapes[] = {
        { lindir::EqType::bell, 1000.0f, 6.0f, 1.1f, 12, 1000.0 },
        { lindir::EqType::lowShelf, 200.0f, 4.0f, lindir::butterworthQ, 12, 40.0 },
        { lindir::EqType::highShelf, 6000.0f, -3.0f, 0.8f, 12, 14000.0 },
    };

    for (const auto& shape : shapes)
    {
        lindir::LindirEQAudioProcessor minimum;
        lindir::LindirEQAudioProcessor natural;
        setBand(minimum, 0, true, shape.type, shape.frequency, shape.gain, shape.q, shape.slope);
        setBand(natural, 0, true, shape.type, shape.frequency, shape.gain, shape.q, shape.slope);
        setMode(natural, lindir::ProcessingMode::naturalPhase);
        prepare(minimum, sampleRate, 256);
        prepare(natural, sampleRate, 256);
        REQUIRE(minimum.getLatencySamples() == 0);
        REQUIRE(natural.getLatencySamples() == 4);

        const float minDb = measureDb(minimum, shape.probeHz, sampleRate, 12000, 8000);
        const float naturalDb = measureDb(natural, shape.probeHz, sampleRate, 12000, 8000);
        INFO(static_cast<int>(shape.type) << " min " << minDb << " natural " << naturalDb);
        REQUIRE(std::abs(naturalDb - minDb) <= lindir::naturalPhaseMagnitudeToleranceDb);
    }

    lindir::LindirEQAudioProcessor minCut;
    lindir::LindirEQAudioProcessor naturalCut;
    setBand(minCut, 0, true, lindir::EqType::lowCut, 6000.0f, 0.0f, lindir::butterworthQ, 96);
    setBand(naturalCut, 0, true, lindir::EqType::lowCut, 6000.0f, 0.0f, lindir::butterworthQ, 96);
    setMode(naturalCut, lindir::ProcessingMode::naturalPhase);
    prepare(minCut, sampleRate, 256);
    prepare(naturalCut, sampleRate, 256);
    const float minPass = measureDb(minCut, 14000.0, sampleRate, 16000, 8000);
    const float naturalPass = measureDb(naturalCut, 14000.0, sampleRate, 16000, 8000);
    INFO("low-cut passband min " << minPass << " natural " << naturalPass);
    REQUIRE(std::abs(naturalPass - minPass) < 0.1f);
}

TEST_CASE("Steep low cuts pick up the all-pass and bells do not")
{
    lindir::BandTarget bands[lindir::maxBands] {};

    for (const double sampleRate : { 44100.0, 48000.0 })
    {
        bands[0] = makeTarget(lindir::EqType::lowCut, 6000.0f, 0.0f, lindir::butterworthQ, 96);
        const auto cut = lindir::measureAnalogPhaseMatch(bands, lindir::maxBands, 1.0f, sampleRate);
        INFO(sampleRate << " raw " << cut.rawErrorDegrees << " corrected " << cut.correctedErrorDegrees
                        << " a " << cut.allpassA);
        REQUIRE(cut.allpassApplied);
        REQUIRE(cut.allpassA < -0.05f);
        REQUIRE(cut.correctedErrorDegrees < cut.rawErrorDegrees * 0.5f);
        REQUIRE(std::isfinite(cut.correctedErrorDegrees));
    }

    bands[0] = makeTarget(lindir::EqType::bell, 1000.0f, 6.0f, 1.0f, 12);
    const auto bell = lindir::measureAnalogPhaseMatch(bands, lindir::maxBands, 1.0f, 48000.0);
    REQUIRE_FALSE(bell.allpassApplied);
    REQUIRE(bell.correctedErrorDegrees <= bell.rawErrorDegrees + 0.05f);

    const auto designed = lindir::designBand(lindir::EqType::bell, 1000.0f, 6.0f, 1.0f, 0, 48000.0);
    REQUIRE(designed.svfCount > 0);
    const double omega = 2.0 * pi * 1000.0 / 48000.0;
    const double fromResponse = std::abs(lindir::phaseDetail::svfResponse(designed.svf[0], omega));
    const double fromCurve = lindir::svfMagnitude(designed.svf[0], 1000.0, 48000.0);
    REQUIRE(std::abs(fromResponse - fromCurve) < 1.0e-5);
}

TEST_CASE("Processing mode round-trips and a v0.5 session opens as Zero Latency")
{
    lindir::LindirEQAudioProcessor original;
    setMode(original, lindir::ProcessingMode::naturalPhase);
    setBand(original, 1, true, lindir::EqType::bell, 750.0f, -2.5f, 1.4f, 12);
    REQUIRE(parameter<juce::AudioParameterChoice>(original, lindir::ParameterIDs::processingMode)->isAutomatable());

    juce::MemoryBlock stored;
    original.getStateInformation(stored);
    lindir::LindirEQAudioProcessor restored;
    restored.setStateInformation(stored.getData(), static_cast<int>(stored.getSize()));
    REQUIRE(restored.getState().getProcessingMode() == lindir::ProcessingMode::naturalPhase);
    prepare(restored, 48000.0, 128);
    REQUIRE(restored.getLatencySamples() == 4);
    REQUIRE(std::abs(restored.getState().bandTarget(1).gainDb - (-2.5f)) < 0.05f);

    auto legacy = original.getState().copyState();

    for (int index = legacy.getNumChildren() - 1; index >= 0; --index)
        if (legacy.getChild(index).getProperty("id").toString() == lindir::ParameterIDs::processingMode)
            legacy.removeChild(index, nullptr);

    legacy.setProperty("schemaVersion", 6, nullptr);

    lindir::LindirEQAudioProcessor dirty;
    setMode(dirty, lindir::ProcessingMode::naturalPhase);
    setBand(dirty, 1, true, lindir::EqType::lowCut, 400.0f, 0.0f, 1.0f, 48);
    dirty.getState().replaceState(legacy);
    REQUIRE(dirty.getState().getProcessingMode() == lindir::ProcessingMode::zeroLatency);
    REQUIRE(dirty.getState().bandTarget(1).type == lindir::EqType::bell);

    lindir::LindirEQAudioProcessor reference;
    setBand(reference, 1, true, lindir::EqType::bell, dirty.getState().bandTarget(1).frequencyHz,
            dirty.getState().bandTarget(1).gainDb, dirty.getState().bandTarget(1).q, 12);
    prepare(dirty, 44100.0, 128);
    prepare(reference, 44100.0, 128);
    REQUIRE(dirty.getLatencySamples() == 0);

    juce::MidiBuffer midi;
    juce::Random random(3);

    for (int block = 0; block < 6; ++block)
    {
        juce::AudioBuffer<float> left(2, 128);
        juce::AudioBuffer<float> right(2, 128);

        for (int channel = 0; channel < 2; ++channel)
            for (int sample = 0; sample < 128; ++sample)
            {
                const float value = (random.nextFloat() * 2.0f - 1.0f) * 0.2f;
                left.setSample(channel, sample, value);
                right.setSample(channel, sample, value);
            }

        dirty.processBlock(left, midi);
        reference.processBlock(right, midi);

        for (int channel = 0; channel < 2; ++channel)
            for (int sample = 0; sample < 128; ++sample)
                REQUIRE(left.getSample(channel, sample) == right.getSample(channel, sample));
    }
}

TEST_CASE("Switching modes stays finite and Zero Latency settles bit-exact")
{
    constexpr double sampleRate = 48000.0;
    lindir::LindirEQAudioProcessor processor;
    setBand(processor, 0, true, lindir::EqType::lowCut, 6000.0f, 0.0f, lindir::butterworthQ, 96);
    prepare(processor, sampleRate, 128);
    juce::MidiBuffer midi;
    juce::Random random(11);

    auto renderNoise = [&] (int blocks)
    {
        float peak = 0.0f;

        for (int block = 0; block < blocks; ++block)
        {
            juce::AudioBuffer<float> buffer(2, 128);

            for (int channel = 0; channel < 2; ++channel)
                for (int sample = 0; sample < 128; ++sample)
                    buffer.setSample(channel, sample, (random.nextFloat() * 2.0f - 1.0f) * 0.25f);

            processor.processBlock(buffer, midi);
            peak = std::max(peak, maxAbs(buffer));
        }

        return peak;
    };

    REQUIRE(renderNoise(4) < 20.0f);
    setMode(processor, lindir::ProcessingMode::naturalPhase);
    REQUIRE(renderNoise(1) < 20.0f);
    REQUIRE(processor.getLatencySamples() == 4);
    REQUIRE(renderNoise(12) < 20.0f);
    setMode(processor, lindir::ProcessingMode::zeroLatency);
    REQUIRE(renderNoise(1) < 20.0f);
    REQUIRE(processor.getLatencySamples() == 0);
    REQUIRE(renderNoise(8) < 20.0f);
    setMode(processor, lindir::ProcessingMode::naturalPhase);
    REQUIRE(renderNoise(8) < 20.0f);

    float tail = 20.0f;

    for (int block = 0; block < 80; ++block)
    {
        juce::AudioBuffer<float> silence(2, 128);
        silence.clear();
        processor.processBlock(silence, midi);
        tail = maxAbs(silence);
        REQUIRE(tail < 20.0f);
    }

    REQUIRE(tail < 1.0e-3f);

    setBand(processor, 0, false, lindir::EqType::bell, 1000.0f, 0.0f, 1.0f, 12);
    setMode(processor, lindir::ProcessingMode::zeroLatency);

    const int wash = static_cast<int>(sampleRate * 0.5);
    juce::AudioBuffer<float> fading(2, wash);

    for (int sample = 0; sample < wash; ++sample)
    {
        fading.setSample(0, sample, 0.15f * std::sin(0.02f * static_cast<float>(sample)));
        fading.setSample(1, sample, -0.1f * std::sin(0.017f * static_cast<float>(sample)));
    }

    processor.processBlock(fading, midi);
    REQUIRE(processor.getLatencySamples() == 0);
    REQUIRE(maxAbs(fading) < 2.0f);

    juce::AudioBuffer<float> settled(2, 128);

    for (int sample = 0; sample < settled.getNumSamples(); ++sample)
    {
        settled.setSample(0, sample, 0.2f * std::sin(0.05f * static_cast<float>(sample)));
        settled.setSample(1, sample, 0.05f * static_cast<float>(sample));
    }

    auto expected = settled;
    processor.processBlock(settled, midi);

    for (int channel = 0; channel < 2; ++channel)
        for (int sample = 0; sample < settled.getNumSamples(); ++sample)
            REQUIRE(settled.getSample(channel, sample) == expected.getSample(channel, sample));
}

TEST_CASE("Sample-rate changes update the reported natural-phase latency")
{
    lindir::LindirEQAudioProcessor processor;
    setMode(processor, lindir::ProcessingMode::naturalPhase);
    prepare(processor, 44100.0, 64);
    REQUIRE(processor.getLatencySamples() == 4);

    juce::MidiBuffer midi;
    juce::AudioBuffer<float> buffer(2, 64);

    for (int sample = 0; sample < 64; ++sample)
    {
        buffer.setSample(0, sample, 0.2f * std::sin(0.1f * static_cast<float>(sample)));
        buffer.setSample(1, sample, buffer.getSample(0, sample));
    }

    processor.processBlock(buffer, midi);
    REQUIRE(maxAbs(buffer) < 2.0f);

    prepare(processor, 48000.0, 128);
    REQUIRE(processor.getLatencySamples() == 4);
    prepare(processor, 96000.0, 256);
    REQUIRE(processor.getLatencySamples() == 8);

    buffer.setSize(2, 32, false, false, true);

    for (int sample = 0; sample < 32; ++sample)
    {
        buffer.setSample(0, sample, 0.3f);
        buffer.setSample(1, sample, -0.2f);
    }

    processor.processBlock(buffer, midi);
    REQUIRE(maxAbs(buffer) < 2.0f);
    REQUIRE(processor.getLatencySamples() == 8);
}

TEST_CASE("Bypass in Natural Phase delays the dry signal by the reported latency")
{
    lindir::LindirEQAudioProcessor processor;
    setMode(processor, lindir::ProcessingMode::naturalPhase);
    *parameter<juce::AudioParameterFloat>(processor, lindir::ParameterIDs::outputGain) = 12.0f;
    *parameter<juce::AudioParameterBool>(processor, lindir::ParameterIDs::bypass) = true;
    prepare(processor, 48000.0, 32);
    REQUIRE(processor.getLatencySamples() == 4);

    juce::AudioBuffer<float> buffer(2, 32);

    for (int sample = 0; sample < 32; ++sample)
    {
        buffer.setSample(0, sample, 0.01f * static_cast<float>(sample + 1));
        buffer.setSample(1, sample, -0.02f * static_cast<float>(sample + 3));
    }

    auto dry = buffer;
    juce::MidiBuffer midi;
    processor.processBlock(buffer, midi);

    for (int channel = 0; channel < 2; ++channel)
    {
        for (int sample = 0; sample < 4; ++sample)
            REQUIRE(buffer.getSample(channel, sample) == 0.0f);

        for (int sample = 4; sample < 32; ++sample)
            REQUIRE(buffer.getSample(channel, sample) == dry.getSample(channel, sample - 4));
    }
}
