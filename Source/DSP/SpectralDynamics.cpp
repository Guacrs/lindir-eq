// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#include "SpectralDynamics.h"

#include "ResponseCurve.h"

#include <juce_dsp/juce_dsp.h>

#include <cmath>

namespace lindir
{

namespace
{
constexpr double pi = 3.14159265358979323846;
// The band shape is measured at this gain and divided by it, so a bin at the
// centre of a bell (or deep in a shelf) weighs 1.
constexpr float weightReferenceDb = 12.0f;
constexpr float weightFloor = 1.0e-3f;

int frameOrderFor(double sampleRate) noexcept
{
    if (sampleRate > 132000.0)
        return 12;

    if (sampleRate > 66000.0)
        return 11;

    return 10;
}

bool sameShape(const BandTarget& a, const BandTarget& b) noexcept
{
    return a.type == b.type && a.slopeIndex == b.slopeIndex && a.placement == b.placement
        && std::abs(a.frequencyHz - b.frequencyHz) <= 1.0e-4f * a.frequencyHz
        && std::abs(a.q - b.q) <= 1.0e-5f;
}
} // namespace

SpectralDynamics::SpectralDynamics() = default;
SpectralDynamics::~SpectralDynamics() = default;

void SpectralDynamics::prepare(double newSampleRate, int)
{
    sampleRate = newSampleRate > 1000.0 ? newSampleRate : 48000.0;
    const int order = frameOrderFor(sampleRate);
    frameSize = 1 << order;
    hopSize = frameSize / 4;
    binCount = frameSize / 2 + 1;
    fft = std::make_unique<juce::dsp::FFT>(order);

    window.assign(static_cast<size_t>(frameSize), 0.0f);
    double windowSum = 0.0;

    for (int n = 0; n < frameSize; ++n)
    {
        // Periodic sqrt-Hann. Analysis times synthesis is a Hann window, and
        // Hann windows a quarter frame apart add up to exactly 2.
        const double hann = 0.5 - 0.5 * std::cos(2.0 * pi * static_cast<double>(n) / static_cast<double>(frameSize));
        window[static_cast<size_t>(n)] = static_cast<float>(std::sqrt(hann));
        windowSum += std::sqrt(hann);
    }

    // A full-scale sine on a bin reads 0 dB.
    levelScale = static_cast<float>(2.0 / windowSum);

    for (int channel = 0; channel < maxChannels; ++channel)
    {
        frame[channel].assign(static_cast<size_t>(frameSize), 0.0f);
        accumulator[channel].assign(static_cast<size_t>(frameSize), 0.0f);
        outputHop[channel].assign(static_cast<size_t>(hopSize), 0.0f);
        detectorFrame[channel].assign(static_cast<size_t>(frameSize), 0.0f);
        sidechainFrame[channel].assign(static_cast<size_t>(frameSize), 0.0f);
        spectrum[channel].assign(static_cast<size_t>(2 * frameSize), 0.0f);
        detectorSpectrum[channel].assign(static_cast<size_t>(2 * frameSize), 0.0f);
        sidechainSpectrum[channel].assign(static_cast<size_t>(2 * frameSize), 0.0f);
    }

    gainLeft.assign(static_cast<size_t>(binCount), 1.0f);
    gainRight.assign(static_cast<size_t>(binCount), 1.0f);
    gainMid.assign(static_cast<size_t>(binCount), 1.0f);
    gainSide.assign(static_cast<size_t>(binCount), 1.0f);

    for (auto& band : bands)
    {
        band.weight.assign(static_cast<size_t>(binCount), 0.0f);
        band.gainDb.assign(static_cast<size_t>(binCount), 0.0f);
        band.weightsDirty = true;
        band.attackCoeff = frameCoefficient(band.target.dynamic.attackMs);
        band.releaseCoeff = frameCoefficient(band.target.dynamic.releaseMs);
    }

    prepared = true;
    reset();
}

void SpectralDynamics::reset() noexcept
{
    for (int channel = 0; channel < maxChannels; ++channel)
    {
        std::fill(frame[channel].begin(), frame[channel].end(), 0.0f);
        std::fill(accumulator[channel].begin(), accumulator[channel].end(), 0.0f);
        std::fill(outputHop[channel].begin(), outputHop[channel].end(), 0.0f);
        std::fill(detectorFrame[channel].begin(), detectorFrame[channel].end(), 0.0f);
        std::fill(sidechainFrame[channel].begin(), sidechainFrame[channel].end(), 0.0f);
    }

    hopFill = 0;

    for (int index = 0; index < maxBands; ++index)
    {
        std::fill(bands[index].gainDb.begin(), bands[index].gainDb.end(), 0.0f);
        shownGain[index].store(0.0f, std::memory_order_relaxed);
    }
}

float SpectralDynamics::frameCoefficient(float milliseconds) const noexcept
{
    const double frames = std::max(1.0e-3, static_cast<double>(milliseconds) * 1.0e-3 * sampleRate / static_cast<double>(hopSize));
    return static_cast<float>(1.0 - std::exp(-1.0 / frames));
}

void SpectralDynamics::setBand(int index, const BandTarget& target) noexcept
{
    if (index < 0 || index >= maxBands)
        return;

    auto& band = bands[index];
    const bool spectral = target.enabled && target.dynamic.enabled && target.dynamic.spectral && dynamicShape(target.type);

    if (! sameShape(band.target, target))
        band.weightsDirty = true;

    if (std::abs(band.target.dynamic.attackMs - target.dynamic.attackMs) > 1.0e-6f
        || std::abs(band.target.dynamic.releaseMs - target.dynamic.releaseMs) > 1.0e-6f
        || band.attackCoeff >= 1.0f)
    {
        band.attackCoeff = frameCoefficient(target.dynamic.attackMs);
        band.releaseCoeff = frameCoefficient(target.dynamic.releaseMs);
    }

    band.target = target;

    if (band.spectral && ! spectral)
    {
        std::fill(band.gainDb.begin(), band.gainDb.end(), 0.0f);
        shownGain[index].store(0.0f, std::memory_order_relaxed);
    }

    band.spectral = spectral;
    refreshActive();
}

void SpectralDynamics::refreshActive() noexcept
{
    bool any = false;

    for (const auto& band : bands)
        any = any || band.spectral;

    active = (any || forced) && prepared;
}

void SpectralDynamics::rebuildWeights(Band& band) noexcept
{
    band.weightsDirty = false;
    const DesignedBand designed = designBand(band.target.type,
                                             band.target.frequencyHz,
                                             weightReferenceDb,
                                             band.target.q,
                                             band.target.slopeIndex,
                                             sampleRate);

    for (int bin = 0; bin < binCount; ++bin)
    {
        const double hz = std::max(1.0, static_cast<double>(bin) * sampleRate / static_cast<double>(frameSize));
        const float db = designedMagnitudeDb(designed, hz, sampleRate);
        float weight = std::max(0.0f, std::min(1.0f, db / weightReferenceDb));

        if (weight < weightFloor)
            weight = 0.0f;

        band.weight[static_cast<size_t>(bin)] = weight;
    }
}

int SpectralDynamics::binForFrequency(double hz) const noexcept
{
    const int bin = static_cast<int>(std::lround(hz * static_cast<double>(frameSize) / sampleRate));
    return std::max(0, std::min(binCount - 1, bin));
}

float SpectralDynamics::binGainDb(int band, int bin) const noexcept
{
    if (band < 0 || band >= maxBands || bin < 0 || bin >= binCount || ! prepared)
        return 0.0f;

    return bands[band].weight[static_cast<size_t>(bin)] * bands[band].gainDb[static_cast<size_t>(bin)];
}

float SpectralDynamics::bandGainDb(int index) const noexcept
{
    if (index < 0 || index >= maxBands)
        return 0.0f;

    return shownGain[index].load(std::memory_order_relaxed);
}

void SpectralDynamics::process(juce::AudioBuffer<float>& main,
                               const juce::AudioBuffer<float>& detector,
                               const juce::AudioBuffer<float>* sidechain) noexcept
{
    if (! active)
    {
        if (wasActive)
        {
            reset();
            wasActive = false;
        }

        return;
    }

    if (! wasActive)
    {
        reset();
        wasActive = true;
    }

    run(main, &detector, sidechain, true);
}

void SpectralDynamics::processBypassed(juce::AudioBuffer<float>& main) noexcept
{
    if (! active)
        return;

    if (! wasActive)
    {
        reset();
        wasActive = true;
    }

    run(main, nullptr, nullptr, false);
}

void SpectralDynamics::run(juce::AudioBuffer<float>& main,
                           const juce::AudioBuffer<float>* detector,
                           const juce::AudioBuffer<float>* sidechain,
                           bool applyGains) noexcept
{
    const int channels = std::min(maxChannels, main.getNumChannels());
    const int samples = main.getNumSamples();
    const int detectorChannels = detector != nullptr ? std::min(channels, detector->getNumChannels()) : 0;
    const bool detectorFits = detector != nullptr && detector->getNumSamples() >= samples;
    const int sideChannels = sidechain != nullptr && sidechain->getNumSamples() >= samples
                                 ? std::min(maxChannels, sidechain->getNumChannels())
                                 : 0;
    const size_t tail = static_cast<size_t>(frameSize - hopSize);
    liveChannels = std::max(1, channels);

    for (int sample = 0; sample < samples; ++sample)
    {
        const size_t slot = tail + static_cast<size_t>(hopFill);

        for (int channel = 0; channel < channels; ++channel)
        {
            float* data = main.getWritePointer(channel);
            frame[channel][slot] = data[sample];
            data[sample] = outputHop[channel][static_cast<size_t>(hopFill)];

            if (detectorFits && channel < detectorChannels)
                detectorFrame[channel][slot] = detector->getSample(channel, sample);
        }

        for (int channel = 0; channel < sideChannels; ++channel)
            sidechainFrame[channel][slot] = sidechain->getSample(channel, sample);

        if (++hopFill < hopSize)
            continue;

        hopFill = 0;
        processFrame(applyGains, sideChannels > 0, sideChannels);

        for (int channel = 0; channel < maxChannels; ++channel)
        {
            std::copy(frame[channel].begin() + hopSize, frame[channel].end(), frame[channel].begin());
            std::copy(detectorFrame[channel].begin() + hopSize, detectorFrame[channel].end(), detectorFrame[channel].begin());
            std::copy(sidechainFrame[channel].begin() + hopSize, sidechainFrame[channel].end(), sidechainFrame[channel].begin());
        }
    }

}

void SpectralDynamics::processFrame(bool applyGains, bool useSidechain, int sideChannels) noexcept
{
    const size_t n = static_cast<size_t>(frameSize);

    auto analyse = [this, n] (const std::vector<float>& input, std::vector<float>& output)
    {
        for (size_t i = 0; i < n; ++i)
            output[i] = input[i] * window[i];

        std::fill(output.begin() + static_cast<std::ptrdiff_t>(n), output.end(), 0.0f);
        fft->performRealOnlyForwardTransform(output.data());
    };

    for (int channel = 0; channel < maxChannels; ++channel)
        analyse(frame[channel], spectrum[channel]);

    std::fill(gainLeft.begin(), gainLeft.end(), 1.0f);
    std::fill(gainRight.begin(), gainRight.end(), 1.0f);
    std::fill(gainMid.begin(), gainMid.end(), 1.0f);
    std::fill(gainSide.begin(), gainSide.end(), 1.0f);
    bool anyGain = false;

    if (applyGains)
    {
        bool detectorReady = false;
        bool sidechainReady = false;

        for (int index = 0; index < maxBands; ++index)
        {
            auto& band = bands[index];

            if (! band.spectral)
                continue;

            if (band.weightsDirty)
                rebuildWeights(band);

            const bool external = band.target.dynamic.external && useSidechain;

            if (external && ! sidechainReady)
            {
                for (int channel = 0; channel < maxChannels; ++channel)
                    analyse(sidechainFrame[channel], sidechainSpectrum[channel]);

                sidechainReady = true;
            }

            if (! external && ! detectorReady)
            {
                for (int channel = 0; channel < maxChannels; ++channel)
                    analyse(detectorFrame[channel], detectorSpectrum[channel]);

                detectorReady = true;
            }

            const auto& sourceL = external ? sidechainSpectrum[0] : detectorSpectrum[0];
            const auto& sourceR = external ? sidechainSpectrum[sideChannels > 1 ? 1 : 0] : detectorSpectrum[1];
            const float threshold = band.target.dynamic.thresholdDb;
            const float range = scaledGainDb(band.target.dynamic.rangeDb, gainScale);
            // One channel has no left/right split and no side component, so
            // every placement processes it the way a stereo band would.
            const auto placement = liveChannels < 2 ? StereoPlacement::stereo : band.target.placement;
            float shown = 0.0f;

            for (int bin = 0; bin < binCount; ++bin)
            {
                const size_t k = static_cast<size_t>(bin);
                const float weight = band.weight[k];
                float& gain = band.gainDb[k];

                if (weight <= 0.0f)
                {
                    gain = 0.0f;
                    continue;
                }

                const std::complex<float> left { sourceL[2 * k], sourceL[2 * k + 1] };
                const std::complex<float> right { sourceR[2 * k], sourceR[2 * k + 1] };
                float magnitude = 0.0f;

                switch (placement)
                {
                    case StereoPlacement::left: magnitude = std::abs(left); break;
                    case StereoPlacement::right: magnitude = std::abs(right); break;
                    case StereoPlacement::mid: magnitude = std::abs(0.5f * (left + right)); break;
                    case StereoPlacement::side: magnitude = std::abs(0.5f * (left - right)); break;
                    case StereoPlacement::stereo:
                    case StereoPlacement::count:
                    default: magnitude = std::max(std::abs(left), std::abs(right)); break;
                }

                const float levelDb = 20.0f * std::log10(magnitude * levelScale + 1.0e-12f);
                const float wanted = levelDb >= threshold ? range : 0.0f;
                const float coefficient = std::abs(wanted) > std::abs(gain) ? band.attackCoeff : band.releaseCoeff;
                gain += (wanted - gain) * coefficient;

                if (std::abs(gain) < 1.0e-6f)
                    gain = 0.0f;

                const float applied = weight * gain;

                if (std::abs(applied) > std::abs(shown))
                    shown = applied;

                if (std::abs(applied) < 1.0e-9f)
                    continue;

                anyGain = true;
                const float linear = juce::Decibels::decibelsToGain(applied, -400.0f);

                switch (placement)
                {
                    case StereoPlacement::left: gainLeft[k] *= linear; break;
                    case StereoPlacement::right: gainRight[k] *= linear; break;
                    case StereoPlacement::mid: gainMid[k] *= linear; break;
                    case StereoPlacement::side: gainSide[k] *= linear; break;
                    case StereoPlacement::stereo:
                    case StereoPlacement::count:
                    default:
                        gainLeft[k] *= linear;
                        gainRight[k] *= linear;
                        break;
                }
            }

            shownGain[index].store(shown, std::memory_order_relaxed);
        }
    }

    if (anyGain)
    {
        auto& left = spectrum[0];
        auto& right = spectrum[1];

        auto scaleBin = [&] (size_t k, size_t gainIndex)
        {
            std::complex<float> l { left[2 * k], left[2 * k + 1] };
            std::complex<float> r { right[2 * k], right[2 * k + 1] };
            const float gm = gainMid[gainIndex];
            const float gs = gainSide[gainIndex];

            if (std::abs(gm - 1.0f) > 1.0e-9f || std::abs(gs - 1.0f) > 1.0e-9f)
            {
                const auto mid = 0.5f * (l + r) * gm;
                const auto side = 0.5f * (l - r) * gs;
                l = mid + side;
                r = mid - side;
            }

            l *= gainLeft[gainIndex];
            r *= gainRight[gainIndex];
            left[2 * k] = l.real();
            left[2 * k + 1] = l.imag();
            right[2 * k] = r.real();
            right[2 * k + 1] = r.imag();
        };

        for (size_t k = 0; k < static_cast<size_t>(binCount); ++k)
        {
            scaleBin(k, k);

            // The mirrored half carries the same real gain, so the inverse
            // stays real.
            if (k > 0 && k < n / 2)
                scaleBin(n - k, k);
        }
    }

    for (int channel = 0; channel < maxChannels; ++channel)
    {
        auto& data = spectrum[channel];
        fft->performRealOnlyInverseTransform(data.data());
        auto& sum = accumulator[channel];

        for (size_t i = 0; i < n; ++i)
            sum[i] += data[i] * window[i] * 0.5f;

        std::copy(sum.begin(), sum.begin() + hopSize, outputHop[channel].begin());
        std::copy(sum.begin() + hopSize, sum.end(), sum.begin());
        std::fill(sum.end() - hopSize, sum.end(), 0.0f);
    }
}

} // namespace lindir
