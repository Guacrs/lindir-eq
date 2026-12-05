// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#include "State/ParameterIDs.h"

#include <juce_audio_utils/juce_audio_utils.h>

#include <cmath>
#include <iostream>
#include <utility>
#include <vector>

namespace
{

constexpr const char* auIdentifier = "AudioUnit:Effects/aufx,Lndr,Guac";
constexpr float fallbackGainMinDb = -24.0f;
constexpr float fallbackGainMaxDb = 24.0f;
constexpr double levelToleranceDb = 0.5;

void logLine(const juce::String& message)
{
    std::cout << message.toRawUTF8() << '\n';
}

int fail(const juce::String& message)
{
    std::cerr << "LindirPreview: " << message.toRawUTF8() << '\n';
    return 1;
}

bool knownEqType(const juce::String& name)
{
    const juce::String trimmed = name.trim();

    for (int index = 0; index < static_cast<int>(lindir::EqType::count); ++index)
    {
        if (trimmed.equalsIgnoreCase(lindir::eqTypeNames[index])
            || trimmed.equalsIgnoreCase(juce::String(lindir::eqTypeNames[index]).removeCharacters(" ")))
            return true;
    }

    const char* aliases[] = { "lowcut", "highcut", "lowshelf", "highshelf", "bandpass" };

    for (const char* alias : aliases)
        if (trimmed.equalsIgnoreCase(alias))
            return true;

    return false;
}

bool knownSlope(int slopeDb)
{
    for (const int slope : lindir::slopeDbPerOctave)
        if (slope == slopeDb)
            return true;

    return false;
}

juce::String safeFileName(const juce::String& name)
{
    juce::String safe;

    for (int index = 0; index < name.length(); ++index)
    {
        const juce::juce_wchar character = name[index];

        if (juce::CharacterFunctions::isLetterOrDigit(character)
            || character == '-' || character == '_' || character == '.')
            safe += character;
        else
            safe += '-';
    }

    return safe;
}

struct PreviewBand
{
    int index = 1;
    bool enabled = true;
    juce::String type { "Bell" };
    float frequencyHz = 1000.0f;
    float gainDb = 0.0f;
    float q = 1.0f;
    int slopeDb = 12;
    juce::String placement { "Stereo" };
    bool dynamic = false;
    float thresholdDb = lindir::dynamicThresholdDefaultDb;
    float rangeDb = lindir::dynamicRangeDefaultDb;
    float attackMs = lindir::dynamicAttackDefaultMs;
    float releaseMs = lindir::dynamicReleaseDefaultMs;
    bool external = false;
};

struct SidechainSource
{
    bool enabled = false;
    float frequencyHz = 400.0f;
    float amplitude = 0.25f;
    float pulseHz = 2.0f;
    float duty = 0.9f;
};

struct SidechainClock
{
    double time = 0.0;
    double tonePhase = 0.0;
};

struct ResponseCheck
{
    float frequencyHz = 1000.0f;
    float minDb = 0.0f;
    float maxDb = 0.0f;
    bool hasMin = false;
    bool hasMax = false;
};

struct Preset
{
    juce::String name;
    juce::String fileName;
    float outputGainDb = 0.0f;
    bool bypass = false;
    bool autoGain = false;
    juce::String processingMode { "Zero Latency" };
    juce::String linearQuality { "Even" };
    juce::Array<PreviewBand> bands;
    juce::Array<ResponseCheck> responseChecks;
    SidechainSource sidechain;
};

struct PreviewConfig
{
    double sampleRate = 48000.0;
    double durationSeconds = 10.0;
    int blockSize = 480;
    juce::Array<Preset> presets;
};

int loadConfig(const juce::File& file, PreviewConfig& config)
{
    const auto parsed = juce::JSON::parse(file.loadFileAsString());

    if (! parsed.isObject())
        return fail("Could not parse preset config " + file.getFullPathName());

    config.sampleRate = static_cast<double>(parsed.getProperty("sampleRate", config.sampleRate));
    config.durationSeconds = static_cast<double>(parsed.getProperty("durationSeconds", config.durationSeconds));
    config.blockSize = static_cast<int>(parsed.getProperty("blockSize", config.blockSize));

    if (config.sampleRate < 8000.0 || config.durationSeconds <= 0.0 || config.blockSize <= 0)
        return fail("Preset config has an unusable sample rate, duration, or block size");

    const auto* list = parsed.getProperty("presets", juce::var()).getArray();

    if (list == nullptr || list->isEmpty())
        return fail("Preset config has no presets array");

    for (const auto& item : *list)
    {
        Preset preset;
        preset.name = item.getProperty("name", juce::var()).toString().trim();
        preset.fileName = safeFileName(preset.name);
        preset.outputGainDb = static_cast<float>(static_cast<double>(item.getProperty("outputGainDb", 0.0)));
        preset.bypass = static_cast<bool>(item.getProperty("bypass", false));
        preset.autoGain = static_cast<bool>(item.getProperty("autoGain", false));
        preset.processingMode = item.getProperty("processingMode", "Zero Latency").toString();
        preset.linearQuality = item.getProperty("linearQuality", "Even").toString();

        if (lindir::processingModeIndex(preset.processingMode) < 0)
            return fail(preset.name + " has an unknown processing mode \"" + preset.processingMode + "\"");

        if (lindir::linearQualityIndex(preset.linearQuality) < 0)
            return fail(preset.name + " has an unknown linear quality \"" + preset.linearQuality + "\"");

        const auto* bands = item.getProperty("bands", juce::var()).getArray();

        if (bands != nullptr)
        {
            int position = 1;

            for (const auto& bandVar : *bands)
            {
                PreviewBand band;
                band.index = static_cast<int>(bandVar.getProperty("band", position));
                band.enabled = static_cast<bool>(bandVar.getProperty("enabled", true));
                band.type = bandVar.getProperty("type", "Bell").toString();
                band.frequencyHz = static_cast<float>(static_cast<double>(bandVar.getProperty("frequencyHz", 1000.0)));
                band.gainDb = static_cast<float>(static_cast<double>(bandVar.getProperty("gainDb", 0.0)));
                band.q = static_cast<float>(static_cast<double>(bandVar.getProperty("q", 1.0)));
                band.slopeDb = static_cast<int>(bandVar.getProperty("slopeDb", bandVar.getProperty("slope", 12)));
                band.placement = bandVar.getProperty("placement", "Stereo").toString();
                band.dynamic = static_cast<bool>(bandVar.getProperty("dynamic", false));
                band.thresholdDb = static_cast<float>(static_cast<double>(bandVar.getProperty("thresholdDb", lindir::dynamicThresholdDefaultDb)));
                band.rangeDb = static_cast<float>(static_cast<double>(bandVar.getProperty("rangeDb", lindir::dynamicRangeDefaultDb)));
                band.attackMs = static_cast<float>(static_cast<double>(bandVar.getProperty("attackMs", lindir::dynamicAttackDefaultMs)));
                band.releaseMs = static_cast<float>(static_cast<double>(bandVar.getProperty("releaseMs", lindir::dynamicReleaseDefaultMs)));
                const auto trigger = bandVar.getProperty("trigger", "Internal").toString().trim();

                if (trigger.equalsIgnoreCase("External"))
                    band.external = true;
                else if (! trigger.equalsIgnoreCase("Internal"))
                    return fail(preset.name + " has an unknown trigger \"" + trigger + "\"");

                if (lindir::stereoPlacementIndex(band.placement) == 0
                    && ! band.placement.trim().equalsIgnoreCase("Stereo"))
                    return fail(preset.name + " has an unknown placement \"" + band.placement + "\"");

                if (band.index < 1 || band.index > lindir::maxBands)
                    return fail(preset.name + " uses a band index outside 1.." + juce::String(lindir::maxBands));

                if (! knownEqType(band.type))
                    return fail(preset.name + " has an unknown band type \"" + band.type + "\"");

                if (! knownSlope(band.slopeDb))
                    return fail(preset.name + " has a slope that is not one of the built-in choices");

                preset.bands.add(band);
                ++position;
            }
        }

        if (auto* sidechain = item.getProperty("sidechain", juce::var()).getDynamicObject())
        {
            preset.sidechain.enabled = true;
            preset.sidechain.frequencyHz = static_cast<float>(static_cast<double>(sidechain->getProperty("frequencyHz")));
            preset.sidechain.amplitude = static_cast<float>(static_cast<double>(sidechain->getProperty("amplitude")));
            preset.sidechain.pulseHz = static_cast<float>(static_cast<double>(sidechain->getProperty("pulseHz")));
            preset.sidechain.duty = static_cast<float>(static_cast<double>(sidechain->getProperty("duty")));

            if (preset.sidechain.frequencyHz < 20.0f || preset.sidechain.frequencyHz > 20000.0f)
                return fail(preset.name + " sidechain frequency is out of range");

            if (preset.sidechain.amplitude <= 0.0f || preset.sidechain.amplitude > 1.0f)
                return fail(preset.name + " sidechain amplitude must be above 0 and at most 1");

            if (preset.sidechain.pulseHz <= 0.0f || preset.sidechain.pulseHz > 40.0f)
                return fail(preset.name + " sidechain pulse rate is out of range");

            if (preset.sidechain.duty <= 0.0f || preset.sidechain.duty > 1.0f)
                return fail(preset.name + " sidechain duty must be above 0 and at most 1");
        }

        const auto* checks = item.getProperty("responseChecks", juce::var()).getArray();

        if (checks != nullptr)
        {
            for (const auto& checkVar : *checks)
            {
                ResponseCheck check;
                check.frequencyHz = static_cast<float>(static_cast<double>(checkVar.getProperty("frequencyHz", 0.0)));

                if (auto* object = checkVar.getDynamicObject())
                {
                    if (object->hasProperty("minDb"))
                    {
                        check.hasMin = true;
                        check.minDb = static_cast<float>(static_cast<double>(object->getProperty("minDb")));
                    }

                    if (object->hasProperty("maxDb"))
                    {
                        check.hasMax = true;
                        check.maxDb = static_cast<float>(static_cast<double>(object->getProperty("maxDb")));
                    }
                }

                if (check.frequencyHz < 10.0f || (! check.hasMin && ! check.hasMax))
                    return fail(preset.name + " has a response check without a frequency and a limit");

                preset.responseChecks.add(check);
            }
        }

        if (preset.fileName.isEmpty())
            return fail("A preset is missing a usable name");

        for (const auto& existing : config.presets)
        {
            if (existing.fileName == preset.fileName)
                return fail("Duplicate preset name " + preset.name);
        }

        config.presets.add(preset);
    }

    return 0;
}

float tone(double phase)
{
    const double sample = std::sin(phase)
                        + (1.0 / 9.0) * std::sin(3.0 * phase)
                        + (1.0 / 25.0) * std::sin(5.0 * phase);
    return static_cast<float>(sample);
}

double beatEnvelope(double positionSeconds, double beatSeconds)
{
    constexpr double attackSeconds = 0.01;
    constexpr double releaseSeconds = 0.02;
    double envelope = 1.0;

    if (positionSeconds < attackSeconds)
        envelope = positionSeconds / attackSeconds;

    const double remaining = beatSeconds - positionSeconds;

    if (remaining < releaseSeconds)
        envelope *= juce::jmax(0.0, remaining / releaseSeconds);

    envelope *= std::exp(-2.2 * positionSeconds);
    return envelope;
}

void renderSource(juce::AudioBuffer<float>& buffer, double sampleRate, int numSamples)
{
    // Original synthesis: a 96 BPM loop (16 beats in 10 s) plus an exponential sweep.
    constexpr double beatSeconds = 0.625;
    constexpr double notes[] = {
        110.0, 110.0, 130.81278265, 146.83238396,
        164.81377846, 164.81377846, 146.83238396, 130.81278265
    };
    constexpr int noteCount = static_cast<int>(sizeof(notes) / sizeof(notes[0]));
    constexpr double chordFrequencies[] = { 220.0, 277.18263098, 329.62755691 };
    const int beatSamples = static_cast<int>(std::llround(beatSeconds * sampleRate));
    const double durationSeconds = static_cast<double>(numSamples) / sampleRate;

    buffer.setSize(2, numSamples);
    buffer.clear();

    auto* left = buffer.getWritePointer(0);
    double bassPhase = 0.0;
    double chordPhase[3] = { 0.0, 0.0, 0.0 };
    double sweepPhase = 0.0;

    for (int index = 0; index < numSamples; ++index)
    {
        const double timeSeconds = static_cast<double>(index) / sampleRate;
        const int beat = beatSamples > 0 ? index / beatSamples : 0;
        const int indexInBeat = beatSamples > 0 ? index % beatSamples : 0;
        const double beatPosition = static_cast<double>(indexInBeat) / sampleRate;
        const double noteFrequency = notes[beat % noteCount];
        const double envelope = beatEnvelope(beatPosition, beatSeconds);

        bassPhase += juce::MathConstants<double>::twoPi * noteFrequency / sampleRate;
        float sample = 0.22f * tone(bassPhase) * static_cast<float>(envelope);

        const bool chordBeat = (beat % 4) == 0;
        const double chordEnvelope = chordBeat ? std::exp(-6.0 * beatPosition) : 0.0;

        for (int partial = 0; partial < 3; ++partial)
        {
            chordPhase[partial] += juce::MathConstants<double>::twoPi * chordFrequencies[partial] / sampleRate;
            sample += 0.045f * static_cast<float>(std::sin(chordPhase[partial]) * chordEnvelope);
        }

        const double sweepFrequency = 80.0 * std::pow(8000.0 / 80.0, timeSeconds / durationSeconds);
        sweepPhase += juce::MathConstants<double>::twoPi * sweepFrequency / sampleRate;
        sample += 0.07f * static_cast<float>(std::sin(sweepPhase));

        left[index] = sample;
    }

    auto* right = buffer.getWritePointer(1);
    constexpr int delaySamples = 17;

    for (int index = 0; index < numSamples; ++index)
    {
        const float delayed = index >= delaySamples ? left[index - delaySamples] : 0.0f;
        right[index] = (0.82f * left[index]) + (0.18f * delayed);
    }

    const float peak = buffer.getMagnitude(0, numSamples);

    if (peak > 0.0f)
        buffer.applyGain(0.25f / peak);
}

int writeWav(const juce::File& file, const juce::AudioBuffer<float>& buffer, double sampleRate)
{
    file.deleteFile();
    auto stream = std::make_unique<juce::FileOutputStream>(file);

    if (stream->failedToOpen())
        return fail("Could not open " + file.getFullPathName());

    juce::WavAudioFormat format;
    auto writer = std::unique_ptr<juce::AudioFormatWriter>(
        format.createWriterFor(stream.get(),
                                sampleRate,
                                static_cast<unsigned int>(buffer.getNumChannels()),
                                24,
                                {},
                                0));

    if (writer == nullptr)
        return fail("Could not create a 24-bit WAV writer for " + file.getFullPathName());

    stream.release();

    if (! writer->writeFromAudioSampleBuffer(buffer, 0, buffer.getNumSamples()))
        return fail("Could not write " + file.getFullPathName());

    return 0;
}

double channelRms(const juce::AudioBuffer<float>& buffer, int channel, int startSample)
{
    const int numSamples = buffer.getNumSamples();

    if (startSample >= numSamples)
        return 0.0;

    const float* data = buffer.getReadPointer(channel);
    double sum = 0.0;
    const int count = numSamples - startSample;

    for (int index = startSample; index < numSamples; ++index)
    {
        const double sample = static_cast<double>(data[index]);
        sum += sample * sample;
    }

    return std::sqrt(sum / static_cast<double>(count));
}

double stereoRms(const juce::AudioBuffer<float>& buffer, int startSample)
{
    double sum = 0.0;

    for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
        sum += channelRms(buffer, channel, startSample);

    return sum / static_cast<double>(buffer.getNumChannels());
}

juce::AudioProcessorParameter* findParameter(juce::AudioPluginInstance& instance, const juce::String& name)
{
    for (auto* parameter : instance.getParameters())
    {
        if (parameter != nullptr && parameter->getName(128).equalsIgnoreCase(name))
            return parameter;
    }

    return nullptr;
}

float normalisedFromDisplayedRange(juce::AudioProcessorParameter& parameter, float plain)
{
    const float displayedAtZero = parameter.getText(0.0f, 64).getFloatValue();
    const float displayedAtOne = parameter.getText(1.0f, 64).getFloatValue();
    const float displayedSpan = displayedAtOne - displayedAtZero;
    const float minPlain = std::abs(displayedSpan) > 2.0f ? displayedAtZero : fallbackGainMinDb;
    const float maxPlain = std::abs(displayedSpan) > 2.0f ? displayedAtOne : fallbackGainMaxDb;
    const float span = maxPlain - minPlain;

    if (std::abs(span) < 1.0e-4f)
        return 0.0f;

    return juce::jlimit(0.0f, 1.0f, (plain - minPlain) / span);
}

int setOutputGain(juce::AudioPluginInstance& instance, float decibels)
{
    auto* parameter = findParameter(instance, "Output Gain");

    if (parameter == nullptr)
        return fail("Hosted Audio Unit has no Output Gain parameter");

    parameter->setValueNotifyingHost(parameter->getValueForText(juce::String(decibels, 1)));
    const float readBack = parameter->getCurrentValueAsText().getFloatValue();

    if (std::abs(readBack - decibels) > 0.05f)
        parameter->setValueNotifyingHost(normalisedFromDisplayedRange(*parameter, decibels));

    const float confirmed = parameter->getCurrentValueAsText().getFloatValue();
    logLine("  Output Gain reads " + parameter->getCurrentValueAsText()
            + " (requested " + juce::String(decibels, 1) + " dB)");

    if (std::abs(confirmed - decibels) > 0.05f)
        return fail("Output Gain did not take the requested value");

    return 0;
}

int setProcessingMode(juce::AudioPluginInstance& instance, const juce::String& modeName)
{
    auto* parameter = findParameter(instance, "Processing Mode");

    if (parameter == nullptr)
        return fail("Hosted Audio Unit has no Processing Mode parameter");

    const int index = lindir::processingModeIndex(modeName);

    if (index < 0)
        return fail("Unknown processing mode \"" + modeName + "\"");

    parameter->setValueNotifyingHost(lindir::normalisedIndex(index, lindir::selectableProcessingModeCount));
    const juce::String text = parameter->getCurrentValueAsText();

    if (! text.equalsIgnoreCase(lindir::processingModeNames[index]))
        return fail("Processing Mode reads \"" + text + "\"");

    logLine("  Processing Mode reads " + text);
    return 0;
}

int setLinearQuality(juce::AudioPluginInstance& instance, const juce::String& qualityName)
{
    auto* parameter = findParameter(instance, "Linear Quality");

    if (parameter == nullptr)
        return fail("Hosted Audio Unit has no Linear Quality parameter");

    const int index = lindir::linearQualityIndex(qualityName);

    if (index < 0)
        return fail("Unknown linear quality \"" + qualityName + "\"");

    parameter->setValueNotifyingHost(lindir::normalisedIndex(index, lindir::linearQualityCount));
    const juce::String text = parameter->getCurrentValueAsText();

    if (! text.equalsIgnoreCase(lindir::linearQualityNames[index]))
        return fail("Linear Quality reads \"" + text + "\"");

    logLine("  Linear Quality reads " + text);
    return 0;
}

int setAutoGain(juce::AudioPluginInstance& instance, bool enabled)
{
    auto* parameter = findParameter(instance, "Auto Gain");

    if (parameter == nullptr)
        return fail("Hosted Audio Unit has no Auto Gain parameter");

    parameter->setValueNotifyingHost(enabled ? 1.0f : 0.0f);
    const bool applied = parameter->getValue() >= 0.5f;
    logLine("  Auto Gain reads " + parameter->getCurrentValueAsText());

    if (applied != enabled)
        return fail("Auto Gain did not take the requested value");

    return 0;
}

int setBypass(juce::AudioPluginInstance& instance, bool bypassed)
{
    const float value = bypassed ? 1.0f : 0.0f;
    auto* named = findParameter(instance, "Bypass");
    auto* hostBypass = instance.getBypassParameter();

    if (named == nullptr && hostBypass == nullptr)
        return fail("Hosted Audio Unit has no Bypass parameter");

    if (named != nullptr)
        named->setValueNotifyingHost(value);

    if (hostBypass != nullptr && hostBypass != named)
        hostBypass->setValueNotifyingHost(value);

    auto* confirmation = hostBypass != nullptr ? hostBypass : named;

    if (confirmation == nullptr)
        return fail("Hosted Audio Unit bypass parameter disappeared");

    const bool engaged = confirmation->getValue() >= 0.5f;

    if (engaged != bypassed)
        return fail("Bypass did not take the requested value");

    logLine(juce::String("  Bypass ") + (bypassed ? "on" : "off"));
    return 0;
}

float nextSidechainSample(const SidechainSource& source, SidechainClock& clock, double sampleRate)
{
    const double period = 1.0 / static_cast<double>(source.pulseHz);
    const double position = std::fmod(clock.time, period);
    const bool open = position < period * static_cast<double>(source.duty);
    const float value = open ? source.amplitude * static_cast<float>(std::sin(clock.tonePhase)) : 0.0f;
    clock.tonePhase += juce::MathConstants<double>::twoPi * static_cast<double>(source.frequencyHz) / sampleRate;
    clock.time += 1.0 / sampleRate;
    return value;
}

void renderThroughPlugin(juce::AudioPluginInstance& instance,
                         const juce::AudioBuffer<float>& source,
                         juce::AudioBuffer<float>& rendered,
                         int blockSize,
                         const SidechainSource& sidechain)
{
    rendered.setSize(source.getNumChannels(), source.getNumSamples());
    rendered.clear();

    const int bufferChannels = std::max(instance.getTotalNumInputChannels(), instance.getTotalNumOutputChannels());
    const int mainChannels = std::min(source.getNumChannels(), instance.getMainBusNumInputChannels());
    const int sideStart = instance.getMainBusNumInputChannels();
    const int sideCount = sidechain.enabled ? instance.getChannelCountOfBus(true, 1) : 0;
    juce::AudioBuffer<float> block(std::max(bufferChannels, source.getNumChannels()), blockSize);
    juce::MidiBuffer midi;
    SidechainClock clock;
    const int numSamples = source.getNumSamples();

    for (int offset = 0; offset < numSamples; offset += blockSize)
    {
        const int count = std::min(blockSize, numSamples - offset);
        block.clear();

        for (int channel = 0; channel < mainChannels; ++channel)
            block.copyFrom(channel, 0, source, channel, offset, count);

        if (sideCount > 0)
        {
            for (int sample = 0; sample < count; ++sample)
            {
                const float value = nextSidechainSample(sidechain, clock, instance.getSampleRate());

                for (int channel = 0; channel < sideCount; ++channel)
                    block.setSample(sideStart + channel, sample, value);
            }
        }

        juce::AudioBuffer<float> slice(block.getArrayOfWritePointers(), bufferChannels, count);
        instance.processBlock(slice, midi);

        for (int channel = 0; channel < source.getNumChannels(); ++channel)
            rendered.copyFrom(channel, offset, slice, channel, 0, count);
    }
}

int readWav(const juce::File& file, juce::AudioBuffer<float>& buffer, double expectedRate)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    auto reader = std::unique_ptr<juce::AudioFormatReader>(formats.createReaderFor(file));

