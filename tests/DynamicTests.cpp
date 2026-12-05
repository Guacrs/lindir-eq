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

void setDynamics(lindir::LindirEQAudioProcessor& processor, int index, bool enabled, float thresholdDb,
                 float rangeDb, float attackMs, float releaseMs)
{
    lindir::setBandDynamics(processor.getState(), index, enabled, thresholdDb, rangeDb, attackMs, releaseMs);
}

void renderTone(lindir::LindirEQAudioProcessor& processor, double frequency, double sampleRate,
                float amplitude, int sampleCount, std::vector<float>* captured, double& phase)
{
    constexpr int blockSize = 64;
    juce::MidiBuffer midi;
    int done = 0;

    while (done < sampleCount)
    {
        const int count = std::min(blockSize, sampleCount - done);
        juce::AudioBuffer<float> buffer(2, count);

        for (int sample = 0; sample < count; ++sample)
        {
            const float value = amplitude * static_cast<float>(std::sin(phase));
            phase += 2.0 * pi * frequency / sampleRate;
            buffer.setSample(0, sample, value);
            buffer.setSample(1, sample, value);
        }

        processor.processBlock(buffer, midi);

        if (captured != nullptr)
        {
            captured->reserve(captured->size() + static_cast<std::size_t>(count));

            for (int sample = 0; sample < count; ++sample)
                captured->push_back(buffer.getSample(0, sample));
        }

        done += count;
    }
}

float windowDb(const std::vector<float>& samples, int centre, int halfWidth, float amplitude)
{
    const int start = std::max(0, centre - halfWidth);
    const int end = std::min(static_cast<int>(samples.size()), centre + halfWidth);
    REQUIRE(end > start);
    double energy = 0.0;

    for (int index = start; index < end; ++index)
        energy += static_cast<double>(samples[static_cast<std::size_t>(index)])
                * static_cast<double>(samples[static_cast<std::size_t>(index)]);

    const double rms = std::sqrt(energy / static_cast<double>(end - start));
    const double inputRms = static_cast<double>(amplitude) / std::sqrt(2.0);
    REQUIRE(rms > 1.0e-8);
    return static_cast<float>(20.0 * std::log10(rms / inputRms));
}

float levelOf(lindir::LindirEQAudioProcessor& processor, double frequency, double sampleRate,
              float amplitude, int settleSamples, int measureSamples)
{
    double phase = 0.0;
    renderTone(processor, frequency, sampleRate, amplitude, settleSamples, nullptr, phase);
    std::vector<float> captured;
    renderTone(processor, frequency, sampleRate, amplitude, measureSamples, &captured, phase);
    return windowDb(captured, static_cast<int>(captured.size()) / 2, 240, amplitude);
}

float maxDifference(lindir::LindirEQAudioProcessor& left, lindir::LindirEQAudioProcessor& right,
                    double frequency, double sampleRate, float amplitude, int sampleCount)
{
    constexpr int blockSize = 64;
    juce::MidiBuffer midi;
    double phase = 0.0;
    float worst = 0.0f;
    int done = 0;

    while (done < sampleCount)
    {
        const int count = std::min(blockSize, sampleCount - done);
        juce::AudioBuffer<float> a(2, count);
        juce::AudioBuffer<float> b(2, count);

        for (int sample = 0; sample < count; ++sample)
        {
            const float value = amplitude * static_cast<float>(std::sin(phase));
            phase += 2.0 * pi * frequency / sampleRate;
            a.setSample(0, sample, value);
            a.setSample(1, sample, value);
            b.setSample(0, sample, value);
            b.setSample(1, sample, value);
        }

        left.processBlock(a, midi);
        right.processBlock(b, midi);

        for (int channel = 0; channel < 2; ++channel)
        {
            for (int sample = 0; sample < count; ++sample)
            {
                const float delta = std::abs(a.getSample(channel, sample) - b.getSample(channel, sample));
                worst = std::max(worst, delta);
            }
        }

        done += count;
    }

    return worst;
}

} // namespace

