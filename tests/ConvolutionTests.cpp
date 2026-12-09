// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

// The Linear Phase FIR runs as a direct head plus partitioned FFT
// convolution. These tests run the same input through that and through a
// plain time-domain convolution of the same taps and require the two to agree.

#include "DSP/LinearPhase.h"

#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <functional>
#include <cmath>
#include <random>
#include <vector>

namespace
{

lindir::BandTarget band(lindir::EqType type, float frequency, float gain, float q, int slopeDb,
                        lindir::StereoPlacement placement = lindir::StereoPlacement::stereo)
{
    lindir::BandTarget target;
    target.enabled = true;
    target.type = type;
    target.frequencyHz = frequency;
    target.gainDb = gain;
    target.q = q;
    target.slopeIndex = lindir::slopeIndexForDb(slopeDb);
    target.placement = placement;
    return target;
}

struct Pair
{
    lindir::LinearPhaseStage partitioned;
    lindir::LinearPhaseStage direct;

    Pair(double sampleRate, int blockSize, lindir::LinearQuality quality)
    {
        direct.setDirectConvolutionForTesting(true);

        for (auto* stage : { &partitioned, &direct })
            stage->prepare(sampleRate, blockSize, lindir::ProcessingMode::linearPhase, quality);
    }

    template <typename Change>
    void both(Change change)
    {
        change(partitioned);
        change(direct);
    }
};

// Feeds noise in blocks of the given sizes and returns the largest sample
// difference between the two stages.
float run(Pair& pair, int channels, const std::vector<int>& blockSizes, int totalSamples, unsigned seed,
          int changeAt = -1, const std::function<void(lindir::LinearPhaseStage&)>& change = {})
{
    std::mt19937 random(seed);
    std::uniform_real_distribution<float> noise(-0.5f, 0.5f);
    float worst = 0.0f;
    float peak = 0.0f;
    int done = 0;
    std::size_t next = 0;

    while (done < totalSamples)
    {
        const int size = std::min(blockSizes[next++ % blockSizes.size()], totalSamples - done);

        if (changeAt >= 0 && done <= changeAt && changeAt < done + size && change)
            pair.both(change);

        juce::AudioBuffer<float> a(channels, size);

        for (int channel = 0; channel < channels; ++channel)
            for (int sample = 0; sample < size; ++sample)
                a.setSample(channel, sample, noise(random));

        juce::AudioBuffer<float> b(a);
        pair.partitioned.captureInput(a);
        pair.partitioned.apply(a);
        pair.direct.captureInput(b);
        pair.direct.apply(b);

        for (int channel = 0; channel < channels; ++channel)
            for (int sample = 0; sample < size; ++sample)
            {
                worst = std::max(worst, std::abs(a.getSample(channel, sample) - b.getSample(channel, sample)));
                peak = std::max(peak, std::abs(b.getSample(channel, sample)));
            }

        done += size;
    }

    REQUIRE(peak > 0.01f);
    return worst;
}

} // namespace

TEST_CASE("Partitioned Linear Phase matches direct convolution in stereo")
{
    for (const auto quality : { lindir::LinearQuality::coarse, lindir::LinearQuality::even, lindir::LinearQuality::fine })
    {
        Pair pair(48000.0, 512, quality);
        pair.both([] (lindir::LinearPhaseStage& stage)
        {
            stage.setBandTarget(0, band(lindir::EqType::bell, 1000.0f, 6.0f, 1.0f, 12));
            stage.setBandTarget(1, band(lindir::EqType::lowCut, 40.0f, 0.0f, 0.7071f, 48));
            stage.setBandTarget(2, band(lindir::EqType::highShelf, 9000.0f, -4.0f, 0.7f, 12));
        });

        // Odd and uneven block sizes so partitions straddle host blocks.
        const float worst = run(pair, 2, { 512, 37, 1, 300, 128, 129, 1000 }, 48000, 7u);
        INFO("quality " << static_cast<int>(quality) << ", worst difference " << worst);
        REQUIRE(worst < 2.0e-5f);
    }
}