    if (reader == nullptr)
        return fail("Could not read " + file.getFullPathName());

    if (reader->bitsPerSample != 24u)
        return fail(file.getFileName() + " is not 24-bit");

    if (reader->numChannels != 2u)
        return fail(file.getFileName() + " is not stereo");

    if (std::abs(reader->sampleRate - expectedRate) > 0.5)
        return fail(file.getFileName() + " sample rate is " + juce::String(reader->sampleRate, 1));

    if (reader->lengthInSamples <= 0 || reader->lengthInSamples > 100000000LL)
        return fail(file.getFileName() + " has an unexpected length");

    const int length = static_cast<int>(reader->lengthInSamples);
    buffer.setSize(2, length);

    if (! reader->read(&buffer, 0, length, 0, true, true))
        return fail("Could not decode " + file.getFullPathName());

    return 0;
}

int checkLevel(const Preset& preset,
               const juce::AudioBuffer<float>& source,
               const juce::AudioBuffer<float>& rendered,
               double sampleRate,
               juce::String& report)
{
    const int startSample = juce::jmin(rendered.getNumSamples() - 1,
                                        static_cast<int>(std::llround(sampleRate)));
    const double sourceLevel = stereoRms(source, startSample);
    const double renderedLevel = stereoRms(rendered, startSample);

    if (sourceLevel < 1.0e-4)
        return fail("Synthetic source is silent");

    for (int channel = 0; channel < rendered.getNumChannels(); ++channel)
    {
        if (channelRms(rendered, channel, startSample) < sourceLevel * 0.02)
            return fail(preset.fileName + " has a silent channel");
    }

    const float peak = rendered.getMagnitude(0, rendered.getNumSamples());

    if (peak > 0.99f)
        return fail(preset.fileName + " clipped");

    const double measuredDb = 20.0 * std::log10(renderedLevel / sourceLevel);
    const bool shaped = ! preset.bands.isEmpty();
    const double expectedDb = preset.bypass ? 0.0 : static_cast<double>(preset.outputGainDb);
    const double errorDb = std::abs(measuredDb - expectedDb);

    report << preset.fileName << ".wav"
           << "  outputGainDb=" << juce::String(preset.outputGainDb, 1)
           << "  bypass=" << (preset.bypass ? "on" : "off")
           << "  autoGain=" << (preset.autoGain ? "on" : "off")
           << "  bands=" << preset.bands.size()
           << "  measured=" << juce::String(measuredDb, 2) << " dB";

    if (shaped)
        report << "  level check=finite, not silent, not clipped\n";
    else
        report << "  expected=" << juce::String(expectedDb, 2) << " dB\n";

    logLine("  " + preset.fileName + ".wav measured " + juce::String(measuredDb, 2) + " dB"
            + (shaped ? " (shaped curve)" : ", expected " + juce::String(expectedDb, 2) + " dB"));

    if (! shaped && errorDb > levelToleranceDb)
        return fail(preset.fileName + " level is outside " + juce::String(levelToleranceDb, 1) + " dB");

    return 0;
}

