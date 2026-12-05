// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#include "SpectrumTap.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace lindir
{
namespace
{
constexpr int queueCapacity = SpectrumTap::fftSize * 2;
constexpr float silenceDb = -96.0f;

float averageSample(const juce::AudioBuffer<float>& buffer, int index) noexcept
{
    const int channels = std::max(1, buffer.getNumChannels());
    double sum = 0.0;

    for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
        sum += static_cast<double>(buffer.getSample(channel, index));

    return static_cast<float>(sum / static_cast<double>(channels));
}
} // namespace

SpectrumTap::SpectrumTap()
{
    preQueue.assign(static_cast<std::size_t>(queueCapacity), 0.0f);
    postQueue.assign(static_cast<std::size_t>(queueCapacity), 0.0f);
    sideQueue.assign(static_cast<std::size_t>(queueCapacity), 0.0f);
    preHistory.assign(static_cast<std::size_t>(fftSize), 0.0f);
    postHistory.assign(static_cast<std::size_t>(fftSize), 0.0f);
    sideHistory.assign(static_cast<std::size_t>(fftSize), 0.0f);
    window.assign(static_cast<std::size_t>(fftSize), 0.0f);
    fftBlock.assign(static_cast<std::size_t>(fftSize * 2), 0.0f);
    preTarget.fill(silenceDb);
    postTarget.fill(silenceDb);
    sideTarget.fill(silenceDb);
    preSmooth.fill(silenceDb);
    postSmooth.fill(silenceDb);
    sideSmooth.fill(silenceDb);

    windowSum = 0.0;

    for (int index = 0; index < fftSize; ++index)
    {
        const double phase = 6.28318530717958647692 * static_cast<double>(index) / static_cast<double>(fftSize);
        const float value = static_cast<float>(0.5 - 0.5 * std::cos(phase));
        window[static_cast<std::size_t>(index)] = value;
        windowSum += static_cast<double>(value);
    }

    if (windowSum < 1.0)
        windowSum = 1.0;
}

void SpectrumTap::prepare(double newSampleRate) noexcept
{
    if (newSampleRate > 1000.0)
        sampleRateHz = newSampleRate;

    reset();
}

void SpectrumTap::reset() noexcept
{
    preFifo.reset();
    postFifo.reset();
    sideFifo.reset();
    std::fill(preHistory.begin(), preHistory.end(), 0.0f);
    std::fill(postHistory.begin(), postHistory.end(), 0.0f);
    std::fill(sideHistory.begin(), sideHistory.end(), 0.0f);
    preWrite = 0;
    postWrite = 0;
    sideWrite = 0;
    preCount = 0;
    postCount = 0;
    sideCount = 0;
    samplesSinceFft = 0;
    primed = false;
    pendingPre.store(0, std::memory_order_relaxed);
    pendingPost.store(0, std::memory_order_relaxed);
    preTarget.fill(silenceDb);
    postTarget.fill(silenceDb);
    sideTarget.fill(silenceDb);
    preSmooth.fill(silenceDb);
    postSmooth.fill(silenceDb);
    sideSmooth.fill(silenceDb);
}

void SpectrumTap::setCapturing(bool shouldCapture) noexcept
{
    capturing.store(shouldCapture, std::memory_order_relaxed);
}

void SpectrumTap::writeFifo(juce::AbstractFifo& fifo, std::vector<float>& destination, const float* data, int numSamples) noexcept
{
    if (data == nullptr || numSamples <= 0)
        return;

    int start1 = 0;
    int size1 = 0;
    int start2 = 0;
    int size2 = 0;
    fifo.prepareToWrite(numSamples, start1, size1, start2, size2);

    if (size1 > 0)
        std::memcpy(destination.data() + start1, data, static_cast<std::size_t>(size1) * sizeof(float));

    if (size2 > 0)
        std::memcpy(destination.data() + start2, data + size1, static_cast<std::size_t>(size2) * sizeof(float));

    fifo.finishedWrite(size1 + size2);
}

void SpectrumTap::pushMono(juce::AbstractFifo& fifo, std::vector<float>& destination, const juce::AudioBuffer<float>& buffer) noexcept
{
    const int count = std::min(buffer.getNumSamples(), fifo.getFreeSpace());

    if (count <= 0)
        return;

    float mono[256];
    int written = 0;

    while (written < count)
    {
        const int chunk = std::min(256, count - written);

        for (int index = 0; index < chunk; ++index)
            mono[index] = averageSample(buffer, written + index);

        writeFifo(fifo, destination, mono, chunk);
        written += chunk;
    }
}

void SpectrumTap::pushPre(const juce::AudioBuffer<float>& buffer) noexcept
{
    if (! capturing.load(std::memory_order_relaxed))
        return;

    const int space = preFifo.getFreeSpace();
    const int count = std::min(buffer.getNumSamples(), space);

    if (count <= 0)
    {
        pendingPre.store(0, std::memory_order_relaxed);
        return;
    }

    pushMono(preFifo, preQueue, buffer);
    pendingPre.store(count, std::memory_order_relaxed);
}

void SpectrumTap::pushPost(const juce::AudioBuffer<float>& buffer) noexcept
{
    if (! capturing.load(std::memory_order_relaxed))
        return;

    const int count = std::min(pendingPre.exchange(0, std::memory_order_relaxed), buffer.getNumSamples());

    if (count <= 0)
        return;

    float mono[256];
    int written = 0;

    while (written < count)
    {
        const int chunk = std::min(256, count - written);

        for (int index = 0; index < chunk; ++index)
            mono[index] = averageSample(buffer, written + index);

        writeFifo(postFifo, postQueue, mono, chunk);
        written += chunk;
    }
}

void SpectrumTap::pushDry(const juce::AudioBuffer<float>& buffer) noexcept
{
    pushPre(buffer);
    pushPost(buffer);
}

void SpectrumTap::pushSidechain(const juce::AudioBuffer<float>& buffer) noexcept
{
    if (! capturing.load(std::memory_order_relaxed))
        return;

    pushMono(sideFifo, sideQueue, buffer);
}

void SpectrumTap::readIntoHistory(juce::AbstractFifo& fifo, std::vector<float>& source, std::vector<float>& history,
                                  int& writeIndex, int& count) noexcept
{
    const int available = fifo.getNumReady();

    if (available <= 0)
        return;

    int start1 = 0;
    int size1 = 0;
    int start2 = 0;
    int size2 = 0;
    fifo.prepareToRead(available, start1, size1, start2, size2);

    auto take = [&] (int start, int size)
    {
        for (int index = 0; index < size; ++index)
        {
            history[static_cast<std::size_t>(writeIndex)] = source[static_cast<std::size_t>(start + index)];
            writeIndex = (writeIndex + 1) % fftSize;
            count = std::min(fftSize, count + 1);
        }
    };

    take(start1, size1);
    take(start2, size2);
    fifo.finishedRead(size1 + size2);
    samplesSinceFft += size1 + size2;
}

void SpectrumTap::analyse(const std::vector<float>& history, int writeIndex, std::array<float, displayBins>& target) noexcept
{
    std::fill(fftBlock.begin(), fftBlock.end(), 0.0f);

    for (int index = 0; index < fftSize; ++index)
    {
        const int source = (writeIndex + index) % fftSize;
        fftBlock[static_cast<std::size_t>(index)] = history[static_cast<std::size_t>(source)] * window[static_cast<std::size_t>(index)];
    }

    fft.performFrequencyOnlyForwardTransform(fftBlock.data(), true);

    const double binHz = sampleRateHz / static_cast<double>(fftSize);
    const double scale = 2.0 / windowSum;

    for (int index = 0; index < displayBins; ++index)
    {
        const float hz = displayHz(index);

        if (static_cast<double>(hz) >= sampleRateHz * 0.49)
        {
            target[static_cast<std::size_t>(index)] = silenceDb;
            continue;
        }

        const double position = static_cast<double>(hz) / binHz;
        const int lower = std::max(0, std::min(fftSize / 2, static_cast<int>(position)));
        const int upper = std::min(fftSize / 2, lower + 1);
        const float fraction = static_cast<float>(position - static_cast<double>(lower));
        const float lowerMag = fftBlock[static_cast<std::size_t>(lower)];
        const float upperMag = fftBlock[static_cast<std::size_t>(upper)];
        const float magnitude = std::max(0.0f, lowerMag + (upperMag - lowerMag) * fraction);
        const double amplitude = static_cast<double>(magnitude) * scale;
        target[static_cast<std::size_t>(index)] = amplitude < 1.0e-8
                                                      ? silenceDb
                                                      : static_cast<float>(20.0 * std::log10(amplitude));
    }
}

void SpectrumTap::smoothTowards(std::array<float, displayBins>& smooth, const std::array<float, displayBins>& target) noexcept
{
    for (int index = 0; index < displayBins; ++index)
    {
        const float measured = target[static_cast<std::size_t>(index)];
        float& value = smooth[static_cast<std::size_t>(index)];
        const float coefficient = measured > value ? 0.55f : 0.16f;
        value += (measured - value) * coefficient;

        if (value < silenceDb)
            value = silenceDb;
    }
}

void SpectrumTap::consume() noexcept
{
    const int before = samplesSinceFft;
    readIntoHistory(preFifo, preQueue, preHistory, preWrite, preCount);
    const int preAdvance = samplesSinceFft - before;
    readIntoHistory(postFifo, postQueue, postHistory, postWrite, postCount);
    // post read also adds to samplesSinceFft; keep the hop based on one stream.
    samplesSinceFft = before + preAdvance;
    const int afterMain = samplesSinceFft;
    readIntoHistory(sideFifo, sideQueue, sideHistory, sideWrite, sideCount);
    samplesSinceFft = afterMain;

    const bool ready = preCount >= fftSize && postCount >= fftSize && samplesSinceFft >= fftSize / 2;

    if (ready)
    {
        analyse(preHistory, preWrite, preTarget);
        analyse(postHistory, postWrite, postTarget);

        sideFresh = sideCount >= fftSize;

        if (sideFresh)
            analyse(sideHistory, sideWrite, sideTarget);

        samplesSinceFft = 0;
        ++analyses;
        primed = true;
    }
    else if (primed && preAdvance == 0)
    {
        for (int index = 0; index < displayBins; ++index)
        {
            preTarget[static_cast<std::size_t>(index)] = std::max(silenceDb, preTarget[static_cast<std::size_t>(index)] - 2.0f);
            postTarget[static_cast<std::size_t>(index)] = std::max(silenceDb, postTarget[static_cast<std::size_t>(index)] - 2.0f);
            sideTarget[static_cast<std::size_t>(index)] = std::max(silenceDb, sideTarget[static_cast<std::size_t>(index)] - 2.0f);
        }
    }

    smoothTowards(preSmooth, preTarget);
    smoothTowards(postSmooth, postTarget);
    smoothTowards(sideSmooth, sideTarget);
}

float SpectrumTap::displayHz(int index) const noexcept
{
    const float norm = static_cast<float>(std::max(0, index)) / static_cast<float>(displayBins - 1);
    return static_cast<float>(10.0 * std::pow(30000.0 / 10.0, static_cast<double>(norm)));
}

} // namespace lindir
