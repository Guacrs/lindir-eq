// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#include "PluginProcessor.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>

namespace
{

constexpr double rate = 48000.0;
constexpr double pi = 3.14159265358979323846;
namespace ids = lindir::ParameterIDs;

void setCharacter(lindir::LindirEQAudioProcessor& processor, lindir::Character character)
{
    auto* p = processor.getState().apvts.getParameter(ids::character);
    REQUIRE(p != nullptr);
    p->setValueNotifyingHost(p->convertTo0to1(static_cast<float>(character)));
}

void prepare(lindir::LindirEQAudioProcessor& processor)
{
    juce::AudioProcessor::BusesLayout layout;
    layout.inputBuses.add(juce::AudioChannelSet::stereo());
    layout.inputBuses.add(juce::AudioChannelSet::disabled());
    layout.outputBuses.add(juce::AudioChannelSet::stereo());
    REQUIRE(processor.setBusesLayout(layout));
    processor.setRateAndBufferSizeDetails(rate, 256);
    processor.prepareToPlay(rate, 256);
}

// Runs a signal through in 256-sample blocks; returns the left output.
template <typename Source>
std::vector<float> render(lindir::LindirEQAudioProcessor& processor, int total, Source&& source)
{
    std::vector<float> out;
    juce::MidiBuffer midi;
    long n = 0;

    for (int done = 0; done < total; done += 256)
    {
        juce::AudioBuffer<float> buffer(2, 256);

        for (int i = 0; i < 256; ++i, ++n)
        {
            const float x = source(n);
            buffer.setSample(0, i, x);
            buffer.setSample(1, i, x);
        }

        processor.processBlock(buffer, midi);

        for (int i = 0; i < 256; ++i)
            out.push_back(buffer.getSample(0, i));
    }

    return out;
}

double levelDb(const std::vector<float>& signal, double hz, size_t start)
{
    double re = 0.0;
    double im = 0.0;
    const size_t count = signal.size() - start;

    for (size_t k = 0; k < count; ++k)
    {
        const double phase = 2.0 * pi * hz * static_cast<double>(k) / rate;
        re += signal[start + k] * std::cos(phase);
        im -= signal[start + k] * std::sin(phase);
    }

    return 20.0 * std::log10(2.0 * std::sqrt(re * re + im * im) / static_cast<double>(count) + 1.0e-15);
}

auto sine(double hz, float db)
{
    const float amplitude = juce::Decibels::decibelsToGain(db);
    return [hz, amplitude] (long n) {
        return amplitude * static_cast<float>(std::sin(2.0 * pi * hz * static_cast<double>(n) / rate));
    };
}

} // namespace

TEST_CASE("Character defaults to Clean, which adds nothing and no latency")
{
    lindir::LindirEQAudioProcessor processor;
    CHECK(processor.getState().getCharacter() == lindir::Character::clean);
    prepare(processor);

    // Through Warm and back to Clean: still bit-exact.
    setCharacter(processor, lindir::Character::warm);
    render(processor, 2048, sine(440.0, -6.0f));
    setCharacter(processor, lindir::Character::clean);
    juce::Random random(3);
    std::vector<float> input(4096);

    for (auto& x : input)
        x = random.nextFloat() * 2.0f - 1.0f;

    const auto out = render(processor, 4096, [&input] (long n) { return input[static_cast<size_t>(n)]; });
    CHECK(processor.getLatencySamples() == 0);

    for (size_t k = 0; k < input.size(); ++k)
        REQUIRE(out[k] == input[k]);
}

TEST_CASE("Gentle and Warm report the delay they really add")
{
    for (const auto character : { lindir::Character::gentle, lindir::Character::warm })
    {
        lindir::LindirEQAudioProcessor processor;
        prepare(processor);
        setCharacter(processor, character);
        render(processor, 256, [] (long) { return 0.0f; });
        const int latency = processor.getLatencySamples();
        REQUIRE(latency > 0);
        CHECK(latency < 16);

        // A low 200 Hz burst lines up with itself once shifted by the latency.
        const auto out = render(processor, 8192, sine(200.0, -30.0f));
        double best = -1.0;
        int bestLag = -1;

        for (int lag = 0; lag < 32; ++lag)
        {
            double sum = 0.0;

            for (long n = 4096; n < 8192; ++n)
                sum += static_cast<double>(out[static_cast<size_t>(n)]) * sine(200.0, -30.0f)(n - lag);

            if (sum > best)
            {
                best = sum;
                bestLag = lag;
            }
        }

        INFO("character " << static_cast<int>(character) << " reported " << latency << " measured " << bestLag);
        CHECK(std::abs(bestLag - latency) <= 1);
    }
}