int confirmPlain(juce::AudioProcessorParameter& parameter,
                 const juce::String& name,
                 float requested,
                 float tolerance,
                 bool logValues)
{
    const float readBack = parameter.getCurrentValueAsText().getFloatValue();

    if (logValues)
        logLine("  " + name + " reads " + parameter.getCurrentValueAsText()
                + " (requested " + juce::String(requested, 4) + ")");

    if (std::abs(readBack - requested) > tolerance)
        return fail(name + " did not take the requested value");

    return 0;
}

int setBand(juce::AudioPluginInstance& instance, const PreviewBand& band, bool logValues)
{
    const juce::String label = "Band " + juce::String(band.index) + " ";
    auto* enabled = findParameter(instance, label + "Enabled");
    auto* type = findParameter(instance, label + "Type");
    auto* frequency = findParameter(instance, label + "Frequency");
    auto* gain = findParameter(instance, label + "Gain");
    auto* q = findParameter(instance, label + "Q");
    auto* slope = findParameter(instance, label + "Slope");
    auto* placement = findParameter(instance, label + "Placement");
    auto* dynamic = findParameter(instance, label + "Dynamics");
    auto* threshold = findParameter(instance, label + "Threshold");
    auto* range = findParameter(instance, label + "Range");
    auto* attack = findParameter(instance, label + "Attack");
    auto* release = findParameter(instance, label + "Release");

    if (enabled == nullptr || type == nullptr || frequency == nullptr
        || gain == nullptr || q == nullptr || slope == nullptr || placement == nullptr
        || dynamic == nullptr || threshold == nullptr || range == nullptr
        || attack == nullptr || release == nullptr)
        return fail("Hosted Audio Unit is missing parameters for band " + juce::String(band.index));

    enabled->setValueNotifyingHost(band.enabled ? 1.0f : 0.0f);

    if ((enabled->getValue() >= 0.5f) != band.enabled)
        return fail(label + "Enabled did not take the requested value");

    const int typeIndex = lindir::eqTypeIndex(band.type);
    type->setValueNotifyingHost(lindir::normalisedIndex(typeIndex, static_cast<int>(lindir::EqType::count)));
    const juce::String typeText = type->getCurrentValueAsText();

    if (! typeText.equalsIgnoreCase(lindir::eqTypeNames[typeIndex]))
        return fail(label + "Type reads \"" + typeText + "\"");

    if (logValues)
        logLine("  " + label + "Type reads " + typeText);

    const int slopeIndex = lindir::slopeIndexForDb(band.slopeDb);
    slope->setValueNotifyingHost(lindir::normalisedIndex(slopeIndex, lindir::slopeChoiceCount));
    const juce::String slopeText = slope->getCurrentValueAsText();
    const juce::String slopeExpected = lindir::slopeNameForIndex(slopeIndex);

    if (! slopeText.equalsIgnoreCase(slopeExpected))
        return fail(label + "Slope reads \"" + slopeText + "\"");

    if (logValues)
        logLine("  " + label + "Slope reads " + slopeText);

    frequency->setValueNotifyingHost(lindir::normalisedLog(band.frequencyHz,
                                                           lindir::minimumFrequencyHz,
                                                           lindir::maximumFrequencyHz));
    gain->setValueNotifyingHost(lindir::normalisedLinear(band.gainDb,
                                                         lindir::minimumGainDb,
                                                         lindir::maximumGainDb));
    q->setValueNotifyingHost(lindir::normalisedLog(band.q, lindir::minimumQ, lindir::maximumQ));

    const float frequencyTolerance = std::max(1.0f, std::abs(band.frequencyHz) * 0.01f);
    const float qTolerance = std::max(0.02f, std::abs(band.q) * 0.02f);

    if (const int status = confirmPlain(*frequency, label + "Frequency", band.frequencyHz, frequencyTolerance, logValues))
        return status;

    if (const int status = confirmPlain(*gain, label + "Gain", band.gainDb, 0.05f, logValues))
        return status;

    if (const int status = confirmPlain(*q, label + "Q", band.q, qTolerance, logValues))
        return status;

    const int placementIndex = lindir::stereoPlacementIndex(band.placement);
    placement->setValueNotifyingHost(lindir::normalisedIndex(placementIndex, lindir::stereoPlacementCount));
    const juce::String placementText = placement->getCurrentValueAsText();

    if (! placementText.equalsIgnoreCase(lindir::stereoPlacementNames[placementIndex]))
        return fail(label + "Placement reads \"" + placementText + "\"");

    dynamic->setValueNotifyingHost(band.dynamic ? 1.0f : 0.0f);

    if ((dynamic->getValue() >= 0.5f) != band.dynamic)
        return fail(label + "Dynamics did not take the requested value");

    threshold->setValueNotifyingHost(lindir::normalisedLinear(band.thresholdDb,
                                                              lindir::dynamicThresholdMinDb,
                                                              lindir::dynamicThresholdMaxDb));
    range->setValueNotifyingHost(lindir::normalisedLinear(band.rangeDb,
                                                          lindir::dynamicRangeMinDb,
                                                          lindir::dynamicRangeMaxDb));
    attack->setValueNotifyingHost(lindir::normalisedLog(band.attackMs,
                                                        lindir::dynamicAttackMinMs,
                                                        lindir::dynamicAttackMaxMs));
    release->setValueNotifyingHost(lindir::normalisedLog(band.releaseMs,
                                                         lindir::dynamicReleaseMinMs,
                                                         lindir::dynamicReleaseMaxMs));

    if (const int status = confirmPlain(*threshold, label + "Threshold", band.thresholdDb, 0.05f, logValues))
        return status;

    if (const int status = confirmPlain(*range, label + "Range", band.rangeDb, 0.05f, logValues))
        return status;

    const float attackTolerance = std::max(0.2f, std::abs(band.attackMs) * 0.02f);
    const float releaseTolerance = std::max(0.5f, std::abs(band.releaseMs) * 0.02f);

    if (const int status = confirmPlain(*attack, label + "Attack", band.attackMs, attackTolerance, logValues))
        return status;

    if (const int status = confirmPlain(*release, label + "Release", band.releaseMs, releaseTolerance, logValues))
        return status;

    auto* trigger = findParameter(instance, label + "Trigger");

    if (trigger == nullptr)
        return fail("Hosted Audio Unit is missing the trigger for band " + juce::String(band.index));

    const int triggerIndex = band.external ? 1 : 0;
    trigger->setValueNotifyingHost(lindir::normalisedIndex(triggerIndex, lindir::triggerChoiceCount));
    const juce::String triggerText = trigger->getCurrentValueAsText();

    if (! triggerText.equalsIgnoreCase(lindir::triggerNames[triggerIndex]))
        return fail(label + "Trigger reads \"" + triggerText + "\"");

    if (logValues)
        logLine("  " + label + "Trigger reads " + triggerText);

    return 0;
}

