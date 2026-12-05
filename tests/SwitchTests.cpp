// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#include "DSP/EqBank.h"

#include <catch2/catch_test_macros.hpp>

#include <cmath>

namespace
{

constexpr double rate = 48000.0;
constexpr double pi = 3.14159265358979323846;

lindir::BandTarget bell(float hz, float db)
{
    lindir::BandTarget target;
    target.enabled = true;
    target.type = lindir::EqType::bell;
    target.frequencyHz = hz;
    target.gainDb = db;
    target.q = 1.0f;
    return target;
}

// Runs a stereo sine through the bank, one 64-sample block at a time.
// Returns the largest jump between neighbouring output samples, and the
// output in `out` (left channel).
struct Runner
{
    explicit Runner(lindir::EqBank& bankIn, float hzIn, float rightScale = 1.0f)
        : bank(bankIn), hz(hzIn), rightGain(rightScale)
    {
    }

    float run(int samples, std::vector<float>* out = nullptr)
    {
        float largestStep = 0.0f;
        for (int done = 0; done < samples;)
        {
            const int block = std::min(64, samples - done);
            done += block;
            juce::AudioBuffer<float> buffer(2, block);

            for (int i = 0; i < block; ++i)
            {
                const float x = 0.25f * static_cast<float>(std::sin(2.0 * pi * hz * static_cast<double>(phase++) / rate));
                buffer.setSample(0, i, x);
                buffer.setSample(1, i, x * rightGain);
            }

            bank.process(buffer);

            for (int i = 0; i < block; ++i)
            {
                const float y = buffer.getSample(0, i);
                largestStep = std::max(largestStep, std::abs(y - previous));
                previous = y;

                if (out != nullptr)
                    out->push_back(y);
            }
        }

        return largestStep;
    }

    lindir::EqBank& bank;
    float hz;
    float rightGain;
    long phase = 0;
    float previous = 0.0f;
};

} // namespace

TEST_CASE("A type change on a live band fades instead of jumping")
{
    lindir::EqBank bank;
    bank.prepare(rate, 64);
    auto target = bell(1000.0f, 12.0f);
    bank.setTarget(0, target);
    bank.snapTargets();

    Runner runner(bank, 1000.0f);
    // A quarter cycle past a whole number of cycles: the switch lands near a
    // peak, where an instant swap would jump furthest.
    const float steady = runner.run(4800 + 12);

    // +12 dB at 1 kHz becomes a notch at 1 kHz: the level drops from about
    // 1.0 to almost nothing, with no frequency glide to soften it.
    target.type = lindir::EqType::notch;
    target.gainDb = 0.0f;
    bank.setTarget(0, target);
    REQUIRE(bank.isSwitching(0));

    const float during = runner.run(960);
    CHECK_FALSE(bank.isSwitching(0));

    // An instant swap would step by most of the 1.0 peak. The fade keeps every
    // step within the sine's own slope.
    INFO("steady " << steady << " during " << during);
    CHECK(during <= steady * 1.05f);
}

TEST_CASE("After a switch the band nulls against one built with the new settings")
{
    auto finalTarget = bell(2000.0f, -6.0f);
    finalTarget.type = lindir::EqType::highShelf;
    finalTarget.q = 0.7f;

    lindir::EqBank switched;
    switched.prepare(rate, 64);
    switched.setTarget(0, bell(2000.0f, -6.0f));
    switched.snapTargets();
    Runner a(switched, 3000.0f);
    a.run(2048);
    switched.setTarget(0, finalTarget);
    a.run(4096);

    lindir::EqBank fresh;
    fresh.prepare(rate, 64);
    fresh.setTarget(0, finalTarget);
    fresh.snapTargets();
    Runner b(fresh, 3000.0f);
    b.run(2048 + 4096);

    std::vector<float> left;
    std::vector<float> right;
    a.run(2048, &left);
    b.run(2048, &right);
    REQUIRE(left.size() == right.size());

    float worst = 0.0f;

    for (size_t i = 0; i < left.size(); ++i)
        worst = std::max(worst, std::abs(left[i] - right[i]));

    CHECK(worst < 1.0e-4f);
}

TEST_CASE("A placement change on a live band fades instead of clearing state mid-signal")
{
    lindir::EqBank bank;
    bank.prepare(rate, 64);
    auto target = bell(500.0f, 12.0f);
    bank.setTarget(0, target);
    bank.snapTargets();

    // Left and right differ, so a side-only band sees a real signal.
    Runner runner(bank, 500.0f, 0.2f);
    const float steady = runner.run(4800 + 24);

    target.placement = lindir::StereoPlacement::side;
    bank.setTarget(0, target);
    REQUIRE(bank.isSwitching(0));
    const float during = runner.run(960);
    CHECK_FALSE(bank.isSwitching(0));
    INFO("steady " << steady << " during " << during);
    CHECK(during <= steady * 1.05f);
}

TEST_CASE("A switch on a disabled band is immediate")
{
    lindir::EqBank bank;
    bank.prepare(rate, 64);
    auto target = bell(1000.0f, 6.0f);
    target.enabled = false;
    bank.setTarget(0, target);
    bank.snapTargets();

    target.type = lindir::EqType::notch;
    bank.setTarget(0, target);
    CHECK_FALSE(bank.isSwitching(0));
}