TEST_CASE("Partitioned Linear Phase matches direct convolution with mid, side, left, and mono")
{
    Pair pair(48000.0, 256, lindir::LinearQuality::even);
    pair.both([] (lindir::LinearPhaseStage& stage)
    {
        stage.setBandTarget(0, band(lindir::EqType::bell, 300.0f, 5.0f, 2.0f, 12, lindir::StereoPlacement::mid));
        stage.setBandTarget(1, band(lindir::EqType::highShelf, 6000.0f, -6.0f, 0.7f, 12, lindir::StereoPlacement::side));
        stage.setBandTarget(2, band(lindir::EqType::lowCut, 60.0f, 0.0f, 0.7071f, 24, lindir::StereoPlacement::left));
    });
    REQUIRE(run(pair, 2, { 256, 77, 500 }, 40000, 11u) < 2.0e-5f);

    Pair mono(44100.0, 256, lindir::LinearQuality::fine);
    mono.both([] (lindir::LinearPhaseStage& stage)
    {
        stage.setBandTarget(0, band(lindir::EqType::bell, 2000.0f, -8.0f, 3.0f, 12));
        stage.setBandTarget(1, band(lindir::EqType::highCut, 15000.0f, 0.0f, 0.7071f, 96));
    });
    REQUIRE(run(mono, 1, { 256, 13 }, 40000, 5u) < 2.0e-5f);
}

TEST_CASE("Partitioned Linear Phase matches direct convolution through a kernel crossfade and a quality change")
{
    Pair pair(96000.0, 512, lindir::LinearQuality::even);
    pair.both([] (lindir::LinearPhaseStage& stage)
    {
        stage.setBandTarget(0, band(lindir::EqType::bell, 500.0f, 6.0f, 1.0f, 12));
    });

    // A band moves mid-stream: the stage crossfades to a new kernel.
    const float moved = run(pair, 2, { 512, 61 }, 30000, 3u, 9000, [] (lindir::LinearPhaseStage& stage)
    {
        stage.setBandTarget(0, band(lindir::EqType::bell, 700.0f, -3.0f, 2.0f, 12, lindir::StereoPlacement::side));
    });
    REQUIRE(moved < 2.0e-5f);

    // Quality changes the kernel length and the partition count.
    const float requalified = run(pair, 2, { 333 }, 60000, 4u, 1000, [] (lindir::LinearPhaseStage& stage)
    {
        stage.setQuality(lindir::LinearQuality::fine, false);
    });
    REQUIRE(requalified < 2.0e-5f);
}

TEST_CASE("Partitioned Linear Phase picks up correctly after Zero Latency")
{
    // The input spectra keep running while the stage is not heard, so
    // switching to Linear Phase later convolves the real history.
    Pair pair(48000.0, 256, lindir::LinearQuality::even);
    pair.both([] (lindir::LinearPhaseStage& stage)
    {
        stage.setMode(lindir::ProcessingMode::zeroLatency, true);
        stage.setBandTarget(0, band(lindir::EqType::bell, 150.0f, 9.0f, 4.0f, 12));
    });
    const float worst = run(pair, 2, { 256, 100 }, 40000, 9u, 15000, [] (lindir::LinearPhaseStage& stage)
    {
        stage.setMode(lindir::ProcessingMode::linearPhase, false);
    });
    REQUIRE(worst < 2.0e-5f);
}

TEST_CASE("Partitioned Linear Phase costs far less than direct convolution")
{
    double seconds[2] {};

    for (int index = 0; index < 2; ++index)
    {
        lindir::LinearPhaseStage stage;
        stage.setDirectConvolutionForTesting(index == 1);
        stage.prepare(48000.0, 256, lindir::ProcessingMode::linearPhase, lindir::LinearQuality::fine);
        stage.setBandTarget(0, band(lindir::EqType::bell, 1000.0f, 6.0f, 1.0f, 12, lindir::StereoPlacement::mid));
        stage.setBandTarget(1, band(lindir::EqType::lowCut, 40.0f, 0.0f, 0.7071f, 24));
        juce::AudioBuffer<float> buffer(2, 256);
        const auto started = std::chrono::steady_clock::now();

        for (int block = 0; block < 188; ++block)
        {
            for (int sample = 0; sample < 256; ++sample)
            {
                const float value = 0.1f * std::sin(0.03f * static_cast<float>(block * 256 + sample));
                buffer.setSample(0, sample, value);
                buffer.setSample(1, sample, -value);
            }

            stage.captureInput(buffer);
            stage.apply(buffer);
        }

        seconds[index] = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
    }

    WARN("Fine, 48 kHz, mid/side, 1 s: partitioned " << seconds[0] << " s, direct " << seconds[1] << " s");
    REQUIRE(seconds[0] * 4.0 < seconds[1]);
}