float measureToneDb(juce::AudioPluginInstance& instance,
                    double frequency,
                    double sampleRate,
                    int blockSize,
                    const SidechainSource& sidechain,
                    juce::String& error)
{
    constexpr float amplitude = 0.05f;
    constexpr int settleSamples = 12000;
    constexpr int captureSamples = 4800;
    const int total = settleSamples + captureSamples;
    const double step = juce::MathConstants<double>::twoPi * frequency / sampleRate;
    const int bufferChannels = std::max(instance.getTotalNumInputChannels(), instance.getTotalNumOutputChannels());
    const int mainChannels = std::max(1, instance.getMainBusNumInputChannels());
    const int sideStart = instance.getMainBusNumInputChannels();
    const int sideCount = sidechain.enabled ? instance.getChannelCountOfBus(true, 1) : 0;
    juce::AudioBuffer<float> block(std::max(2, bufferChannels), blockSize);
    juce::MidiBuffer midi;
    double phase = 0.0;
    SidechainClock clock;
    double energy = 0.0;
    int captured = 0;
    int done = 0;

    while (done < total)
    {
        const int count = std::min(blockSize, total - done);
        block.clear();

        for (int sample = 0; sample < count; ++sample)
        {
            const float value = amplitude * static_cast<float>(std::sin(phase));
            phase += step;

            for (int channel = 0; channel < std::min(2, mainChannels); ++channel)
                block.setSample(channel, sample, value);

            if (sideCount > 0)
            {
                const float side = nextSidechainSample(sidechain, clock, sampleRate);

                for (int channel = 0; channel < sideCount; ++channel)
                    block.setSample(sideStart + channel, sample, side);
            }
        }

        juce::AudioBuffer<float> slice(block.getArrayOfWritePointers(), std::max(2, bufferChannels), count);
        instance.processBlock(slice, midi);

        for (int sample = 0; sample < count; ++sample)
        {
            if (done + sample < settleSamples)
                continue;

            for (int channel = 0; channel < 2; ++channel)
            {
                const float value = slice.getSample(channel, sample);

                if (! std::isfinite(value))
                {
                    error = "non-finite sample while measuring " + juce::String(frequency, 1) + " Hz";
                    return -200.0f;
                }

                const double sampleValue = static_cast<double>(value);
                energy += sampleValue * sampleValue;
            }

            ++captured;
        }

        done += count;
    }

    if (captured <= 0)
    {
        error = "frequency response measurement captured no samples";
        return -200.0f;
    }

    const double rms = std::sqrt(energy / static_cast<double>(captured * 2));
    const double inputRms = static_cast<double>(amplitude) / std::sqrt(2.0);

    if (rms < 1.0e-10 || inputRms <= 0.0)
        return -200.0f;

    return static_cast<float>(20.0 * std::log10(rms / inputRms));
}

