// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#include "PluginProcessor.h"

#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <cmath>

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

            const double input = static_cast<double>(buffer.getSample(0, sample));
            const double dry = 0.1 * std::sin(2.0 * pi * frequency * static_cast<double>(done + sample) / sampleRate);
            inputEnergy += dry * dry;
            outputEnergy += input * input;
        }

        done += count;
    }

    REQUIRE(inputEnergy > 0.0);
    return static_cast<float>(10.0 * std::log10(outputEnergy / inputEnergy));
}

double warped(double frequency, double cutoff, double sampleRate)
{
    return std::tan(pi * frequency / sampleRate) / std::tan(pi * cutoff / sampleRate);
}

// Bells and shelves are matched to the analog curve at the true frequency.
// Cuts are still the bilinear Butterworth, on the warped axis above.
double analogRatio(double frequency, double cutoff)
{
    return frequency / cutoff;
}

double bellExpected(double frequency, double cutoff, double q, double gainDb, double sampleRate)
{
    juce::ignoreUnused(sampleRate);
    const double A = std::pow(10.0, gainDb / 40.0);
    const double w = analogRatio(frequency, cutoff);
    const double k = 1.0 / q;
    const double w2 = w * w;
    const double numerator = (1.0 - w2) * (1.0 - w2) + (A * k * w) * (A * k * w);
    const double denominator = (1.0 - w2) * (1.0 - w2) + ((k / A) * w) * ((k / A) * w);
    return 10.0 * std::log10(numerator / denominator);
}

double lowShelfExpected(double frequency, double cutoff, double q, double gainDb, double sampleRate)
{
    juce::ignoreUnused(sampleRate);
    const double A = std::pow(10.0, gainDb / 40.0);
    const double w = analogRatio(frequency, cutoff);
    const double a = std::sqrt(A) / q;
    const double numerator = std::hypot(A * (A - w * w), A * a * w);
    const double denominator = std::hypot(1.0 - A * w * w, a * w);
    return 20.0 * std::log10(numerator / denominator);
}

double highShelfExpected(double frequency, double cutoff, double q, double gainDb, double sampleRate)
{
    juce::ignoreUnused(sampleRate);
    const double A = std::pow(10.0, gainDb / 40.0);
    const double w = analogRatio(frequency, cutoff);
    const double a = std::sqrt(A) / q;
    const double numerator = std::hypot(A * (1.0 - A * w * w), A * a * w);
    const double denominator = std::hypot(A - w * w, a * w);
    return 20.0 * std::log10(numerator / denominator);
}

double butterworthDb(double frequency, double cutoff, double sampleRate, int order, bool highpass)
{
    const double w = warped(frequency, cutoff, sampleRate);
    const double power = std::pow(w, 2.0 * static_cast<double>(order));

    if (highpass)
        return 10.0 * std::log10(power / (1.0 + power));

    return 10.0 * std::log10(1.0 / (1.0 + power));
}

bool finiteBuffer(const juce::AudioBuffer<float>& buffer)
{
    for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
    {
        const float* data = buffer.getReadPointer(channel);

        for (int sample = 0; sample < buffer.getNumSamples(); ++sample)
        {
            if (! std::isfinite(data[sample]) || std::abs(data[sample]) > 20.0f)
                return false;
        }
    }

    return true;
}

} // namespace

TEST_CASE("Bell magnitude matches the analog cookbook curve")
{
    constexpr double sampleRate = 48000.0;
    const double cases[][4] = {
        { 1000.0, 1.0, 6.0, 1000.0 },
        { 1000.0, 1.0, 6.0, 200.0 },
        { 1000.0, 1.0, 6.0, 4000.0 },
        { 400.0, 2.0, -8.0, 400.0 },
        { 400.0, 2.0, -8.0, 120.0 },
        { 2500.0, 0.5, 12.0, 2500.0 },
        { 8000.0, 1.4, 5.0, 8000.0 },
    };

    for (const auto& row : cases)
    {
        lindir::LindirEQAudioProcessor processor;
        setBand(processor, 0, true, lindir::EqType::bell,
                static_cast<float>(row[0]), static_cast<float>(row[2]), static_cast<float>(row[1]), 12);
        prepare(processor, sampleRate, 256);
        const float measured = measureDb(processor, row[3], sampleRate, 16000, 8000);
        const double expected = bellExpected(row[3], row[0], row[1], row[2], sampleRate);
        REQUIRE(std::abs(measured - expected) < 0.2f);
    }
}