TEST_CASE("Dynamic bell reaches its range above threshold and stays static below it")
{
    constexpr double sampleRate = 48000.0;
    constexpr float amplitude = 0.2f;

    lindir::LindirEQAudioProcessor hot;
    setBand(hot, 0, true, lindir::EqType::bell, 1000.0f, 0.0f, 1.0f, 12);
    setDynamics(hot, 0, true, -40.0f, 6.0f, 5.0f, 80.0f);
    prepare(hot, sampleRate, 64);

    lindir::LindirEQAudioProcessor boosted;
    setBand(boosted, 0, true, lindir::EqType::bell, 1000.0f, 6.0f, 1.0f, 12);
    prepare(boosted, sampleRate, 64);

    const float hotDb = levelOf(hot, 1000.0, sampleRate, amplitude, 24000, 4800);
    const float staticDb = levelOf(boosted, 1000.0, sampleRate, amplitude, 24000, 4800);
    REQUIRE(std::abs(hotDb - staticDb) < 0.35f);
    REQUIRE(std::abs(hotDb - 6.0f) < 0.45f);

    lindir::LindirEQAudioProcessor cold;
    setBand(cold, 0, true, lindir::EqType::bell, 1000.0f, 3.0f, 1.0f, 12);
    setDynamics(cold, 0, true, -12.0f, 8.0f, 5.0f, 80.0f);
    prepare(cold, sampleRate, 64);

    lindir::LindirEQAudioProcessor plain;
    setBand(plain, 0, true, lindir::EqType::bell, 1000.0f, 3.0f, 1.0f, 12);
    prepare(plain, sampleRate, 64);

    // 0.02 peak is about -34 dB, under the -12 dB threshold.
    REQUIRE(maxDifference(cold, plain, 1000.0, sampleRate, 0.02f, 20000) < 1.0e-4f);
}

TEST_CASE("Dynamic range of zero matches the static bell")
{
    constexpr double sampleRate = 48000.0;
    lindir::LindirEQAudioProcessor dynamic;
    setBand(dynamic, 0, true, lindir::EqType::bell, 1000.0f, 4.5f, 1.2f, 12);
    setDynamics(dynamic, 0, true, -60.0f, 0.0f, 1.0f, 20.0f);
    prepare(dynamic, sampleRate, 64);

    lindir::LindirEQAudioProcessor plain;
    setBand(plain, 0, true, lindir::EqType::bell, 1000.0f, 4.5f, 1.2f, 12);
    prepare(plain, sampleRate, 64);

    REQUIRE(maxDifference(dynamic, plain, 1000.0, sampleRate, 0.4f, 16000) < 1.0e-5f);
}

TEST_CASE("Dynamic shelves reach a signed range and other shapes ignore it")
{
    constexpr double sampleRate = 48000.0;

    lindir::LindirEQAudioProcessor lowDynamic;
    setBand(lowDynamic, 0, true, lindir::EqType::lowShelf, 500.0f, 0.0f, lindir::butterworthQ, 12);
    setDynamics(lowDynamic, 0, true, -40.0f, 5.0f, 5.0f, 80.0f);
    prepare(lowDynamic, sampleRate, 64);

    lindir::LindirEQAudioProcessor lowStatic;
    setBand(lowStatic, 0, true, lindir::EqType::lowShelf, 500.0f, 5.0f, lindir::butterworthQ, 12);
    prepare(lowStatic, sampleRate, 64);

    const float lowDynamicDb = levelOf(lowDynamic, 100.0, sampleRate, 0.2f, 24000, 4800);
    const float lowStaticDb = levelOf(lowStatic, 100.0, sampleRate, 0.2f, 24000, 4800);
    REQUIRE(std::abs(lowDynamicDb - lowStaticDb) < 0.45f);

    lindir::LindirEQAudioProcessor highDynamic;
    setBand(highDynamic, 0, true, lindir::EqType::highShelf, 2000.0f, 0.0f, lindir::butterworthQ, 12);
    setDynamics(highDynamic, 0, true, -40.0f, -4.0f, 5.0f, 80.0f);
    prepare(highDynamic, sampleRate, 64);

    lindir::LindirEQAudioProcessor highStatic;
    setBand(highStatic, 0, true, lindir::EqType::highShelf, 2000.0f, -4.0f, lindir::butterworthQ, 12);
    prepare(highStatic, sampleRate, 64);

    const float highDynamicDb = levelOf(highDynamic, 8000.0, sampleRate, 0.2f, 24000, 4800);
    const float highStaticDb = levelOf(highStatic, 8000.0, sampleRate, 0.2f, 24000, 4800);
    REQUIRE(std::abs(highDynamicDb - highStaticDb) < 0.5f);

    lindir::LindirEQAudioProcessor tiltDynamic;
    setBand(tiltDynamic, 0, true, lindir::EqType::tilt, 1000.0f, 0.0f, lindir::butterworthQ, 6);
    setDynamics(tiltDynamic, 0, true, -50.0f, 8.0f, 2.0f, 20.0f);
    prepare(tiltDynamic, sampleRate, 64);

    lindir::LindirEQAudioProcessor tiltPlain;
    setBand(tiltPlain, 0, true, lindir::EqType::tilt, 1000.0f, 0.0f, lindir::butterworthQ, 6);
    prepare(tiltPlain, sampleRate, 64);

    REQUIRE(maxDifference(tiltDynamic, tiltPlain, 1000.0, sampleRate, 0.3f, 12000) < 1.0e-4f);
}

