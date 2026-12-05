// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#include "DSP/SpectralDynamics.h"
#include "PluginProcessor.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>

namespace
{

constexpr double rate = 48000.0;
constexpr double pi = 3.14159265358979323846;
namespace ids = lindir::ParameterIDs;

lindir::BandTarget spectralBell(float hz, float thresholdDb, float rangeDb)
{
    lindir::BandTarget target;
    target.enabled = true;
    target.type = lindir::EqType::bell;
    target.frequencyHz = hz;
    target.gainDb = 0.0f;
    target.q = 1.0f;
    target.dynamic.enabled = true;
    target.dynamic.spectral = true;
    target.dynamic.thresholdDb = thresholdDb;
    target.dynamic.rangeDb = rangeDb;
    target.dynamic.attackMs = 5.0f;
    target.dynamic.releaseMs = 50.0f;
    return target;
}

void setPlain(lindir::LindirEQAudioProcessor& processor, const juce::String& id, float value)
{
    auto* p = processor.getState().apvts.getParameter(id);
    REQUIRE(p != nullptr);
    p->setValueNotifyingHost(p->convertTo0to1(value));
}

void prepare(lindir::LindirEQAudioProcessor& processor, bool withSidechain = false)
{
    juce::AudioProcessor::BusesLayout layout;
    layout.inputBuses.add(juce::AudioChannelSet::stereo());
    layout.inputBuses.add(withSidechain ? juce::AudioChannelSet::stereo() : juce::AudioChannelSet::disabled());
    layout.outputBuses.add(juce::AudioChannelSet::stereo());
    REQUIRE(processor.setBusesLayout(layout));
    processor.setRateAndBufferSizeDetails(rate, 256);
    processor.prepareToPlay(rate, 256);
}

void placeSpectralBand(lindir::LindirEQAudioProcessor& processor, int band, float hz, float thresholdDb, float rangeDb)
{
    setPlain(processor, ids::bandId(band, ids::enabled), 1.0f);
    setPlain(processor, ids::bandId(band, ids::frequency), hz);
    setPlain(processor, ids::bandId(band, ids::q), 1.0f);
    setPlain(processor, ids::bandId(band, ids::dynamics), 1.0f);
    setPlain(processor, ids::bandId(band, ids::spectral), 1.0f);
    setPlain(processor, ids::bandId(band, ids::threshold), thresholdDb);
    setPlain(processor, ids::bandId(band, ids::range), rangeDb);
    setPlain(processor, ids::bandId(band, ids::attack), 5.0f);
    setPlain(processor, ids::bandId(band, ids::release), 50.0f);
}

// Level of one frequency in a signal, in dBFS for a sine.
double toneDb(const std::vector<float>& signal, double hz)
{
    double re = 0.0;
    double im = 0.0;

    for (size_t n = 0; n < signal.size(); ++n)
    {
        const double phase = 2.0 * pi * hz * static_cast<double>(n) / rate;
        re += signal[n] * std::cos(phase);
        im -= signal[n] * std::sin(phase);
    }

    const double amplitude = 2.0 * std::sqrt(re * re + im * im) / static_cast<double>(signal.size());
    return 20.0 * std::log10(amplitude + 1.0e-12);
}

// Feeds two tones (and an optional sidechain tone) through the processor and
// returns the left output of the last `keep` samples.
std::vector<float> renderTones(lindir::LindirEQAudioProcessor& processor,
                               double hzA, float dbA, double hzB, float dbB,
                               int total, int keep,
                               double sideHz = 0.0, float sideDb = -200.0f)
{
    const float ampA = juce::Decibels::decibelsToGain(dbA);
    const float ampB = juce::Decibels::decibelsToGain(dbB);
    const float ampS = juce::Decibels::decibelsToGain(sideDb, -200.0f);
    const int channels = processor.getTotalNumInputChannels();
    std::vector<float> out;
    juce::MidiBuffer midi;
    long n = 0;

    for (int done = 0; done < total; done += 256)
    {
        juce::AudioBuffer<float> buffer(std::max(2, channels), 256);
        buffer.clear();

        for (int i = 0; i < 256; ++i, ++n)
        {
            const double t = static_cast<double>(n) / rate;
            const float x = ampA * static_cast<float>(std::sin(2.0 * pi * hzA * t))
                          + ampB * static_cast<float>(std::sin(2.0 * pi * hzB * t));
            buffer.setSample(0, i, x);
            buffer.setSample(1, i, x);

            if (channels >= 4)
            {
                const float s = ampS * static_cast<float>(std::sin(2.0 * pi * sideHz * t));
                buffer.setSample(2, i, s);
                buffer.setSample(3, i, s);
            }
        }

        processor.processBlock(buffer, midi);

        if (done >= total - keep)
            for (int i = 0; i < 256; ++i)
                out.push_back(buffer.getSample(0, i));
    }

    return out;
}

} // namespace