TEST_CASE("Shelves match the analog cookbook curve and keep their outer gains")
{
    constexpr double sampleRate = 48000.0;

    lindir::LindirEQAudioProcessor low;
    setBand(low, 0, true, lindir::EqType::lowShelf, 1000.0f, 6.0f, lindir::butterworthQ, 12);
    prepare(low, sampleRate, 256);
    REQUIRE(std::abs(measureDb(low, 40.0, sampleRate, 12000, 8000) - 6.0f) < 0.25f);
    REQUIRE(std::abs(measureDb(low, 1000.0, sampleRate, 12000, 8000)
                     - static_cast<float>(lowShelfExpected(1000.0, 1000.0, lindir::butterworthQ, 6.0, sampleRate))) < 0.25f);
    REQUIRE(std::abs(measureDb(low, 8000.0, sampleRate, 12000, 8000)) < 0.3f);

    lindir::LindirEQAudioProcessor high;
    setBand(high, 3, true, lindir::EqType::highShelf, 2000.0f, -4.0f, 0.9f, 12);
    prepare(high, sampleRate, 256);
    REQUIRE(std::abs(measureDb(high, 80.0, sampleRate, 12000, 8000)) < 0.35f);
    REQUIRE(std::abs(measureDb(high, 12000.0, sampleRate, 12000, 8000)
                     - static_cast<float>(highShelfExpected(12000.0, 2000.0, 0.9, -4.0, sampleRate))) < 0.35f);

    lindir::LindirEQAudioProcessor gentle;
    setBand(gentle, 0, true, lindir::EqType::lowShelf, 1000.0f, 12.0f, lindir::butterworthQ, 6);
    prepare(gentle, sampleRate, 256);
    lindir::LindirEQAudioProcessor steep;
    setBand(steep, 0, true, lindir::EqType::lowShelf, 1000.0f, 12.0f, lindir::butterworthQ, 24);
    prepare(steep, sampleRate, 256);
    const float gentleMid = measureDb(gentle, 250.0, sampleRate, 12000, 8000);
    const float steepMid = measureDb(steep, 250.0, sampleRate, 12000, 8000);
    REQUIRE(steepMid > gentleMid);
    REQUIRE(std::abs(measureDb(steep, 30.0, sampleRate, 16000, 8000) - 12.0f) < 0.4f);
}