TEST_CASE("Dynamic attack and release follow their time constants")
{
    constexpr double sampleRate = 48000.0;
    constexpr float amplitude = 0.2f;
    constexpr float rangeDb = 12.0f;
    constexpr float attackMs = 80.0f;
    constexpr float releaseMs = 160.0f;

    lindir::LindirEQAudioProcessor processor;
    setBand(processor, 0, true, lindir::EqType::bell, 1000.0f, 0.0f, 1.0f, 12);
    // The tone peaks near -14 dB, so -6 dB stays closed and -40 dB opens.
    setDynamics(processor, 0, true, -6.0f, rangeDb, attackMs, releaseMs);
    prepare(processor, sampleRate, 64);

    double phase = 0.0;
    renderTone(processor, 1000.0, sampleRate, amplitude, static_cast<int>(0.15 * sampleRate), nullptr, phase);

    *parameter<juce::AudioParameterFloat>(processor, lindir::ParameterIDs::bandId(0, lindir::ParameterIDs::threshold)) = -40.0f;

    std::vector<float> attack;
    renderTone(processor, 1000.0, sampleRate, amplitude, static_cast<int>(0.45 * sampleRate), &attack, phase);

    const int attackCentre = static_cast<int>(std::llround(attackMs * 0.001 * sampleRate)) - 1;
    const float midDb = windowDb(attack, attackCentre, 180, amplitude);
    const float settledDb = windowDb(attack, static_cast<int>(attack.size()) - 400, 240, amplitude);
    const float attackFraction = midDb / settledDb;
    INFO("attack mid " << midDb << " settled " << settledDb << " fraction " << attackFraction);
    REQUIRE(settledDb > 10.5f);
    REQUIRE(settledDb < 12.6f);
    REQUIRE(attackFraction > 0.52f);
    REQUIRE(attackFraction < 0.75f);

    *parameter<juce::AudioParameterFloat>(processor, lindir::ParameterIDs::bandId(0, lindir::ParameterIDs::threshold)) = -6.0f;

    std::vector<float> release;
    renderTone(processor, 1000.0, sampleRate, amplitude, static_cast<int>(0.28 * sampleRate), &release, phase);
    const int releaseCentre = static_cast<int>(std::llround(releaseMs * 0.001 * sampleRate)) - 1;
    const float releaseDb = windowDb(release, releaseCentre, 180, amplitude);
    const float releaseFraction = releaseDb / settledDb;
    INFO("release " << releaseDb << " fraction " << releaseFraction);
    REQUIRE(releaseFraction > 0.26f);
    REQUIRE(releaseFraction < 0.50f);
}