int writeResponsePlot(const juce::File& file,
                      const juce::String& title,
                      const std::vector<std::pair<float, float>>& points)
{
    juce::Image image(juce::Image::RGB, 960, 540, true);
    juce::Graphics g(image);
    g.fillAll(juce::Colour(0xff14161c));

    const float left = 72.0f;
    const float right = 936.0f;
    const float top = 52.0f;
    const float bottom = 488.0f;
    constexpr float minHz = 20.0f;
    constexpr float maxHz = 20000.0f;
    constexpr float minDb = -36.0f;
    constexpr float maxDb = 18.0f;

    auto xForHz = [&] (float hz)
    {
        const float clamped = juce::jlimit(minHz, maxHz, hz);
        const float norm = static_cast<float>(std::log(static_cast<double>(clamped) / minHz)
                                             / std::log(static_cast<double>(maxHz) / minHz));
        return left + norm * (right - left);
    };

    auto yForDb = [&] (float db)
    {
        const float clamped = juce::jlimit(minDb, maxDb, db);
        return bottom - ((clamped - minDb) / (maxDb - minDb)) * (bottom - top);
    };

    g.setColour(juce::Colour(0xff2a303c));
    const float gridHz[] = { 20.0f, 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f, 20000.0f };
    const float gridDb[] = { -36.0f, -24.0f, -12.0f, 0.0f, 6.0f, 12.0f, 18.0f };

    for (const float hz : gridHz)
        g.drawVerticalLine(juce::roundToInt(xForHz(hz)), top, bottom);

    for (const float db : gridDb)
        g.drawHorizontalLine(juce::roundToInt(yForDb(db)), left, right);

    g.setColour(juce::Colour(0xff8d93a3));
    g.drawHorizontalLine(juce::roundToInt(yForDb(0.0f)), left, right);
    g.drawRect(juce::Rectangle<float>(left, top, right - left, bottom - top), 1.0f);

        g.setColour(juce::Colour(0xffa7a093));
        g.setFont(juce::Font(12.0f));

        for (const float hz : gridHz)
        {
            const juce::String label = hz >= 1000.0f
                                           ? juce::String(juce::roundToInt(hz / 1000.0f)) + "k"
                                           : juce::String(juce::roundToInt(hz));

            g.drawText(label,
                   juce::Rectangle<float>(xForHz(hz) - 24.0f, bottom + 4.0f, 48.0f, 16.0f),
                   juce::Justification::centred,
                   false);
    }

    for (const float db : gridDb)
    {
        g.drawText(juce::String(juce::roundToInt(db)),
                   juce::Rectangle<float>(4.0f, yForDb(db) - 8.0f, left - 10.0f, 16.0f),
                   juce::Justification::centredRight,
                   false);
    }

    g.setColour(juce::Colour(0xfff3efe6));
    g.setFont(juce::Font(18.0f));
    g.drawText(title, juce::Rectangle<float>(left, 12.0f, right - left, 28.0f), juce::Justification::centredLeft, false);
    g.setFont(juce::Font(12.0f));
    g.setColour(juce::Colour(0xffa7a093));
    g.drawText("Hz", juce::Rectangle<float>(right - 40.0f, bottom + 4.0f, 40.0f, 16.0f), juce::Justification::centredRight, false);
    g.drawText("dB", juce::Rectangle<float>(8.0f, 16.0f, 40.0f, 16.0f), juce::Justification::centredLeft, false);

    if (points.size() >= 2u)
    {
        juce::Path curve;

        for (std::size_t index = 0; index < points.size(); ++index)
        {
            const float x = xForHz(points[index].first);
            const float y = yForDb(points[index].second);

            if (index == 0)
                curve.startNewSubPath(x, y);
            else
                curve.lineTo(x, y);
        }

        g.setColour(juce::Colour(0xffd08a3e));
        g.strokePath(curve, juce::PathStrokeType(2.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    file.deleteFile();
    juce::FileOutputStream stream(file);

    if (stream.failedToOpen())
        return fail("Could not open " + file.getFullPathName());

    juce::PNGImageFormat png;

    if (! png.writeImageToStream(image, stream))
        return fail("Could not write " + file.getFullPathName());

    return 0;
}

int renderFrequencyResponse(juce::AudioPluginInstance& instance,
                            const Preset& preset,
                            const juce::File& pngFile,
                            double sampleRate,
                            int blockSize,
                            juce::String& report)
{
    constexpr int pointCount = 64;
    constexpr double startHz = 20.0;
    constexpr double endHz = 20000.0;
    std::vector<std::pair<float, float>> points;
    points.reserve(static_cast<std::size_t>(pointCount));

    for (int index = 0; index < pointCount; ++index)
    {
        const double hz = startHz * std::pow(endHz / startHz, static_cast<double>(index) / static_cast<double>(pointCount - 1));
        juce::String error;
        const float measured = measureToneDb(instance, hz, sampleRate, blockSize, preset.sidechain, error);

        if (error.isNotEmpty())
            return fail(preset.fileName + ": " + error);

        points.emplace_back(static_cast<float>(hz), measured);
    }

    if (const int status = writeResponsePlot(pngFile, preset.name, points))
        return status;

    report << preset.fileName << ".png\n";

    for (const auto& check : preset.responseChecks)
    {
        juce::String error;
        const float measured = measureToneDb(instance,
                                              static_cast<double>(check.frequencyHz),
                                              sampleRate,
                                              blockSize,
                                              preset.sidechain,
                                              error);

        if (error.isNotEmpty())
            return fail(preset.fileName + ": " + error);

        report << "  " << juce::String(check.frequencyHz, 1) << " Hz -> " << juce::String(measured, 2) << " dB\n";
        logLine("  response " + juce::String(check.frequencyHz, 1) + " Hz = " + juce::String(measured, 2) + " dB");

        if (check.hasMin && measured < check.minDb)
            return fail(preset.fileName + " at " + juce::String(check.frequencyHz, 1)
                        + " Hz is " + juce::String(measured, 2) + " dB, below " + juce::String(check.minDb, 2));

        if (check.hasMax && measured > check.maxDb)
            return fail(preset.fileName + " at " + juce::String(check.frequencyHz, 1)
                        + " Hz is " + juce::String(measured, 2) + " dB, above " + juce::String(check.maxDb, 2));
    }

    return 0;
}

std::unique_ptr<juce::AudioPluginInstance> openAudioUnit(juce::AudioPluginFormatManager& manager,
                                                         const juce::String& componentPath,
                                                         double sampleRate,
                                                         int blockSize,
                                                         juce::String& openedIdentifier)
{
    auto* format = manager.getFormat(0);

    if (format == nullptr)
        return {};

    const auto tryOpen = [&] (const juce::String& identifier) -> std::unique_ptr<juce::AudioPluginInstance>
    {
        juce::OwnedArray<juce::PluginDescription> types;
        format->findAllTypesForFile(types, identifier);

        if (types.isEmpty())
        {
            logLine("No Audio Unit description for " + identifier);
            return {};
        }

        juce::String error;
        auto created = manager.createPluginInstance(*types.getFirst(), sampleRate, blockSize, error);

        if (created == nullptr)
        {
            logLine("Could not open " + identifier + ": " + error);
            return {};
        }

        openedIdentifier = types.getFirst()->fileOrIdentifier;
        logLine("Hosted Audio Unit: " + created->getName() + " via " + openedIdentifier);
        return created;
    };

    if (auto created = tryOpen(auIdentifier))
        return created;

    if (componentPath.isNotEmpty())
    {
        if (auto created = tryOpen(componentPath))
            return created;
    }

    logLine("Scanning installed Audio Units for Lndr/Guac");
    const auto installed = format->searchPathsForPlugins({}, false, false);

    for (const auto& identifier : installed)
    {
        if (! identifier.contains("Lndr") || ! identifier.contains("Guac"))
            continue;

        if (auto created = tryOpen(identifier))
            return created;
    }

    return {};
}

int applyPreviewLayout(juce::AudioPluginInstance& instance, bool)
{
    // The Audio Unit host refuses a disabled bus, so the sidechain stays
    // enabled here. Presets that do not use it leave those channels silent.
    juce::AudioProcessor::BusesLayout layout;
    layout.inputBuses.add(juce::AudioChannelSet::stereo());
    layout.inputBuses.add(juce::AudioChannelSet::stereo());
    layout.outputBuses.add(juce::AudioChannelSet::stereo());

    if (! instance.setBusesLayout(layout))
        return fail("Hosted Audio Unit rejected a stereo layout with a sidechain input");

    return 0;
}

} // namespace

int main(int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    juce::ignoreUnused(juceInitialiser);

    if (argc != 4)
        return fail("Usage: LindirPreview <Lindir EQ.component> <presets.json> <output-directory>");

    const juce::File component(argv[1]);
    const juce::File presetFile(argv[2]);
    const juce::File outputDir(argv[3]);

    if (! component.exists())
        return fail("Audio Unit bundle does not exist: " + component.getFullPathName());

    if (! presetFile.existsAsFile())
        return fail("Preset config does not exist: " + presetFile.getFullPathName());

    PreviewConfig config;

    if (const int configStatus = loadConfig(presetFile, config))
        return configStatus;

    outputDir.createDirectory();
    presetFile.copyFileTo(outputDir.getChildFile("presets.json"));

    const int numSamples = static_cast<int>(std::llround(config.durationSeconds * config.sampleRate));
    juce::AudioBuffer<float> source;
    renderSource(source, config.sampleRate, numSamples);

    if (const int writeStatus = writeWav(outputDir.getChildFile("source.wav"), source, config.sampleRate))
        return writeStatus;

    juce::AudioBuffer<float> sourceOnDisk;

    if (const int readStatus = readWav(outputDir.getChildFile("source.wav"), sourceOnDisk, config.sampleRate))
        return readStatus;

    logLine("Wrote source.wav (" + juce::String(sourceOnDisk.getNumSamples()) + " samples, "
            + juce::String(config.sampleRate, 0) + " Hz, 24-bit stereo)");

    juce::AudioPluginFormatManager manager;
    manager.addFormat(new juce::AudioUnitPluginFormat());

    juce::String openedIdentifier;
    auto instance = openAudioUnit(manager,
                                   component.getFullPathName(),
                                   config.sampleRate,
                                   config.blockSize,
                                   openedIdentifier);

    if (instance == nullptr)
        return fail("Could not host the Audio Unit. It must be installed and registered (auval does this).");

    logLine("Render path: AudioPluginFormatManager + AudioUnitPluginFormat");

    if (const int layoutStatus = applyPreviewLayout(*instance, false))
        return layoutStatus;

    instance->setNonRealtime(true);
    instance->setRateAndBufferSizeDetails(config.sampleRate, config.blockSize);

    juce::String report;
    report << "host: Audio Unit via AudioPluginFormatManager / AudioUnitPluginFormat\n";
    report << "identifier: " << openedIdentifier << "\n";
    report << "plugin: " << instance->getName() << "\n";
    report << "source: source.wav\n";

    for (const auto& preset : config.presets)
    {
        logLine("Rendering " + preset.fileName + ".wav");

        if (const int layoutStatus = applyPreviewLayout(*instance, preset.sidechain.enabled))
            return layoutStatus;

        for (int index = 0; index < lindir::maxBands; ++index)
        {
            PreviewBand cleared;
            cleared.index = index + 1;
            cleared.enabled = false;

            if (const int bandStatus = setBand(*instance, cleared, false))
                return bandStatus;
        }

        for (const auto& band : preset.bands)
        {
            if (const int bandStatus = setBand(*instance, band, true))
                return bandStatus;
        }

        if (const int gainStatus = setOutputGain(*instance, preset.outputGainDb))
            return gainStatus;

        if (const int autoStatus = setAutoGain(*instance, preset.autoGain))
            return autoStatus;

        if (const int modeStatus = setProcessingMode(*instance, preset.processingMode))
            return modeStatus;

        if (const int qualityStatus = setLinearQuality(*instance, preset.linearQuality))
            return qualityStatus;

        if (const int bypassStatus = setBypass(*instance, preset.bypass))
            return bypassStatus;

        // prepareToPlay reads the parameters and snaps smoothers.
        instance->prepareToPlay(config.sampleRate, config.blockSize);

        if (const int responseStatus = renderFrequencyResponse(*instance,
                                                                preset,
                                                                outputDir.getChildFile(preset.fileName + ".png"),
                                                                config.sampleRate,
                                                                config.blockSize,
                                                                report))
            return responseStatus;

        instance->reset();
        instance->prepareToPlay(config.sampleRate, config.blockSize);

        juce::AudioBuffer<float> rendered;
        renderThroughPlugin(*instance, sourceOnDisk, rendered, config.blockSize, preset.sidechain);

        const juce::File renderedFile = outputDir.getChildFile(preset.fileName + ".wav");

        if (const int writeStatus = writeWav(renderedFile, rendered, config.sampleRate))
            return writeStatus;

        juce::AudioBuffer<float> renderedOnDisk;

        if (const int readStatus = readWav(renderedFile, renderedOnDisk, config.sampleRate))
            return readStatus;

        if (const int levelStatus = checkLevel(preset, sourceOnDisk, renderedOnDisk, config.sampleRate, report))
            return levelStatus;

        instance->releaseResources();
    }

    outputDir.getChildFile("render-notes.txt").replaceWithText(report);
    logLine("Audio previews written to " + outputDir.getFullPathName());
    return 0;
}