TEST_CASE("Bells and shelves keep their analog shape near Nyquist")
{
    // Frequency, Q, gain, where to measure, and the sample rate. A bilinear
    // bell or shelf this high is squeezed toward Nyquist: the old design read
    // 2.7 dB low for the 12 kHz bell at 18 kHz, 3.6 dB short of the -9 dB
    // bell at 19 kHz, 5.5 dB low for the 18 kHz bell at 19.5 kHz, and about
    // 0.8 dB off for both shelves.
    struct Row
    {
        lindir::EqType type;
        double frequency;
        double q;
        double gain;
        double measureAt;
        double sampleRate;
        float toleranceDb;
    };

    // The fit is loosest in the last few hundred hertz below Nyquist, so the
    // rows measured there allow a little more.
    const Row rows[] = {
        { lindir::EqType::bell, 12000.0, 1.0, 6.0, 18000.0, 44100.0, 0.3f },
        { lindir::EqType::bell, 12000.0, 1.0, 6.0, 9000.0, 44100.0, 0.2f },
        { lindir::EqType::bell, 15000.0, 0.7, -9.0, 19000.0, 48000.0, 0.6f },
        { lindir::EqType::bell, 18000.0, 2.0, 8.0, 19500.0, 44100.0, 1.0f },
        { lindir::EqType::highShelf, 12000.0, 1.0, -8.0, 17000.0, 44100.0, 0.2f },
        { lindir::EqType::lowShelf, 12000.0, 1.0, 6.0, 16000.0, 44100.0, 0.2f },
    };

    for (const auto& row : rows)
    {
        lindir::LindirEQAudioProcessor processor;
        setBand(processor, 0, true, row.type, static_cast<float>(row.frequency),
                static_cast<float>(row.gain), static_cast<float>(row.q), 12);
        prepare(processor, row.sampleRate, 256);
        const float measured = measureDb(processor, row.measureAt, row.sampleRate, 12000, 8000);
        double expected = 0.0;

        if (row.type == lindir::EqType::bell)
            expected = bellExpected(row.measureAt, row.frequency, row.q, row.gain, row.sampleRate);
        else if (row.type == lindir::EqType::lowShelf)
            expected = lowShelfExpected(row.measureAt, row.frequency, row.q, row.gain, row.sampleRate);
        else
            expected = highShelfExpected(row.measureAt, row.frequency, row.q, row.gain, row.sampleRate);

        INFO("type " << static_cast<int>(row.type) << " at " << row.frequency << " Hz, measured at "
                     << row.measureAt << " Hz: " << measured << " dB, analog " << expected << " dB");
        REQUIRE(std::abs(measured - static_cast<float>(expected)) < row.toleranceDb);
    }
}

TEST_CASE("The drawn bell and shelf curves stay on the analog curve up to 20 kHz")
{
    // The curve the editor draws is the designed coefficients, so this covers
    // the whole fit, not just a few sines. Typical settings: Q up to 8 for a
    // bell, up to 2 for a shelf, gains up to 18 dB, centre up to 16 kHz.
    for (const double sampleRate : { 44100.0, 48000.0, 96000.0 })
    {
        const double top = std::min(20000.0, 0.49 * sampleRate);
        double worst = 0.0;

        for (const double frequency : { 40.0, 200.0, 1000.0, 4000.0, 8000.0, 12000.0, 16000.0 })
            for (const double q : { 0.3, 0.7071, 1.0, 2.0, 8.0 })
                for (const double gain : { -18.0, -6.0, -1.0, 1.0, 6.0, 18.0 })
                    for (const auto type : { lindir::EqType::bell, lindir::EqType::lowShelf, lindir::EqType::highShelf })
                    {
                        if (type != lindir::EqType::bell && q > 2.0)
                            continue;

                        lindir::BandTarget band;
                        band.enabled = true;
                        band.type = type;
                        band.frequencyHz = static_cast<float>(frequency);
                        band.gainDb = static_cast<float>(gain);
                        band.q = static_cast<float>(q);
                        band.slopeIndex = lindir::slopeIndexForDb(12);

                        for (int point = 0; point < 200; ++point)
                        {
                            const double hz = 20.0 * std::pow(top / 20.0, point / 199.0);
                            const double drawn = lindir::bandMagnitudeDb(band, hz, sampleRate);
                            double analog = 0.0;

                            if (type == lindir::EqType::bell)
                                analog = bellExpected(hz, frequency, q, gain, sampleRate);
                            else if (type == lindir::EqType::lowShelf)
                                analog = lowShelfExpected(hz, frequency, q, gain, sampleRate);
                            else
                                analog = highShelfExpected(hz, frequency, q, gain, sampleRate);

                            worst = std::max(worst, std::abs(drawn - analog));
                        }
                    }

        WARN("worst drawn-vs-analog error at " << sampleRate << " Hz: " << worst << " dB");
        REQUIRE(worst < (sampleRate > 50000.0 ? 0.3 : 1.25));
    }
}