TEST_CASE("Fast dynamic modulation stays finite")
{
    constexpr double sampleRate = 48000.0;
    lindir::LindirEQAudioProcessor processor;
    setBand(processor, 0, true, lindir::EqType::bell, 400.0f, 0.0f, 2.0f, 12);
    setBand(processor, 1, true, lindir::EqType::lowShelf, 120.0f, 1.0f, lindir::butterworthQ, 12);
    setDynamics(processor, 0, true, -24.0f, -8.0f, 10.0f, 40.0f);
    setDynamics(processor, 1, true, -30.0f, 4.0f, 8.0f, 30.0f);
    prepare(processor, sampleRate, 32);

    auto* frequency = parameter<juce::AudioParameterFloat>(processor, lindir::ParameterIDs::bandId(0, lindir::ParameterIDs::frequency));
    auto* gain = parameter<juce::AudioParameterFloat>(processor, lindir::ParameterIDs::bandId(0, lindir::ParameterIDs::gain));
    auto* threshold = parameter<juce::AudioParameterFloat>(processor, lindir::ParameterIDs::bandId(0, lindir::ParameterIDs::threshold));
    auto* range = parameter<juce::AudioParameterFloat>(processor, lindir::ParameterIDs::bandId(0, lindir::ParameterIDs::range));
    auto* attack = parameter<juce::AudioParameterFloat>(processor, lindir::ParameterIDs::bandId(0, lindir::ParameterIDs::attack));
    auto* release = parameter<juce::AudioParameterFloat>(processor, lindir::ParameterIDs::bandId(0, lindir::ParameterIDs::release));
    auto* type = parameter<juce::AudioParameterChoice>(processor, lindir::ParameterIDs::bandId(0, lindir::ParameterIDs::type));
    auto* enabled = parameter<juce::AudioParameterBool>(processor, lindir::ParameterIDs::bandId(0, lindir::ParameterIDs::dynamics));
    juce::MidiBuffer midi;

    for (int block = 0; block < 120; ++block)
    {
        const float phase = static_cast<float>(block) / 119.0f;
        *frequency = 80.0f * std::pow(12000.0f / 80.0f, phase);
        *gain = -12.0f + 20.0f * phase;
        *threshold = -70.0f + 70.0f * phase;
        *range = (block % 2 == 0 ? -30.0f : 30.0f);
        *attack = 0.1f + 40.0f * phase;
        *release = 5.0f + 200.0f * (1.0f - phase);
        *enabled = (block % 5) != 0;
        *type = static_cast<int>(block % 4 == 0 ? lindir::EqType::lowShelf
                                                : block % 4 == 1 ? lindir::EqType::highShelf
                                                                 : block % 4 == 2 ? lindir::EqType::notch
                                                                                  : lindir::EqType::bell);

        juce::AudioBuffer<float> buffer(2, 32);

        for (int sample = 0; sample < buffer.getNumSamples(); ++sample)
        {
            const float n = static_cast<float>(block * 32 + sample);
            const float value = 0.2f * std::sin(0.17f * n) + 0.05f * std::sin(0.013f * n * n);
            buffer.setSample(0, sample, value);
            buffer.setSample(1, sample, -0.8f * value);
        }

        processor.processBlock(buffer, midi);

        for (int channel = 0; channel < 2; ++channel)
        {
            for (int sample = 0; sample < buffer.getNumSamples(); ++sample)
            {
                const float value = buffer.getSample(channel, sample);
                REQUIRE(std::isfinite(value));
                REQUIRE(std::abs(value) < 80.0f);
            }
        }
    }
}

