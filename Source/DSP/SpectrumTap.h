// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <juce_dsp/juce_dsp.h>

#include <array>
#include <atomic>
#include <vector>

namespace lindir
{

// Lock-free path from the audio thread to the editor. The audio thread only
// copies samples into a preallocated FIFO, and only while the editor is open
// and the analyzer is not Off. The FFT runs on the message thread.
class SpectrumTap
{
public:
    static constexpr int fftOrder = 12;
    static constexpr int fftSize = 1 << fftOrder;
    static constexpr int displayBins = 320;

    SpectrumTap();

    void prepare(double sampleRate) noexcept;
    void reset() noexcept;

    void setCapturing(bool shouldCapture) noexcept;
    bool isCapturing() const noexcept { return capturing.load(std::memory_order_relaxed); }

    // Audio thread. pre and post are the main bus before and after the EQ.
    // The sidechain buffer is the external input, when that bus is connected.
    void pushPre(const juce::AudioBuffer<float>& buffer) noexcept;
    void pushPost(const juce::AudioBuffer<float>& buffer) noexcept;
    void pushDry(const juce::AudioBuffer<float>& buffer) noexcept;
    void pushSidechain(const juce::AudioBuffer<float>& buffer) noexcept;

    // Message thread.
    void consume() noexcept;

    const float* preDecibels() const noexcept { return preSmooth.data(); }
    const float* postDecibels() const noexcept { return postSmooth.data(); }
    const float* sidechainDecibels() const noexcept { return sideSmooth.data(); }
    float displayHz(int index) const noexcept;

    // The latest unsmoothed analysis frames, in dB on the display grid, and
    // how many analyses have run. EQ match averages these. sidechainFresh()
    // says the last analysis had a full sidechain frame.
    const float* preFrameDecibels() const noexcept { return preTarget.data(); }
    const float* sidechainFrameDecibels() const noexcept { return sideTarget.data(); }
    int analysisCount() const noexcept { return analyses; }
    bool sidechainFresh() const noexcept { return sideFresh; }
    double sampleRate() const noexcept { return sampleRateHz; }

private:
    void writeFifo(juce::AbstractFifo& fifo, std::vector<float>& destination, const float* data, int numSamples) noexcept;
    void pushMono(juce::AbstractFifo& fifo, std::vector<float>& destination, const juce::AudioBuffer<float>& buffer) noexcept;
    void readIntoHistory(juce::AbstractFifo& fifo, std::vector<float>& source, std::vector<float>& history, int& writeIndex, int& count) noexcept;
    void analyse(const std::vector<float>& history, int writeIndex, std::array<float, displayBins>& target) noexcept;
    void smoothTowards(std::array<float, displayBins>& smooth, const std::array<float, displayBins>& target) noexcept;

    juce::AbstractFifo preFifo { fftSize * 2 };
    juce::AbstractFifo postFifo { fftSize * 2 };
    juce::AbstractFifo sideFifo { fftSize * 2 };
    std::vector<float> preQueue;
    std::vector<float> postQueue;
    std::vector<float> sideQueue;
    std::vector<float> preHistory;
    std::vector<float> postHistory;
    std::vector<float> sideHistory;
    std::vector<float> window;
    std::vector<float> fftBlock;
    juce::dsp::FFT fft { fftOrder };

    std::array<float, displayBins> preTarget {};
    std::array<float, displayBins> postTarget {};
    std::array<float, displayBins> sideTarget {};
    std::array<float, displayBins> preSmooth {};
    std::array<float, displayBins> postSmooth {};
    std::array<float, displayBins> sideSmooth {};

    int preWrite = 0;
    int postWrite = 0;
    int sideWrite = 0;
    int preCount = 0;
    int postCount = 0;
    int sideCount = 0;
    int samplesSinceFft = 0;
    int analyses = 0;
    bool sideFresh = false;
    bool primed = false;
    double sampleRateHz = 48000.0;
    double windowSum = 1.0;
    std::atomic<bool> capturing { false };
    std::atomic<int> pendingPre { 0 };
    std::atomic<int> pendingPost { 0 };
};

} // namespace lindir