TEST_CASE("A narrow low bell is still exact at a high sample rate")
{
    // Far below Nyquist the analog curve has settled, so the band keeps the
    // bilinear design, which is exact there.
    lindir::BandTarget band;
    band.enabled = true;
    band.type = lindir::EqType::bell;
    band.frequencyHz = 100.0f;
    band.gainDb = 1.0f;
    band.q = 40.0f;

    for (const double hz : { 95.0, 99.0, 100.0, 101.0, 105.0 })
        REQUIRE(std::abs(lindir::bandMagnitudeDb(band, hz, 96000.0) - bellExpected(hz, 100.0, 40.0, 1.0, 96000.0)) < 0.02);
}

TEST_CASE("Cut slopes follow Butterworth and the requested order")
{
    constexpr double sampleRate = 48000.0;
    const int slopes[] = { 6, 12, 18, 24, 36, 48, 72, 96 };

    for (const int slope : slopes)
    {
        const int order = slope / 6;
        lindir::LindirEQAudioProcessor processor;
        setBand(processor, 1, true, lindir::EqType::lowCut, 1000.0f, 0.0f, lindir::butterworthQ, slope);
        prepare(processor, sampleRate, 256);

        const double low = 40.0;
        const double high = 80.0;
        const double expectedLow = butterworthDb(low, 1000.0, sampleRate, order, true);
        const double expectedHigh = butterworthDb(high, 1000.0, sampleRate, order, true);

        if (expectedLow > -70.0 && expectedHigh > -70.0)
        {
            const float measuredLow = measureDb(processor, low, sampleRate, 16000, 12000);
            const float measuredHigh = measureDb(processor, high, sampleRate, 16000, 12000);
            REQUIRE(std::abs(measuredLow - expectedLow) < 0.6f);
            REQUIRE(std::abs(measuredHigh - expectedHigh) < 0.6f);
            REQUIRE(std::abs((measuredHigh - measuredLow) - (expectedHigh - expectedLow)) < 0.5f);
        }

        const double analyticOctave = butterworthDb(80.0, 1000.0, sampleRate, order, true)
                                    - butterworthDb(40.0, 1000.0, sampleRate, order, true);
        REQUIRE(std::abs(analyticOctave - static_cast<double>(slope)) < 1.2);
    }

    lindir::LindirEQAudioProcessor highCut;
    setBand(highCut, 0, true, lindir::EqType::highCut, 200.0f, 0.0f, lindir::butterworthQ, 24);
    prepare(highCut, sampleRate, 256);
    const float at2k = measureDb(highCut, 2000.0, sampleRate, 12000, 8000);
    const float at4k = measureDb(highCut, 4000.0, sampleRate, 12000, 8000);
    const double expected2k = butterworthDb(2000.0, 200.0, sampleRate, 4, false);
    const double expected4k = butterworthDb(4000.0, 200.0, sampleRate, 4, false);
    REQUIRE(std::abs(at2k - expected2k) < 0.6f);
    REQUIRE(std::abs(at4k - expected4k) < 0.6f);
    REQUIRE(at2k - at4k > 20.0f);
}

TEST_CASE("Notch is deep and band pass peaks at its gain")
{
    constexpr double sampleRate = 48000.0;

    lindir::LindirEQAudioProcessor notch;
    setBand(notch, 0, true, lindir::EqType::notch, 3000.0f, 0.0f, 4.0f, 12);
    prepare(notch, sampleRate, 256);
    REQUIRE(measureDb(notch, 3000.0, sampleRate, 20000, 8000) < -60.0f);
    REQUIRE(std::abs(measureDb(notch, 400.0, sampleRate, 12000, 8000)) < 0.4f);

    lindir::LindirEQAudioProcessor bandPass;
    setBand(bandPass, 2, true, lindir::EqType::bandPass, 1000.0f, 3.0f, 2.0f, 12);
    prepare(bandPass, sampleRate, 256);
    REQUIRE(std::abs(measureDb(bandPass, 1000.0, sampleRate, 16000, 8000) - 3.0f) < 0.2f);
    REQUIRE(measureDb(bandPass, 1000.0, sampleRate, 8000, 4000) - measureDb(bandPass, 200.0, sampleRate, 8000, 4000) > 10.0f);
}