TEST_CASE("Dynamic parameters round-trip and a v0.4 session stays static")
{
    lindir::LindirEQAudioProcessor original;
    setBand(original, 2, true, lindir::EqType::highShelf, 2500.0f, 2.5f, 0.8f, 12);
    setDynamics(original, 2, true, -18.5f, -7.25f, 25.0f, 250.0f);

    auto* dynamics = parameter<juce::AudioParameterBool>(original, lindir::ParameterIDs::bandId(2, lindir::ParameterIDs::dynamics));
    REQUIRE(dynamics->isAutomatable());
    REQUIRE(parameter<juce::AudioParameterFloat>(original, lindir::ParameterIDs::bandId(2, lindir::ParameterIDs::threshold))->isAutomatable());
    REQUIRE(lindir::ParameterIDs::bandId(0, lindir::ParameterIDs::dynamics) == "b01.dynamics");
    REQUIRE(lindir::ParameterIDs::bandId(23, lindir::ParameterIDs::release) == "b24.release");

    juce::MemoryBlock stored;
    original.getStateInformation(stored);
    lindir::LindirEQAudioProcessor restored;
    restored.setStateInformation(stored.getData(), static_cast<int>(stored.getSize()));
    const auto recalled = restored.getState().bandTarget(2);
    REQUIRE(recalled.dynamic.enabled);
    REQUIRE(std::abs(recalled.dynamic.thresholdDb - (-18.5f)) < 0.05f);
    REQUIRE(std::abs(recalled.dynamic.rangeDb - (-7.25f)) < 0.05f);
    REQUIRE(std::abs(recalled.dynamic.attackMs - 25.0f) < 0.3f);
    REQUIRE(std::abs(recalled.dynamic.releaseMs - 250.0f) < 2.0f);
    REQUIRE(std::abs(recalled.frequencyHz - 2500.0f) < 2.0f);
    REQUIRE(recalled.type == lindir::EqType::highShelf);

    auto legacy = original.getState().copyState();

    for (int index = legacy.getNumChildren() - 1; index >= 0; --index)
    {
        const auto id = legacy.getChild(index).getProperty("id").toString();

        if (id.endsWith(".dynamics") || id.endsWith(".threshold") || id.endsWith(".range")
            || id.endsWith(".attack") || id.endsWith(".release") || id.endsWith(".trigger")
            || id == lindir::ParameterIDs::sidechainTrace)
            legacy.removeChild(index, nullptr);
    }

    legacy.setProperty("schemaVersion", 5, nullptr);

    lindir::LindirEQAudioProcessor dirty;
    setBand(dirty, 2, true, lindir::EqType::bell, 400.0f, -6.0f, 2.0f, 12);
    setDynamics(dirty, 2, true, -10.0f, 9.0f, 40.0f, 400.0f);
    lindir::setBandTrigger(dirty.getState(), 2, true);
    *parameter<juce::AudioParameterBool>(dirty, lindir::ParameterIDs::sidechainTrace) = true;
    dirty.getState().replaceState(legacy);

    const auto loaded = dirty.getState().bandTarget(2);
    REQUIRE(loaded.enabled);
    REQUIRE(loaded.type == lindir::EqType::highShelf);
    REQUIRE(std::abs(loaded.frequencyHz - 2500.0f) < 2.0f);
    REQUIRE(std::abs(loaded.gainDb - 2.5f) < 0.05f);
    REQUIRE_FALSE(loaded.dynamic.enabled);
    REQUIRE(std::abs(loaded.dynamic.thresholdDb - lindir::dynamicThresholdDefaultDb) < 0.05f);
    REQUIRE(std::abs(loaded.dynamic.rangeDb) < 0.05f);
    REQUIRE(std::abs(loaded.dynamic.attackMs - lindir::dynamicAttackDefaultMs) < 0.3f);
    REQUIRE(std::abs(loaded.dynamic.releaseMs - lindir::dynamicReleaseDefaultMs) < 1.0f);
    REQUIRE_FALSE(loaded.dynamic.external);
    REQUIRE_FALSE(dirty.getState().isSidechainTraceEnabled());

    lindir::LindirEQAudioProcessor reference;
    setBand(reference, 2, true, lindir::EqType::highShelf, loaded.frequencyHz, loaded.gainDb, loaded.q, 12);
    prepare(dirty, 48000.0, 128);
    prepare(reference, 48000.0, 128);
    REQUIRE(maxDifference(dirty, reference, 700.0, 48000.0, 0.2f, 8000) < 1.0e-4f);

    lindir::LindirEQAudioProcessor clipboard;
    setBand(clipboard, 0, true, lindir::EqType::bell, 440.0f, -2.5f, 1.4f, 24);
    setDynamics(clipboard, 0, true, -18.5f, -7.25f, 25.0f, 250.0f);
    const int selected[] = { 0 };
    const auto text = lindir::bandsToClipboard(clipboard.getState(), selected, 1);
    REQUIRE(text.contains("-7.2500"));
    lindir::deleteBand(clipboard.getState(), 0);
    REQUIRE(lindir::pasteBandsFromClipboard(clipboard.getState(), text) == 1);
    const auto pasted = clipboard.getState().bandTarget(0);
    REQUIRE(pasted.dynamic.enabled);
    REQUIRE(std::abs(pasted.dynamic.rangeDb - (-7.25f)) < 0.05f);

    const juce::String legacyLine = "LINDIR-BANDS 1\nBell 440.0000 -2.5000 1.4000 24 1 Left\n";
    lindir::deleteBand(clipboard.getState(), 0);
    REQUIRE(lindir::pasteBandsFromClipboard(clipboard.getState(), legacyLine) == 1);
    const auto oldPaste = clipboard.getState().bandTarget(0);
    REQUIRE(oldPaste.enabled);
    REQUIRE(std::abs(oldPaste.frequencyHz - 440.0f) < 0.5f);
    REQUIRE_FALSE(oldPaste.dynamic.enabled);
    REQUIRE(std::abs(oldPaste.dynamic.rangeDb) < 0.05f);
}

