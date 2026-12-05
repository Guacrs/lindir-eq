// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "EqDesign.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <atomic>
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

// Spectral dynamics: per-bin dynamic gain for bands in spectral mode.
//
// The stage runs after the EQ as a short-time Fourier transform: sqrt-Hann
// analysis and synthesis windows, 75% overlap, 1024 points at 44.1 or
// 48 kHz (2048 at 88.2 or 96 kHz, so about 21 ms either way). Its latency is
// the frame length.
//
// For each spectral band and each bin, a weight from 0 to 1 says how much of
// the band's shape sits on that bin: the band's own curve at that frequency,
// divided by its peak. Within the band's region, each bin has its own level
// detector on the band's trigger: the EQ input, or the sidechain. A bin whose
// level is at or above the threshold moves toward the signed range, with
// the band's attack; one below it returns to 0 dB with the release. The bin
// then gets that gain times its weight. So only the parts of the band's
// region that cross the threshold move, not the whole band.
//
// Placement works as it does for the static bank: stereo, left, right, mid,
// or side. The detector listens to the same component.
//
// With no spectral band the stage is idle: no latency, the buffer untouched.
// Audio thread only, except bandGainDb(), which is lock-free.
class SpectralDynamics
{
public:
    SpectralDynamics();
    ~SpectralDynamics();

    void prepare(double sampleRate, int maximumBlock);
    void reset() noexcept;

    void setGainScale(float scale) noexcept { gainScale = scale; }
    void setBand(int index, const BandTarget& target) noexcept;

    // On a surround bus every channel group must share one latency, so a
    // group with no spectral band of its own is kept running (as a pure
    // delay) while any other group needs the stage.
    void setForceActive(bool force) noexcept
    {
        forced = force;
        refreshActive();
    }

    // True when at least one band is in spectral mode and can move.
    bool isActive() const noexcept { return active; }
    int latencySamples() const noexcept { return active ? frameSize : 0; }
    int frameLength() const noexcept { return frameSize; }

    // main is processed in place. detector is the EQ input, the same length,
    // and sidechain may be null.
    void process(juce::AudioBuffer<float>& main,
                 const juce::AudioBuffer<float>& detector,
                 const juce::AudioBuffer<float>* sidechain) noexcept;

    // Delays the buffer by the latency without any gain change, so a
    // bypassed instance stays in time with the host's compensation.
    void processBypassed(juce::AudioBuffer<float>& main) noexcept;

    // The largest added gain on this band's bins, in dB, signed. For the
    // dynamic display. Lock-free.
    float bandGainDb(int index) const noexcept;

    // The added gain on one bin of one band, in dB. Tests only.
    float binGainDb(int band, int bin) const noexcept;
    int binForFrequency(double hz) const noexcept;

private:
    static constexpr int maxChannels = 2;

    struct Band
    {
        BandTarget target;
        bool spectral = false;
        bool weightsDirty = true;
        float attackCoeff = 1.0f;
        float releaseCoeff = 1.0f;
        std::vector<float> weight;
        std::vector<float> gainDb;
    };

    void refreshActive() noexcept;
    void rebuildWeights(Band& band) noexcept;
    float frameCoefficient(float milliseconds) const noexcept;
    void processFrame(bool applyGains, bool useSidechain, int sideChannels) noexcept;
    void run(juce::AudioBuffer<float>& main,
             const juce::AudioBuffer<float>* detector,
             const juce::AudioBuffer<float>* sidechain,
             bool applyGains) noexcept;

    std::unique_ptr<juce::dsp::FFT> fft;
    double sampleRate = 48000.0;
    float gainScale = 1.0f;
    int frameSize = 1024;
    int hopSize = 256;
    int binCount = 513;
    float levelScale = 1.0f;
    bool prepared = false;
    bool active = false;
    bool wasActive = false;
    bool forced = false;

    std::vector<float> window;
    // Per channel: the last frame of input, the overlap-add accumulator,
    // and the hop of output waiting to be read.
    std::vector<float> frame[maxChannels];
    std::vector<float> accumulator[maxChannels];
    std::vector<float> outputHop[maxChannels];
    std::vector<float> detectorFrame[maxChannels];
    std::vector<float> sidechainFrame[maxChannels];
    std::vector<float> spectrum[maxChannels];
    std::vector<float> detectorSpectrum[maxChannels];
    std::vector<float> sidechainSpectrum[maxChannels];
    std::vector<float> gainLeft;
    std::vector<float> gainRight;
    std::vector<float> gainMid;
    std::vector<float> gainSide;
    int hopFill = 0;
    int liveChannels = 2;

    Band bands[maxBands];
    std::atomic<float> shownGain[maxBands] {};
};

} // namespace lindir