TEST_CASE("Tilt shelves around its centre frequency")
{
    constexpr double sampleRate = 48000.0;
    lindir::LindirEQAudioProcessor processor;
    setBand(processor, 0, true, lindir::EqType::tilt, 1000.0f, 6.0f, lindir::butterworthQ, 6);
    prepare(processor, sampleRate, 256);
    REQUIRE(std::abs(measureDb(processor, 40.0, sampleRate, 16000, 8000) - (-6.0f)) < 0.5f);
    REQUIRE(std::abs(measureDb(processor, 12000.0, sampleRate, 12000, 8000) - 6.0f) < 0.6f);
}

TEST_CASE("A disabled band and a 0 dB bell null")
{
    constexpr double sampleRate = 48000.0;
    lindir::LindirEQAudioProcessor disabled;
    setBand(disabled, 0, true, lindir::EqType::lowCut, 400.0f, 0.0f, 4.0f, 48);
    setBand(disabled, 0, false, lindir::EqType::lowCut, 400.0f, 0.0f, 4.0f, 48);
    prepare(disabled, sampleRate, 128);

    juce::AudioBuffer<float> input(2, 256);
    for (int sample = 0; sample < input.getNumSamples(); ++sample)
    {
        const float value = 0.2f * std::sin(0.05f * static_cast<float>(sample));
        input.setSample(0, sample, value);
        input.setSample(1, sample, value * 0.5f);
    }

    auto output = input;
    juce::MidiBuffer midi;
    disabled.processBlock(output, midi);

    for (int channel = 0; channel < 2; ++channel)
        for (int sample = 0; sample < output.getNumSamples(); ++sample)
            REQUIRE(output.getSample(channel, sample) == input.getSample(channel, sample));

    lindir::LindirEQAudioProcessor bell;
    setBand(bell, 4, true, lindir::EqType::bell, 1800.0f, 0.0f, 8.0f, 12);
    prepare(bell, sampleRate, 128);
    output = input;
    bell.processBlock(output, midi);

    for (int channel = 0; channel < 2; ++channel)
        for (int sample = 0; sample < output.getNumSamples(); ++sample)
            REQUIRE(output.getSample(channel, sample) == input.getSample(channel, sample));
}

TEST_CASE("Fast parameter sweeps stay finite and bounded")
{
    constexpr double sampleRate = 48000.0;
    lindir::LindirEQAudioProcessor processor;
    setBand(processor, 0, true, lindir::EqType::bell, 100.0f, 6.0f, 8.0f, 12);
    setBand(processor, 1, true, lindir::EqType::lowCut, 80.0f, 0.0f, 2.0f, 24);
    prepare(processor, sampleRate, 128);

    auto* frequency = parameter<juce::AudioParameterFloat>(processor, lindir::ParameterIDs::bandId(0, lindir::ParameterIDs::frequency));
    auto* gain = parameter<juce::AudioParameterFloat>(processor, lindir::ParameterIDs::bandId(0, lindir::ParameterIDs::gain));
    juce::MidiBuffer midi;
    constexpr int blockSize = 128;
    constexpr int blocks = 80;

    for (int block = 0; block < blocks; ++block)
    {
        const float phase = static_cast<float>(block) / static_cast<float>(blocks - 1);
        *frequency = 80.0f * std::pow(15000.0f / 80.0f, phase);
        *gain = -18.0f + 30.0f * phase;

        juce::AudioBuffer<float> buffer(2, blockSize);

        for (int sample = 0; sample < blockSize; ++sample)
        {
            const float value = 0.1f * std::sin(0.07f * static_cast<float>(block * blockSize + sample));
            buffer.setSample(0, sample, value);
            buffer.setSample(1, sample, value * 0.8f);
        }

        processor.processBlock(buffer, midi);
        REQUIRE(finiteBuffer(buffer));
    }

    REQUIRE(processor.getLatencySamples() == 0);
}