TEST_CASE("Spectral stage with no gain is a pure delay of one frame")
{
    lindir::SpectralDynamics stage;
    stage.prepare(rate, 256);
    stage.setBand(0, spectralBell(1000.0f, 0.0f, 0.0f));
    REQUIRE(stage.isActive());
    const int latency = stage.latencySamples();
    REQUIRE(latency == 1024);

    juce::Random random(7);
    std::vector<float> input(static_cast<size_t>(latency + 8192));

    for (auto& x : input)
        x = random.nextFloat() * 2.0f - 1.0f;

    std::vector<float> output;
    juce::AudioBuffer<float> detector(2, 200);

    for (size_t done = 0; done < input.size(); done += 200)
    {
        const int count = static_cast<int>(std::min<size_t>(200, input.size() - done));
        juce::AudioBuffer<float> buffer(2, count);

        for (int i = 0; i < count; ++i)
        {
            buffer.setSample(0, i, input[done + static_cast<size_t>(i)]);
            buffer.setSample(1, i, -input[done + static_cast<size_t>(i)]);
        }

        detector.makeCopyOf(buffer);
        stage.process(buffer, detector, nullptr);

        for (int i = 0; i < count; ++i)
            output.push_back(buffer.getSample(0, i));
    }

    float worst = 0.0f;

    for (size_t n = static_cast<size_t>(latency); n < input.size(); ++n)
        worst = std::max(worst, std::abs(output[n] - input[n - static_cast<size_t>(latency)]));

    CHECK(worst < 1.0e-5f);
}

TEST_CASE("Spectral mode is off by default and adds latency only while used")
{
    lindir::LindirEQAudioProcessor processor;
    auto* parameter = processor.getState().apvts.getParameter(ids::bandId(0, ids::spectral));
    REQUIRE(parameter != nullptr);
    CHECK(parameter->getValue() < 0.5f);

    prepare(processor);
    CHECK(processor.getLatencySamples() == 0);

    placeSpectralBand(processor, 0, 1000.0f, -30.0f, -6.0f);
    renderTones(processor, 1000.0, -20.0f, 3000.0, -60.0f, 512, 0);
    CHECK(processor.getLatencySamples() == 1024);

    // Linear Phase stacks its own delay on top.
    setPlain(processor, ids::processingMode, static_cast<float>(lindir::ProcessingMode::linearPhase));
    renderTones(processor, 1000.0, -20.0f, 3000.0, -60.0f, 512, 0);
    CHECK(processor.getLatencySamples() == 1024 + lindir::linearPhaseLatencySamples(lindir::LinearQuality::even, rate));

    setPlain(processor, ids::processingMode, static_cast<float>(lindir::ProcessingMode::zeroLatency));
    setPlain(processor, ids::bandId(0, ids::spectral), 0.0f);
    renderTones(processor, 1000.0, -20.0f, 3000.0, -60.0f, 512, 0);
    CHECK(processor.getLatencySamples() == 0);
}

TEST_CASE("Spectral dynamics move only the loud part of the band")
{
    // A wide bell around 1 kHz. A loud tone at 800 Hz crosses the threshold;
    // a quiet one at 1250 Hz, inside the same band, does not.
    lindir::LindirEQAudioProcessor spectral;
    prepare(spectral);
    placeSpectralBand(spectral, 0, 1000.0f, -30.0f, -12.0f);
    setPlain(spectral, ids::bandId(0, ids::q), 0.5f);
    const auto out = renderTones(spectral, 800.0, -12.0f, 1250.0, -55.0f, 48000, 16384);

    const double loud = toneDb(out, 800.0);
    const double quiet = toneDb(out, 1250.0);
    INFO("loud " << loud << " quiet " << quiet);
    CHECK(loud < -12.0 - 6.0);                  // the loud tone is pulled well down
    CHECK(std::abs(quiet - (-55.0)) < 1.0);     // the quiet one is left alone

    // The same band as ordinary (broadband) dynamics turns both down.
    lindir::LindirEQAudioProcessor broadband;
    prepare(broadband);
    placeSpectralBand(broadband, 0, 1000.0f, -30.0f, -12.0f);
    setPlain(broadband, ids::bandId(0, ids::q), 0.5f);
    setPlain(broadband, ids::bandId(0, ids::spectral), 0.0f);
    const auto wide = renderTones(broadband, 800.0, -12.0f, 1250.0, -55.0f, 48000, 16384);
    CHECK(toneDb(wide, 1250.0) < -55.0 - 3.0);

    // The display sees the cut.
    CHECK(spectral.getDynamicGainDb(0) < -6.0f);
}

