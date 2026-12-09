// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "State/ParameterIDs.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <complex>
#include <memory>
#include <vector>

namespace juce
{
namespace dsp
{
class FFT;
}
} // namespace juce

namespace lindir
{

// Settled sine against the minimum-phase bank, Fine quality. The FIR uses the
// magnitude of the same coefficients the bank runs, sampled on a uniform grid,
// so the shape stays and only the phase becomes a pure delay.
inline constexpr float linearPhaseMagnitudeToleranceDb = 0.15f;

// Block size cap shared with SignalPath so a host that asks for a huge buffer
// is rendered in pieces without allocating on the audio thread.
inline int renderChunkSamples(int samplesPerBlock) noexcept
{
    const int requested = samplesPerBlock > 0 ? samplesPerBlock : 512;
    return std::max(1, std::min(requested, 8192));
}

// Linear Phase is a real symmetric FIR. Its magnitude is the minimum-phase
// bank's magnitude, including per-band placement, and its impulse is centred
// so the group delay is the reported latency at every bin. Quality chooses
// the length. Zero Latency and Natural Phase never enter this stage's output.
class LinearPhaseStage
{
public:
    LinearPhaseStage();
    ~LinearPhaseStage();

    LinearPhaseStage(const LinearPhaseStage&) = delete;
    LinearPhaseStage& operator=(const LinearPhaseStage&) = delete;

    void prepare(double sampleRate, int samplesPerBlock, ProcessingMode mode, LinearQuality quality);
    void reset() noexcept;

    void setMode(ProcessingMode mode, bool snap) noexcept;
    void setQuality(LinearQuality quality, bool snap) noexcept;
    void setGainScale(float scale) noexcept;
    void setBandTarget(int index, const BandTarget& target) noexcept;
    void setDynamicGain(int index, float decibels) noexcept;

    int latencySamples() const noexcept;

    // Copies the dry input and folds it into the FIR history. Call this before
    // the minimum-phase bank overwrites the buffer. The buffer is left alone.
    void captureInput(const juce::AudioBuffer<float>& dry) noexcept;

    // Keeps the bypass delay fed while the EQ is running, so a later bypass
    // already holds the samples the host is compensating.
    void clockBypass(const juce::AudioBuffer<float>& dry) noexcept;

    // Crossfades the FIR output onto the minimum-phase (or natural) buffer.
    void apply(juce::AudioBuffer<float>& wet) noexcept;

    void processBypassed(juce::AudioBuffer<float>& buffer) noexcept;

    // The FIR runs as a direct head of partitionSize taps plus the rest as
    // uniformly partitioned FFT convolution (overlap-save), which adds no
    // latency. Tests can switch back to a plain time-domain convolution of
    // the same taps to check that the two agree.
    static constexpr int partitionSize = 128;
    void setDirectConvolutionForTesting(bool direct) noexcept { directForTesting = direct; }

private:
    using Bin = std::complex<float>;

    struct Kernel
    {
        int length = 0;
        int latency = 0;
        bool diagonal = true;
        bool sameOnBoth = true;
        bool leftIsDelay = true;
        bool rightIsDelay = true;
        std::vector<float> ll;
        std::vector<float> rr;
        std::vector<float> lr;
        std::vector<float> rl;
        // Taps after the head, one spectrum of partitionSize + 1 bins per
        // partition, and the tail output for the partition being played.
        int partitions = 0;
        std::vector<Bin> specLL;
        std::vector<Bin> specRR;
        std::vector<Bin> specLR;
        std::vector<Bin> specRL;
        std::vector<float> tailLeft;
        std::vector<float> tailRight;
    };

    struct DelayLine
    {
        std::vector<float> data;
        int write = 0;

        void assign(int capacity);
        void clear() noexcept;
        float read(int delay) const noexcept;
        void push(float sample) noexcept;
    };

    bool engaged() const noexcept;
    void ensureFFT(int order);
    void redesign(bool snap) noexcept;
    void clearHistory() noexcept;
    void appendHistory() noexcept;
    void buildWorkspace() noexcept;
    void renderKernel(const Kernel& kernel, float* left, float* right, int start, int frames) const noexcept;
    void renderDirect(const Kernel& kernel, float* left, float* right, int start, int frames) const noexcept;
    void transformKernel(Kernel& kernel) noexcept;
    void computeTail(Kernel& kernel) noexcept;
    void pushInputBlock() noexcept;
    void feedInput(int start, int frames, bool renderTails) noexcept;
    void feedOnly(int frames) noexcept;
    void clearPartitions() noexcept;
    void allocateKernel(Kernel& kernel);
    void mixBypass(juce::AudioBuffer<float>& buffer) noexcept;
    static void slew(float& value, float target, float step) noexcept;
    static bool sameTarget(const BandTarget& left, const BandTarget& right) noexcept;

    std::unique_ptr<juce::dsp::FFT> fft;
    int fftOrder = -1;
    std::unique_ptr<juce::dsp::FFT> partitionFft;
    bool directForTesting = false;

    BandTarget targets[maxBands] {};
    float dynamicDb[maxBands] {};
    float gainScale = 1.0f;
    double sampleRate = 48000.0;
    ProcessingMode mode = ProcessingMode::zeroLatency;
    LinearQuality quality = linearQualityDefault;
    int maxFir = 0;
    int chunkSamples = 0;
    bool prepared = false;
    bool dirty = true;
    bool kernelReady = false;
    bool fadingKernel = false;
    bool inputCaptured = false;

    float modeMix = 0.0f;
    float modeTarget = 0.0f;
    float coeffMix = 0.0f;
    float mixStep = 1.0f;

    int bypassDelay = 0;
    int bypassDelayFrom = 0;
    float bypassMix = 1.0f;
    int designedChannels = 0;

    int capturedChannels = 0;
    int capturedSamples = 0;
    int historyChannels = 0;
    int workspaceFrames = 0;
    int workspaceChannels = 0;

    Kernel active;
    Kernel staged;
    DelayLine bypass[2];
    std::vector<float> history[2];
    std::vector<float> captured[2];
    std::vector<float> workspace[2];
    std::vector<float> renderA[2];
    std::vector<float> renderB[2];
    std::vector<float> spectrum;

    // Partitioned convolution state. inputBlock collects the dry input until
    // a partition is complete; history keeps the input spectra (frequency-
    // domain delay line), newest at historyHead.
    int maxPartitions = 0;
    int blockFill = 0;
    int spectrumHead = 0;
    std::vector<float> inputBlock[2];
    std::vector<float> previousBlock[2];
    std::vector<Bin> inputSpectra[2];
    std::vector<float> fftScratch;
    std::vector<Bin> accumulator;
};

} // namespace lindir