TEST_CASE("Band state round-trips and reports zero latency")
{
    lindir::LindirEQAudioProcessor original;
    setBand(original, 5, true, lindir::EqType::bell, 1750.0f, -3.5f, 1.7f, 12);
    setBand(original, 6, true, lindir::EqType::highCut, 9000.0f, 0.0f, lindir::butterworthQ, 18);

    juce::MemoryBlock stored;
    original.getStateInformation(stored);

    lindir::LindirEQAudioProcessor restored;
    restored.setStateInformation(stored.getData(), static_cast<int>(stored.getSize()));
    const auto bell = restored.getState().bandTarget(5);
    const auto cut = restored.getState().bandTarget(6);
    REQUIRE(bell.enabled);
    REQUIRE(bell.type == lindir::EqType::bell);
    REQUIRE(std::abs(bell.frequencyHz - 1750.0f) < 1.0f);
    REQUIRE(std::abs(bell.gainDb - (-3.5f)) < 0.02f);
    REQUIRE(std::abs(bell.q - 1.7f) < 0.02f);
    REQUIRE(cut.enabled);
    REQUIRE(cut.type == lindir::EqType::highCut);
    REQUIRE(lindir::slopeDbForIndex(cut.slopeIndex) == 18);

    prepare(restored, 48000.0, 256);
    REQUIRE(restored.getLatencySamples() == 0);

    lindir::LindirEQAudioProcessor reference;
    setBand(reference, 5, true, lindir::EqType::bell, bell.frequencyHz, bell.gainDb, bell.q, 12);
    setBand(reference, 6, true, lindir::EqType::highCut, cut.frequencyHz, 0.0f, cut.q, 18);
    prepare(reference, 48000.0, 256);

    juce::AudioBuffer<float> input(2, 256);
    for (int sample = 0; sample < input.getNumSamples(); ++sample)
    {
        const float value = 0.15f * std::sin(0.11f * static_cast<float>(sample));
        input.setSample(0, sample, value);
        input.setSample(1, sample, -0.5f * value);
    }

    auto fromRestored = input;
    auto fromReference = input;
    juce::MidiBuffer midi;
    restored.processBlock(fromRestored, midi);
    reference.processBlock(fromReference, midi);

    for (int channel = 0; channel < 2; ++channel)
        for (int sample = 0; sample < input.getNumSamples(); ++sample)
            REQUIRE(std::abs(fromRestored.getSample(channel, sample) - fromReference.getSample(channel, sample)) < 1.0e-4f);
}

TEST_CASE("Several bands in series stay finite")
{
    constexpr double sampleRate = 48000.0;
    lindir::LindirEQAudioProcessor processor;
    setBand(processor, 0, true, lindir::EqType::lowCut, 70.0f, 0.0f, lindir::butterworthQ, 12);
    setBand(processor, 1, true, lindir::EqType::lowShelf, 140.0f, 2.0f, 0.7f, 12);
    setBand(processor, 2, true, lindir::EqType::bell, 450.0f, -2.5f, 1.1f, 12);
    setBand(processor, 3, true, lindir::EqType::bell, 2500.0f, 3.0f, 1.3f, 12);
    setBand(processor, 4, true, lindir::EqType::highShelf, 8000.0f, 2.5f, 0.7f, 12);
    prepare(processor, sampleRate, 256);

    const float atLow = measureDb(processor, 30.0, sampleRate, 12000, 8000);
    const float atBell = measureDb(processor, 2500.0, sampleRate, 12000, 8000);
    REQUIRE(atLow < -10.0f);
    REQUIRE(atBell > 0.5f);

    const auto started = std::chrono::steady_clock::now();
    juce::MidiBuffer midi;
    juce::AudioBuffer<float> buffer(2, 256);

    for (int block = 0; block < 188; ++block)
    {
        for (int sample = 0; sample < buffer.getNumSamples(); ++sample)
        {
            const float value = 0.1f * std::sin(0.03f * static_cast<float>(block * 256 + sample));
            buffer.setSample(0, sample, value);
            buffer.setSample(1, sample, value);
        }

        processor.processBlock(buffer, midi);
        REQUIRE(finiteBuffer(buffer));
    }

    const auto elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
    const double audioSeconds = (188.0 * 256.0) / sampleRate;
    WARN("Five-band stereo render of " << audioSeconds << " s took " << elapsed << " s");
    REQUIRE(elapsed < audioSeconds * 8.0);
}

