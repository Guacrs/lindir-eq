// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#include "LinearPhase.h"

#include "NaturalPhase.h"

#include <juce_dsp/juce_dsp.h>

#include <complex>
#include <cmath>
#include <cstring>

namespace lindir
{
namespace
{
constexpr int maxChannels = 2;
constexpr double fadeSeconds = 0.010;
constexpr double pi = 3.14159265358979323846;

struct Matrix
{
    double a = 1.0;
    double b = 0.0;
    double c = 0.0;
    double d = 1.0;
};

Matrix multiply(const Matrix& left, const Matrix& right) noexcept
{
    Matrix out;
    out.a = left.a * right.a + left.b * right.c;
    out.b = left.a * right.b + left.b * right.d;
    out.c = left.c * right.a + left.d * right.c;
    out.d = left.c * right.b + left.d * right.d;
    return out;
}

Matrix placementMatrix(double filtered, double dry, StereoPlacement placement) noexcept
{
    switch (placement)
    {
        case StereoPlacement::left:
            return { filtered, 0.0, 0.0, dry };

        case StereoPlacement::right:
            return { dry, 0.0, 0.0, filtered };

        case StereoPlacement::mid:
        {
            const double sum = 0.5 * (filtered + dry);
            const double diff = 0.5 * (filtered - dry);
            return { sum, diff, diff, sum };
        }

        case StereoPlacement::side:
        {
            const double sum = 0.5 * (dry + filtered);
            const double diff = 0.5 * (dry - filtered);
            return { sum, diff, diff, sum };
        }

        case StereoPlacement::stereo:
        case StereoPlacement::count:
            break;
    }

    return { filtered, 0.0, 0.0, filtered };
}

bool transparentGain(EqType type, float gainDb) noexcept
{
    if (std::abs(gainDb) > 1.0e-4f)
        return false;

    return type == EqType::bell || type == EqType::lowShelf || type == EqType::highShelf
        || type == EqType::tilt || type == EqType::flatTilt || type == EqType::allPass;
}

double bandMagnitude(const DesignedBand& designed, double omega) noexcept
{
    std::complex<double> response(1.0, 0.0);

    for (int index = 0; index < designed.svfCount; ++index)
        response *= phaseDetail::svfResponse(designed.svf[index], omega);

    for (int index = 0; index < designed.poleCount; ++index)
        response *= phaseDetail::poleResponse(designed.pole[index], omega);

    response *= static_cast<double>(designed.makeup);
    const double magnitude = std::abs(response);
    return std::isfinite(magnitude) ? magnitude : 1.0;
}

void storeBin(float* spectrum, int, int bin, double realValue) noexcept
{
    // JUCE's real inverse reads complex bins 0..N/2: index 2k is real, 2k+1
    // is imag. Nyquist lives at bin N/2, not in the imaginary part of DC.
    const int slot = bin * 2;
    spectrum[slot] = static_cast<float>(realValue);
    spectrum[slot + 1] = 0.0f;
}

void inverseReal(juce::dsp::FFT& fft, float* spectrum, int fftSize, float* destination) noexcept
{
    // The inverse already divides by the FFT length.
    fft.performRealOnlyInverseTransform(spectrum);

    for (int index = 0; index < fftSize; ++index)
        destination[index] = std::isfinite(spectrum[index]) ? spectrum[index] : 0.0f;
}

bool impulseAt(const std::vector<float>& coefficients, int length, int latency) noexcept
{
    if (latency < 0 || latency >= length || coefficients.size() < static_cast<std::size_t>(length))
        return false;

    if (std::abs(coefficients[static_cast<std::size_t>(latency)] - 1.0f) > 1.0e-6f)
        return false;

    for (int index = 0; index < length; ++index)
    {
        if (index == latency)
            continue;

        if (std::abs(coefficients[static_cast<std::size_t>(index)]) > 1.0e-6f)
            return false;
    }

    return true;
}

void writeImpulse(std::vector<float>& coefficients, int length, int latency) noexcept
{
    std::fill(coefficients.begin(), coefficients.begin() + length, 0.0f);

    if (latency >= 0 && latency < length)
        coefficients[static_cast<std::size_t>(latency)] = 1.0f;
}

void accumulate(const float* coefficients, int length, const float* newest, float* destination, int frames) noexcept
{
    for (int tap = 0; tap < length; ++tap)
        juce::FloatVectorOperations::addWithMultiply(destination, newest - tap, coefficients[tap], frames);
}

void readDelay(const float* newest, int latency, float* destination, int frames) noexcept
{
    const float* source = newest - latency;

    for (int index = 0; index < frames; ++index)
        destination[index] = source[index];
}

} // namespace

LinearPhaseStage::LinearPhaseStage() = default;
LinearPhaseStage::~LinearPhaseStage() = default;

void LinearPhaseStage::DelayLine::assign(int capacity)
{
    data.assign(static_cast<std::size_t>(std::max(1, capacity)), 0.0f);
    write = 0;
}

void LinearPhaseStage::DelayLine::clear() noexcept
{
    std::fill(data.begin(), data.end(), 0.0f);
    write = 0;
}

float LinearPhaseStage::DelayLine::read(int delay) const noexcept
{
    if (data.empty())
        return 0.0f;

    int index = write - delay;
    const int capacity = static_cast<int>(data.size());
    index %= capacity;

    if (index < 0)
        index += capacity;

    return data[static_cast<std::size_t>(index)];
}

void LinearPhaseStage::DelayLine::push(float sample) noexcept
{
    if (data.empty())
        return;

    data[static_cast<std::size_t>(write)] = sample;
    write = (write + 1) % static_cast<int>(data.size());
}

void LinearPhaseStage::slew(float& value, float target, float step) noexcept
{
    if (value < target)
        value = std::min(target, value + step);
    else if (value > target)
        value = std::max(target, value - step);
}

bool LinearPhaseStage::sameTarget(const BandTarget& left, const BandTarget& right) noexcept
{
    return left.enabled == right.enabled
        && left.solo == right.solo
        && left.type == right.type
        && left.slopeIndex == right.slopeIndex
        && left.placement == right.placement
        && std::abs(left.frequencyHz - right.frequencyHz) < 0.05f
        && std::abs(left.gainDb - right.gainDb) < 0.01f
        && std::abs(left.q - right.q) < 0.001f;
}

bool LinearPhaseStage::engaged() const noexcept
{
    return mode == ProcessingMode::linearPhase || modeMix > 0.0f || modeTarget > 0.0f;
}

int LinearPhaseStage::latencySamples() const noexcept
{
    if (mode != ProcessingMode::linearPhase || sampleRate < 1000.0)
        return 0;

    return linearPhaseLatencySamples(quality, sampleRate);
}

void LinearPhaseStage::ensureFFT(int order)
{
    if (fft != nullptr && fftOrder == order)
        return;

    fft = std::make_unique<juce::dsp::FFT>(order);
    fftOrder = order;
}

void LinearPhaseStage::prepare(double newSampleRate, int samplesPerBlock, ProcessingMode initialMode, LinearQuality initialQuality)
{
    sampleRate = newSampleRate > 1000.0 ? newSampleRate : 48000.0;
    mode = initialMode;
    quality = initialQuality;
    chunkSamples = renderChunkSamples(samplesPerBlock);
    const int fadeSamples = std::max(1, static_cast<int>(std::lround(fadeSeconds * sampleRate)));
    mixStep = 1.0f / static_cast<float>(fadeSamples);
    maxFir = linearPhaseFirLength(LinearQuality::fine, sampleRate);

    const auto allocate = [this] (std::vector<float>& buffer, int size)
    {
        buffer.assign(static_cast<std::size_t>(size), 0.0f);
    };

    for (int channel = 0; channel < maxChannels; ++channel)
    {
        allocate(history[channel], maxFir);
        allocate(captured[channel], chunkSamples);
        allocate(workspace[channel], maxFir + chunkSamples);
        allocate(renderA[channel], chunkSamples);
        allocate(renderB[channel], chunkSamples);
        bypass[channel].assign(maxFir);
    }

    allocate(active.ll, maxFir);
    allocate(active.rr, maxFir);
    allocate(active.lr, maxFir);
    allocate(active.rl, maxFir);
    allocate(staged.ll, maxFir);
    allocate(staged.rr, maxFir);
    allocate(staged.lr, maxFir);
    allocate(staged.rl, maxFir);
    // The inverse writes the imaginary half past the real samples, so the
    // scratch buffer is twice the longest FIR.
    spectrum.assign(static_cast<std::size_t>(2 * maxFir), 0.0f);

    modeTarget = mode == ProcessingMode::linearPhase ? 1.0f : 0.0f;
    modeMix = modeTarget;
    coeffMix = 0.0f;
    fadingKernel = false;
    bypassDelay = latencySamples();
    bypassDelayFrom = bypassDelay;
    bypassMix = 1.0f;
    kernelReady = false;
    dirty = true;
    inputCaptured = false;
    prepared = true;
    clearHistory();

    if (engaged())
        redesign(true);
}

void LinearPhaseStage::reset() noexcept
{
    clearHistory();
    modeMix = modeTarget;
    coeffMix = fadingKernel ? 0.0f : 0.0f;
    bypassMix = 1.0f;
    bypassDelayFrom = bypassDelay;
    inputCaptured = false;
}

void LinearPhaseStage::clearHistory() noexcept
{
    for (int channel = 0; channel < maxChannels; ++channel)
    {
        std::fill(history[channel].begin(), history[channel].end(), 0.0f);
        std::fill(captured[channel].begin(), captured[channel].end(), 0.0f);
        std::fill(workspace[channel].begin(), workspace[channel].end(), 0.0f);
        bypass[channel].clear();
    }

    capturedSamples = 0;
    workspaceFrames = 0;
    inputCaptured = false;
}

void LinearPhaseStage::setMode(ProcessingMode newMode, bool snap) noexcept
{
    if (newMode == ProcessingMode::count)
        newMode = ProcessingMode::zeroLatency;

    const bool changed = newMode != mode;
    mode = newMode;
    modeTarget = mode == ProcessingMode::linearPhase ? 1.0f : 0.0f;

    if (changed)
        dirty = true;

    const int nextBypass = latencySamples();

    if (nextBypass != bypassDelay)
    {
        bypassDelayFrom = bypassDelay;
        bypassDelay = nextBypass;
        bypassMix = 0.0f;
    }

    if (snap)
    {
        modeMix = modeTarget;
        bypassMix = 1.0f;
        bypassDelayFrom = bypassDelay;

        if (prepared && engaged())
            redesign(true);
        else if (modeMix <= 0.0f)
            fadingKernel = false;
    }
}

void LinearPhaseStage::setQuality(LinearQuality newQuality, bool snap) noexcept
{
    if (newQuality == LinearQuality::count)
        newQuality = linearQualityDefault;

    if (newQuality == quality && ! snap)
        return;

    const bool changed = newQuality != quality;
    quality = newQuality;

    if (changed)
        dirty = true;

    const int nextBypass = latencySamples();

    if (nextBypass != bypassDelay)
    {
        bypassDelayFrom = bypassDelay;
        bypassDelay = nextBypass;
        bypassMix = snap ? 1.0f : 0.0f;

        if (snap)
            bypassDelayFrom = bypassDelay;
    }

    if (snap && prepared && engaged())
        redesign(true);
}

void LinearPhaseStage::setGainScale(float scale) noexcept
{
    if (! std::isfinite(scale))
        scale = 1.0f;

    if (std::abs(scale - gainScale) > 1.0e-4f)
    {
        gainScale = scale;
        dirty = true;
    }
}

void LinearPhaseStage::setBandTarget(int index, const BandTarget& target) noexcept
{
    if (index < 0 || index >= maxBands)
        return;

    if (! sameTarget(targets[index], target))
    {
        targets[index] = target;
        dirty = true;
    }
}

void LinearPhaseStage::setDynamicGain(int index, float decibels) noexcept
{
    if (index < 0 || index >= maxBands)
        return;

    if (! std::isfinite(decibels))
        decibels = 0.0f;

    if (std::abs(decibels - dynamicDb[index]) <= 0.1f)
        return;

    dynamicDb[index] = decibels;

    if (engaged())
        dirty = true;
}

void LinearPhaseStage::redesign(bool snap) noexcept
{
    if (! prepared || maxFir <= 0)
        return;

    const int fftSize = linearPhaseFirLength(quality, sampleRate);
    const int latency = fftSize / 2;
    const int order = linearPhaseFftOrder(quality, sampleRate);

    if (fftSize > maxFir || spectrum.size() < static_cast<std::size_t>(2 * fftSize))
        return;

    struct Piece
    {
        DesignedBand designed;
        StereoPlacement placement = StereoPlacement::stereo;
        bool use = false;
    };

    Piece pieces[maxBands];
    int soloIndex = -1;

    for (int index = 0; index < maxBands; ++index)
    {
        if (targets[index].solo)
        {
            soloIndex = index;
            break;
        }
    }

    const bool mono = historyChannels > 0 && historyChannels < 2;

    if (soloIndex >= 0)
    {
        const auto& solo = targets[soloIndex];
        pieces[0].designed = designBand(EqType::bandPass,
                                         solo.frequencyHz,
                                         0.0f,
                                         auditionQ(solo.q),
                                         1,
                                         sampleRate);
        pieces[0].placement = mono ? StereoPlacement::stereo : solo.placement;
        pieces[0].use = true;
    }
    else
    {
        for (int index = 0; index < maxBands; ++index)
        {
            const auto& band = targets[index];

            if (! band.enabled)
                continue;

            float gain = scaledGainDb(band.gainDb, gainScale) + dynamicDb[index];

            if (! std::isfinite(gain))
                gain = 0.0f;

            gain = std::max(-120.0f, std::min(120.0f, gain));

            if (transparentGain(band.type, gain))
                continue;

            pieces[index].designed = designBand(band.type,
                                                band.frequencyHz,
                                                gain,
                                                band.q,
                                                band.slopeIndex,
                                                sampleRate);
            pieces[index].placement = mono ? StereoPlacement::stereo : band.placement;
            pieces[index].use = pieces[index].designed.svfCount > 0 || pieces[index].designed.poleCount > 0;
        }
    }

    Kernel built;
    built.length = fftSize;
    built.latency = latency;
    built.ll.assign(static_cast<std::size_t>(maxFir), 0.0f);
    built.rr.assign(static_cast<std::size_t>(maxFir), 0.0f);
    built.lr.assign(static_cast<std::size_t>(maxFir), 0.0f);
    built.rl.assign(static_cast<std::size_t>(maxFir), 0.0f);

    bool any = false;

    for (const auto& piece : pieces)
        any = any || piece.use;

    if (! any)
    {
        writeImpulse(built.ll, fftSize, latency);
        writeImpulse(built.rr, fftSize, latency);
        built.diagonal = true;
        built.sameOnBoth = true;
        built.leftIsDelay = true;
        built.rightIsDelay = true;
    }
    else
    {
        ensureFFT(order);

        if (fft == nullptr)
            return;

        // (-1)^k is a shift of fftSize/2, which is the reported latency. The
        // shift is applied once to the whole chain.
        auto transformEntry = [&] (double (*pick) (const Matrix&), std::vector<float>& destination)
        {
            const int half = fftSize / 2;

            for (int bin = 0; bin <= half; ++bin)
            {
                const double omega = pi * 2.0 * static_cast<double>(bin) / static_cast<double>(fftSize);
                const double sign = (bin & 1) != 0 ? -1.0 : 1.0;
                Matrix chain { 1.0, 0.0, 0.0, 1.0 };
                bool first = true;

                for (const auto& piece : pieces)
                {
                    if (! piece.use)
                        continue;

                    // Magnitudes only. The shared delay is applied once, so
                    // cascading bands does not add a delay per band.
                    const double magnitude = bandMagnitude(piece.designed, omega);
                    const Matrix factor = placementMatrix(magnitude, 1.0, piece.placement);
                    chain = first ? factor : multiply(factor, chain);
                    first = false;
                }

                storeBin(spectrum.data(), fftSize, bin, pick(chain) * sign);
            }

            inverseReal(*fft, spectrum.data(), fftSize, destination.data());
        };

        transformEntry([] (const Matrix& matrix) { return matrix.a; }, built.ll);

        bool needsOffDiagonal = false;

        for (const auto& piece : pieces)
        {
            if (! piece.use)
                continue;

            if (piece.placement == StereoPlacement::mid || piece.placement == StereoPlacement::side)
                needsOffDiagonal = true;
        }

        // Stereo-only chains share one FIR. Anything routed to one side, the
        // mid, or the side needs its own matrix entry.
        bool stereoOnly = ! needsOffDiagonal;

        for (const auto& piece : pieces)
        {
            if (! piece.use)
                continue;

            if (piece.placement != StereoPlacement::stereo)
                stereoOnly = false;
        }

        if (! stereoOnly)
        {
            transformEntry([] (const Matrix& matrix) { return matrix.d; }, built.rr);

            if (needsOffDiagonal)
            {
                transformEntry([] (const Matrix& matrix) { return matrix.b; }, built.lr);
                transformEntry([] (const Matrix& matrix) { return matrix.c; }, built.rl);
            }
        }
        else
        {
            std::copy(built.ll.begin(), built.ll.begin() + fftSize, built.rr.begin());
        }

        built.diagonal = ! needsOffDiagonal || stereoOnly;
        built.sameOnBoth = stereoOnly;
        built.leftIsDelay = impulseAt(built.ll, fftSize, latency);
        built.rightIsDelay = built.sameOnBoth ? built.leftIsDelay : impulseAt(built.rr, fftSize, latency);

        if (! built.diagonal)
        {
            built.leftIsDelay = false;
            built.rightIsDelay = false;
        }
    }

    if (snap || ! kernelReady)
    {
        active = std::move(built);
        fadingKernel = false;
        coeffMix = 0.0f;
    }
    else
    {
        staged = std::move(built);
        fadingKernel = true;
        coeffMix = 0.0f;
    }

    // The move above left the scratch vectors empty. Put the capacity back so
    // the next redesign does not allocate on the audio thread.
    const auto refill = [this] (Kernel& kernel)
    {
        if (static_cast<int>(kernel.ll.size()) < maxFir)
            kernel.ll.assign(static_cast<std::size_t>(maxFir), 0.0f);

        if (static_cast<int>(kernel.rr.size()) < maxFir)
            kernel.rr.assign(static_cast<std::size_t>(maxFir), 0.0f);

        if (static_cast<int>(kernel.lr.size()) < maxFir)
            kernel.lr.assign(static_cast<std::size_t>(maxFir), 0.0f);

        if (static_cast<int>(kernel.rl.size()) < maxFir)
            kernel.rl.assign(static_cast<std::size_t>(maxFir), 0.0f);
    };

    if (snap || ! fadingKernel)
        refill(staged);
    else
        refill(active);

    kernelReady = active.length > 0;
    designedChannels = (historyChannels > 0 && historyChannels < 2) ? 1 : 2;
    dirty = false;
}

void LinearPhaseStage::buildWorkspace() noexcept
{
    workspaceFrames = capturedSamples;
    workspaceChannels = std::max(1, std::min(capturedChannels, maxChannels));

    if (maxFir <= 0 || workspaceFrames <= 0)
        return;

    for (int channel = 0; channel < workspaceChannels; ++channel)
    {
        float* dest = workspace[channel].data();
        const float* past = history[channel].data();
        const int older = maxFir - 1;

        if (older > 0)
            std::memcpy(dest, past + 1, static_cast<std::size_t>(older) * sizeof(float));

        std::memcpy(dest + older,
                    captured[channel].data(),
                    static_cast<std::size_t>(workspaceFrames) * sizeof(float));
    }
}

void LinearPhaseStage::appendHistory() noexcept
{
    if (maxFir <= 0 || capturedSamples <= 0)
        return;

    const int count = std::min(capturedSamples, maxFir);

    for (int channel = 0; channel < std::max(1, std::min(capturedChannels, maxChannels)); ++channel)
    {
        float* past = history[channel].data();
        const float* incoming = captured[channel].data();

        if (count >= maxFir)
        {
            std::memcpy(past, incoming + (capturedSamples - maxFir), static_cast<std::size_t>(maxFir) * sizeof(float));
            continue;
        }

        std::memmove(past, past + count, static_cast<std::size_t>(maxFir - count) * sizeof(float));
        std::memcpy(past + (maxFir - count), incoming, static_cast<std::size_t>(count) * sizeof(float));
    }

    historyChannels = std::max(1, std::min(capturedChannels, maxChannels));
}

void LinearPhaseStage::captureInput(const juce::AudioBuffer<float>& dry) noexcept
{
    if (! prepared)
        return;

    const int channels = std::max(1, std::min(dry.getNumChannels(), maxChannels));
    const int frames = std::min(dry.getNumSamples(), chunkSamples);

    if (frames <= 0)
        return;

    capturedChannels = channels;
    capturedSamples = frames;

    for (int channel = 0; channel < channels; ++channel)
    {
        const float* source = dry.getReadPointer(channel);
        std::memcpy(captured[channel].data(), source, static_cast<std::size_t>(frames) * sizeof(float));
    }

    for (int channel = channels; channel < maxChannels; ++channel)
        std::fill(captured[channel].begin(), captured[channel].begin() + frames, 0.0f);

    buildWorkspace();
    appendHistory();
    inputCaptured = true;

    if (capturedChannels != designedChannels)
        dirty = true;
}

void LinearPhaseStage::clockBypass(const juce::AudioBuffer<float>& dry) noexcept
{
    if (! prepared || mode != ProcessingMode::linearPhase || bypassDelay <= 0)
        return;

    const int channels = std::min(dry.getNumChannels(), maxChannels);
    const int frames = std::min(dry.getNumSamples(), chunkSamples);

    for (int index = 0; index < frames; ++index)
    {
        slew(bypassMix, 1.0f, mixStep);

        for (int channel = 0; channel < channels; ++channel)
            bypass[channel].push(dry.getSample(channel, index));
    }
}

void LinearPhaseStage::renderKernel(const Kernel& kernel, float* left, float* right, int frames) const noexcept
{
    if (kernel.length <= 0 || frames <= 0 || maxFir <= 0)
        return;

    const float* newestLeft = workspace[0].data() + (maxFir - 1);
    const float* newestRight = workspaceChannels > 1 ? workspace[1].data() + (maxFir - 1) : newestLeft;

    std::fill(left, left + frames, 0.0f);

    if (right != nullptr)
        std::fill(right, right + frames, 0.0f);

    auto renderOne = [&] (const std::vector<float>& coefficients, bool asDelay, const float* newest, float* destination)
    {
        if (asDelay)
            readDelay(newest, kernel.latency, destination, frames);
        else
            accumulate(coefficients.data(), kernel.length, newest, destination, frames);
    };

    if (kernel.diagonal)
    {
        renderOne(kernel.ll, kernel.leftIsDelay, newestLeft, left);

        if (right != nullptr)
        {
            if (kernel.sameOnBoth)
                renderOne(kernel.ll, kernel.leftIsDelay, newestRight, right);
            else
                renderOne(kernel.rr, kernel.rightIsDelay, newestRight, right);
        }

        return;
    }

    accumulate(kernel.ll.data(), kernel.length, newestLeft, left, frames);

    if (workspaceChannels > 1)
        accumulate(kernel.lr.data(), kernel.length, newestRight, left, frames);

    if (right == nullptr)
        return;

    accumulate(kernel.rl.data(), kernel.length, newestLeft, right, frames);

    if (workspaceChannels > 1)
        accumulate(kernel.rr.data(), kernel.length, newestRight, right, frames);
    else
        accumulate(kernel.rr.data(), kernel.length, newestLeft, right, frames);
}

void LinearPhaseStage::apply(juce::AudioBuffer<float>& wet) noexcept
{
    if (! prepared || ! inputCaptured)
        return;

    inputCaptured = false;

    const bool producing = engaged();

    if (dirty && producing)
        redesign(false);

    if (! producing || ! kernelReady || capturedSamples <= 0)
        return;

    const int channels = std::min(wet.getNumChannels(), capturedChannels);
    const int frames = std::min(wet.getNumSamples(), capturedSamples);

    if (channels <= 0 || frames <= 0)
        return;

    float* leftA = renderA[0].data();
    float* rightA = channels > 1 ? renderA[1].data() : nullptr;
    renderKernel(active, leftA, rightA, frames);

    float* leftB = nullptr;
    float* rightB = nullptr;

    if (fadingKernel && staged.length > 0)
    {
        leftB = renderB[0].data();
        rightB = channels > 1 ? renderB[1].data() : nullptr;
        renderKernel(staged, leftB, rightB, frames);
    }

    for (int index = 0; index < frames; ++index)
    {
        slew(modeMix, modeTarget, mixStep);

        if (fadingKernel)
            slew(coeffMix, 1.0f, mixStep);

        if (modeMix <= 0.0f && modeTarget <= 0.0f)
            continue;

        for (int channel = 0; channel < channels; ++channel)
        {
            const float current = channel == 0 ? leftA[index] : rightA[index];
            float linear = current;

            if (leftB != nullptr)
            {
                const float next = channel == 0 ? leftB[index] : rightB[index];
                linear = current + (next - current) * coeffMix;
            }

            const float minimum = wet.getSample(channel, index);
            const float mixed = modeMix >= 1.0f ? linear : minimum + (linear - minimum) * modeMix;

            if (std::isfinite(mixed))
                wet.setSample(channel, index, mixed);
            else
                wet.setSample(channel, index, 0.0f);
        }
    }

    if (fadingKernel && coeffMix >= 1.0f)
    {
        std::swap(active, staged);
        fadingKernel = false;
        coeffMix = 0.0f;
    }

    if (modeMix <= 0.0f && modeTarget <= 0.0f)
        fadingKernel = false;
}

void LinearPhaseStage::mixBypass(juce::AudioBuffer<float>& buffer) noexcept
{
    if (bypassDelay <= 0)
        return;

    const int channels = std::min(buffer.getNumChannels(), maxChannels);
    const int frames = buffer.getNumSamples();

    for (int index = 0; index < frames; ++index)
    {
        slew(bypassMix, 1.0f, mixStep);

        for (int channel = 0; channel < channels; ++channel)
        {
            const float input = buffer.getSample(channel, index);
            const float from = bypassDelayFrom <= 0 ? input : bypass[channel].read(bypassDelayFrom);
            const float to = bypassDelay <= 0 ? input : bypass[channel].read(bypassDelay);
            const float delayed = bypassDelayFrom == bypassDelay || bypassMix >= 1.0f
                                      ? to
                                      : from + (to - from) * bypassMix;
            bypass[channel].push(input);
            buffer.setSample(channel, index, std::isfinite(delayed) ? delayed : 0.0f);
        }
    }
}

void LinearPhaseStage::processBypassed(juce::AudioBuffer<float>& buffer) noexcept
{
    if (! prepared)
        return;

    captureInput(buffer);
    inputCaptured = false;

    if (mode != ProcessingMode::linearPhase)
        return;

    if (dirty)
        redesign(false);

    if (bypassDelay > 0)
        mixBypass(buffer);
}

} // namespace lindir
