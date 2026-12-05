// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

#include <atomic>
#include <cmath>

namespace lindir
{

// Stereo peak meter. The audio thread stores one block peak and a held peak
// per channel. The editor reads those atomics. There is no allocation and no
// lock on the audio thread. Peak hold clears on the next block after a request.
class LevelMeter
{
public:
    static constexpr int maxChannels = 2;

    struct Reading
    {
        int channels = 0;
        float blockPeak[maxChannels] {};
        float heldPeak[maxChannels] {};
    };

    void reset() noexcept
    {
        for (int channel = 0; channel < maxChannels; ++channel)
        {
            blockPeak[channel].store(0.0f, std::memory_order_relaxed);
            heldPeak[channel].store(0.0f, std::memory_order_relaxed);
        }

        resetHold.store(0, std::memory_order_relaxed);
        channelCount.store(0, std::memory_order_relaxed);
    }

    void requestPeakReset() noexcept
    {
        resetHold.store(1, std::memory_order_release);
    }

    void process(const juce::AudioBuffer<float>& buffer) noexcept
    {
        const int channels = std::max(0, std::min(maxChannels, buffer.getNumChannels()));
        const int numSamples = buffer.getNumSamples();
        channelCount.store(channels, std::memory_order_relaxed);
        const bool clearHold = resetHold.exchange(0, std::memory_order_acq_rel) != 0;

        for (int channel = 0; channel < maxChannels; ++channel)
        {
            float peak = 0.0f;

            if (channel < channels && numSamples > 0)
            {
                const float* data = buffer.getReadPointer(channel);

                for (int sample = 0; sample < numSamples; ++sample)
                {
                    const float magnitude = std::abs(data[sample]);

                    if (magnitude > peak && std::isfinite(magnitude))
                        peak = magnitude;
                }
            }

            blockPeak[channel].store(peak, std::memory_order_relaxed);

            if (clearHold)
            {
                heldPeak[channel].store(peak, std::memory_order_relaxed);
                continue;
            }

            const float previous = heldPeak[channel].load(std::memory_order_relaxed);

            if (peak > previous)
                heldPeak[channel].store(peak, std::memory_order_relaxed);
        }
    }

    Reading read() const noexcept
    {
        Reading reading;
        reading.channels = channelCount.load(std::memory_order_relaxed);

        for (int channel = 0; channel < maxChannels; ++channel)
        {
            reading.blockPeak[channel] = blockPeak[channel].load(std::memory_order_relaxed);
            reading.heldPeak[channel] = heldPeak[channel].load(std::memory_order_relaxed);
        }

        return reading;
    }

private:
    std::atomic<float> blockPeak[maxChannels] {};
    std::atomic<float> heldPeak[maxChannels] {};
    std::atomic<int> channelCount { 0 };
    std::atomic<int> resetHold { 0 };
};

} // namespace lindir