TEST_CASE("Preview-level dynamic bell matches the hosted response check")
{
    // Same tone the preview host uses: peak 0.05, about -26 dB.
    constexpr double sampleRate = 48000.0;
    constexpr float amplitude = 0.05f;
    lindir::LindirEQAudioProcessor processor;
    setBand(processor, 0, true, lindir::EqType::bell, 1000.0f, 0.0f, 1.0f, 12);
    setDynamics(processor, 0, true, -30.0f, 6.0f, 5.0f, 80.0f);
    prepare(processor, sampleRate, 480);

    const float atBand = levelOf(processor, 1000.0, sampleRate, amplitude, 12000, 4800);
    const float below = levelOf(processor, 80.0, sampleRate, amplitude, 12000, 4800);
    INFO("1 kHz " << atBand << " 80 Hz " << below);
    REQUIRE(atBand > 5.2f);
    REQUIRE(atBand < 6.8f);
    REQUIRE(below > -0.6f);
    REQUIRE(below < 0.8f);
}

TEST_CASE("Dynamic gain meter follows the detector and clears when bypassed")
{
    constexpr double sampleRate = 48000.0;
    lindir::LindirEQAudioProcessor processor;
    setBand(processor, 0, true, lindir::EqType::bell, 1000.0f, 0.0f, 1.0f, 12);
    setDynamics(processor, 0, true, -40.0f, 6.0f, 5.0f, 20.0f);
    prepare(processor, sampleRate, 64);
    REQUIRE(std::abs(processor.getDynamicGainDb(0)) < 0.05f);
    REQUIRE(std::abs(processor.getDynamicGainDb(1)) < 0.05f);

    double phase = 0.0;
    renderTone(processor, 1000.0, sampleRate, 0.2f, 16000, nullptr, phase);
    REQUIRE(processor.getDynamicGainDb(0) > 5.0f);
    REQUIRE(std::abs(processor.getDynamicGainDb(1)) < 0.05f);

    renderTone(processor, 1000.0, sampleRate, 0.0f, 24000, nullptr, phase);
    REQUIRE(processor.getDynamicGainDb(0) < 0.5f);

    renderTone(processor, 1000.0, sampleRate, 0.2f, 12000, nullptr, phase);
    REQUIRE(processor.getDynamicGainDb(0) > 4.0f);

    *parameter<juce::AudioParameterBool>(processor, lindir::ParameterIDs::bypass) = true;
    juce::AudioBuffer<float> silent(2, 64);
    silent.clear();
    juce::MidiBuffer midi;
    processor.processBlock(silent, midi);
    REQUIRE(std::abs(processor.getDynamicGainDb(0)) < 0.05f);
}