TEST_CASE("A full bank of settled bells stays inside a realtime budget")
{
    constexpr double sampleRate = 48000.0;
    lindir::LindirEQAudioProcessor processor;

    for (int index = 0; index < lindir::maxBands; ++index)
    {
        const float frequency = 40.0f * std::pow(2.0f, static_cast<float>(index) * 0.35f);
        const float gain = (index % 2 == 0) ? 3.0f : -3.0f;
        setBand(processor, index, true, lindir::EqType::bell, frequency, gain, 1.2f, 12);
    }

    prepare(processor, sampleRate, 256);

    const auto started = std::chrono::steady_clock::now();
    juce::MidiBuffer midi;
    juce::AudioBuffer<float> buffer(2, 256);

    for (int block = 0; block < 188; ++block)
    {
        for (int sample = 0; sample < buffer.getNumSamples(); ++sample)
        {
            const float value = 0.05f * std::sin(0.02f * static_cast<float>(block * 256 + sample));
            buffer.setSample(0, sample, value);
            buffer.setSample(1, sample, -value);
        }

        processor.processBlock(buffer, midi);
        REQUIRE(finiteBuffer(buffer));
    }

    const auto elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
    const double audioSeconds = (188.0 * 256.0) / sampleRate;
    WARN("24 settled bells, " << audioSeconds << " s stereo, took " << elapsed << " s");
    REQUIRE(elapsed < audioSeconds * 4.0);
}

TEST_CASE("Steep cuts stay finite while the cutoff is swept")
{
    constexpr double sampleRate = 48000.0;
    lindir::LindirEQAudioProcessor processor;

    for (int index = 0; index < lindir::maxBands; ++index)
        setBand(processor, index, true, lindir::EqType::lowCut, 80.0f + 30.0f * static_cast<float>(index),
                0.0f, lindir::butterworthQ, 96);

    prepare(processor, sampleRate, 128);

    const auto started = std::chrono::steady_clock::now();
    juce::MidiBuffer midi;
    juce::AudioBuffer<float> buffer(2, 128);

    for (int block = 0; block < 80; ++block)
    {
        const float cutoff = 80.0f + (15000.0f - 80.0f) * (static_cast<float>(block) / 79.0f);
        setBand(processor, 0, true, lindir::EqType::lowCut, cutoff, 0.0f, lindir::butterworthQ, 96);

        for (int sample = 0; sample < buffer.getNumSamples(); ++sample)
        {
            const float value = 0.1f * std::sin(0.05f * static_cast<float>(block * 128 + sample));
            buffer.setSample(0, sample, value);
            buffer.setSample(1, sample, value);
        }

        processor.processBlock(buffer, midi);
        REQUIRE(finiteBuffer(buffer));
    }

    const auto elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
    const double audioSeconds = (80.0 * 128.0) / sampleRate;
    WARN("24 bands at 96 dB/oct, one cutoff swept, " << audioSeconds << " s stereo, took " << elapsed << " s");
    REQUIRE(elapsed < audioSeconds * 20.0);
}