TEST_CASE("Low levels pass at unity, loud ones get the character's harmonics")
{
    SECTION("Gentle: odd harmonics only")
    {
        lindir::LindirEQAudioProcessor processor;
        prepare(processor);
        setCharacter(processor, lindir::Character::gentle);

        const auto quiet = render(processor, 16384, sine(1000.0, -40.0f));
        CHECK(levelDb(quiet, 1000.0, 4096) == Catch::Approx(-40.0).margin(0.05));

        const auto loud = render(processor, 16384, sine(500.0, -3.0f));
        const double fundamental = levelDb(loud, 500.0, 4096);
        const double second = levelDb(loud, 1000.0, 4096) - fundamental;
        const double third = levelDb(loud, 1500.0, 4096) - fundamental;
        INFO("h2 " << second << " h3 " << third);
        CHECK(third > -60.0);   // audible character
        CHECK(third < -20.0);   // but subtle
        CHECK(second < -90.0);  // symmetric: no even harmonics
    }

    SECTION("Warm: even harmonics and a softer top")
    {
        lindir::LindirEQAudioProcessor processor;
        prepare(processor);
        setCharacter(processor, lindir::Character::warm);

        const auto quiet = render(processor, 16384, sine(1000.0, -40.0f));
        CHECK(levelDb(quiet, 1000.0, 4096) == Catch::Approx(-40.0).margin(0.1));

        const auto top = render(processor, 16384, sine(16000.0, -40.0f));
        const double topDb = levelDb(top, 16000.0, 4096) + 40.0;
        INFO("16 kHz " << topDb);
        CHECK(topDb < -0.4);
        CHECK(topDb > -1.0);

        const auto loud = render(processor, 16384, sine(500.0, -3.0f));
        const double fundamental = levelDb(loud, 500.0, 4096);
        const double second = levelDb(loud, 1000.0, 4096) - fundamental;
        INFO("h2 " << second);
        CHECK(second > -60.0);
        CHECK(second < -20.0);
    }
}

TEST_CASE("Oversampling keeps the harmonics of a high tone from folding back")
{
    lindir::LindirEQAudioProcessor processor;
    prepare(processor);
    setCharacter(processor, lindir::Character::gentle);

    // 9 kHz: its third harmonic, 27 kHz, would fold back to 21 kHz.
    const auto out = render(processor, 16384, sine(9000.0, -1.0f));
    const double fundamental = levelDb(out, 9000.0, 4096);
    const double folded = levelDb(out, 21000.0, 4096) - fundamental;
    INFO("folded " << folded);
    CHECK(folded < -50.0);

    // The curve itself would put it far higher.
    const float peak = juce::Decibels::decibelsToGain(-1.0f);
    const double naiveThird = 20.0 * std::log10(std::abs(lindir::CharacterStage::gentleCurve(peak) - peak) + 1.0e-12) - 20.0 * std::log10(peak);
    CHECK(naiveThird > folded + 10.0);
}

TEST_CASE("Bypass with a character keeps its delay")
{
    lindir::LindirEQAudioProcessor processor;
    prepare(processor);
    setCharacter(processor, lindir::Character::warm);
    render(processor, 256, [] (long) { return 0.0f; });
    const int latency = processor.getLatencySamples();
    REQUIRE(latency > 0);

    auto* bypass = processor.getState().apvts.getParameter(ids::bypass);
    bypass->setValueNotifyingHost(1.0f);
    juce::Random random(11);
    std::vector<float> input(2048);

    for (auto& x : input)
        x = random.nextFloat() - 0.5f;

    const auto out = render(processor, 2048, [&input] (long n) { return input[static_cast<size_t>(n)]; });

    for (size_t k = static_cast<size_t>(latency); k < input.size(); ++k)
        REQUIRE(out[k] == Catch::Approx(input[k - static_cast<size_t>(latency)]).margin(1.0e-6));
}

TEST_CASE("A session from before character modes opens Clean")
{
    lindir::LindirEQAudioProcessor original;
    auto legacy = original.getState().copyState();
    legacy.removeChild(legacy.getChildWithProperty("id", ids::character), nullptr);

    lindir::LindirEQAudioProcessor opened;
    setCharacter(opened, lindir::Character::warm);
    opened.getState().replaceState(legacy);
    CHECK(opened.getState().getCharacter() == lindir::Character::clean);
}