TEST_CASE("Spectral dynamics boost only where the level crosses the threshold")
{
    lindir::SpectralDynamics stage;
    stage.prepare(rate, 256);
    stage.setBand(0, spectralBell(2000.0f, -40.0f, 6.0f));

    juce::AudioBuffer<float> buffer(2, 256);
    long n = 0;

    for (int block = 0; block < 200; ++block)
    {
        for (int i = 0; i < 256; ++i, ++n)
        {
            const float x = 0.1f * static_cast<float>(std::sin(2.0 * pi * 2000.0 * static_cast<double>(n) / rate));
            buffer.setSample(0, i, x);
            buffer.setSample(1, i, x);
        }

        juce::AudioBuffer<float> detector;
        detector.makeCopyOf(buffer);
        stage.process(buffer, detector, nullptr);
    }

    CHECK(stage.binGainDb(0, stage.binForFrequency(2000.0)) > 5.0f);
    CHECK(std::abs(stage.binGainDb(0, stage.binForFrequency(2600.0))) < 0.5f);
    CHECK(std::abs(stage.binGainDb(0, stage.binForFrequency(200.0))) < 1.0e-3f);
}

TEST_CASE("An external trigger cuts only where the sidechain is loud")
{
    lindir::LindirEQAudioProcessor processor;
    prepare(processor, true);
    REQUIRE(processor.isSidechainConnected());
    placeSpectralBand(processor, 0, 1000.0f, -30.0f, -12.0f);
    setPlain(processor, ids::bandId(0, ids::q), 0.5f);
    setPlain(processor, ids::bandId(0, ids::trigger), 1.0f);

    // The main input has two equal tones. The sidechain is loud only at 800 Hz.
    const auto out = renderTones(processor, 800.0, -30.0f, 1250.0, -30.0f, 48000, 16384, 800.0, -10.0f);
    CHECK(toneDb(out, 800.0) < -30.0 - 6.0);
    CHECK(std::abs(toneDb(out, 1250.0) - (-30.0)) < 1.0);
}

TEST_CASE("Bypass keeps the spectral delay so the host compensation still lines up")
{
    lindir::SpectralDynamics stage;
    stage.prepare(rate, 256);
    stage.setBand(0, spectralBell(1000.0f, -60.0f, -20.0f));

    std::vector<float> input(4096 + 1024);
    std::vector<float> output;

    for (size_t k = 0; k < input.size(); ++k)
        input[k] = static_cast<float>(std::sin(2.0 * pi * 1000.0 * static_cast<double>(k) / rate));

    for (size_t done = 0; done < input.size(); done += 256)
    {
        juce::AudioBuffer<float> buffer(2, 256);

        for (int i = 0; i < 256; ++i)
        {
            buffer.setSample(0, i, input[done + static_cast<size_t>(i)]);
            buffer.setSample(1, i, input[done + static_cast<size_t>(i)]);
        }

        stage.processBypassed(buffer);

        for (int i = 0; i < 256; ++i)
            output.push_back(buffer.getSample(0, i));
    }

    float worst = 0.0f;

    for (size_t k = 1024; k < input.size(); ++k)
        worst = std::max(worst, std::abs(output[k] - input[k - 1024]));

    CHECK(worst < 1.0e-5f);
}

TEST_CASE("A session from before spectral mode opens with it off")
{
    lindir::LindirEQAudioProcessor original;
    placeSpectralBand(original, 2, 500.0f, -20.0f, -6.0f);
    setPlain(original, ids::bandId(2, ids::spectral), 0.0f);
    auto legacy = original.getState().copyState();

    for (int band = 0; band < lindir::maxBands; ++band)
        legacy.removeChild(legacy.getChildWithProperty("id", ids::bandId(band, ids::spectral)), nullptr);

    lindir::LindirEQAudioProcessor opened;
    setPlain(opened, ids::bandId(2, ids::spectral), 1.0f);
    opened.getState().replaceState(legacy);
    CHECK_FALSE(opened.getState().bandTarget(2).dynamic.spectral);
    CHECK(opened.getState().bandTarget(2).dynamic.enabled);
}
