// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "DSP/LevelMeter.h"
#include "DSP/SignalPath.h"
#include "DSP/SpectrumTap.h"
#include "State/ActiveBandLink.h"
#include "State/CompareSlots.h"
#include "State/InstanceRegistry.h"
#include "State/MatchSession.h"
#include "State/ParameterHistory.h"
#include "State/PresetLibrary.h"
#include "State/PluginState.h"

#include <juce_audio_processors/juce_audio_processors.h>

namespace lindir
{

class LindirEQAudioProcessor : public juce::AudioProcessor
{
public:
    LindirEQAudioProcessor();
    ~LindirEQAudioProcessor() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    using juce::AudioProcessor::processBlock;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void reset() override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override;

    const juce::String getName() const override;
    bool acceptsMidi() const override;
    bool producesMidi() const override;
    bool isMidiEffect() const override;
    double getTailLengthSeconds() const override;

    int getNumPrograms() override;
    int getCurrentProgram() override;
    void setCurrentProgram(int index) override;
    const juce::String getProgramName(int index) override;
    void changeProgramName(int index, const juce::String& newName) override;

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    juce::AudioProcessorParameter* getBypassParameter() const override;

    // Logic passes the track name and colour here.
    void updateTrackProperties(const TrackProperties& properties) override;

    // This instance in the process-wide registry, and a fresh picture of it
    // there. publishPicture() also runs from a 5 Hz timer.
    int getInstanceId() const noexcept { return instanceId; }
    void publishPicture();
    juce::String getTrackName() const;

    bool isSidechainConnected() const noexcept;

    // Current dynamic gain for one band, in dB. Lock-free; safe on the message thread.
    float getDynamicGainDb(int index) const noexcept { return signalPath.dynamicGainDb(index); }

    PluginState& getState() noexcept { return state; }
    const PluginState& getState() const noexcept { return state; }
    SpectrumTap& getSpectrum() noexcept { return spectrum; }
    const SpectrumTap& getSpectrum() const noexcept { return spectrum; }

    ParameterHistory& getHistory() noexcept { return history; }
    CompareSlots& getCompare() noexcept { return compare; }
    PresetLibrary& getPresets() noexcept { return presets; }
    ActiveBandLink& getActiveBand() noexcept { return activeBand; }
    MatchSession& getMatch() noexcept { return match; }
    void setPresetFolder(const juce::File& folder) { presets = PresetLibrary(folder); }

    // Message thread. Loading a preset or the default is one undo step. The
    // name is kept in the session so the editor can show it.
    bool loadPreset(const juce::String& name);
    bool savePreset(const juce::String& name);
    void loadDefaultState();
    juce::String getPresetName() const;

    // Transport state from the last processed block. Undo uses it to tell
    // playback automation apart from edits.
    bool isHostPlaying() const noexcept { return hostPlaying.load(std::memory_order_relaxed); }

    LevelMeter::Reading getOutputMeter() const noexcept { return meter.read(); }
    void resetOutputPeakHold() noexcept { meter.requestPeakReset(); }
    float getAutoGainDecibels() const noexcept { return signalPath.autoGainDecibels(); }

private:
    void syncOutputGain(bool snap) noexcept;
    void syncBands(bool snap) noexcept;

    struct PublishTimer : juce::Timer
    {
        std::function<void()> tick;
        void timerCallback() override
        {
            if (tick)
                tick();
        }
    };

    PluginState state;
    ParameterHistory history;
    CompareSlots compare;
    PresetLibrary presets;
    ActiveBandLink activeBand;
    MatchSession match;
    int instanceId = 0;
    juce::String trackName;
    juce::Colour trackColour;
    mutable juce::SpinLock trackLock;
    PublishTimer publisher;
    std::atomic<bool> hostPlaying { false };
    SignalPath signalPath;
    SpectrumTap spectrum;
    LevelMeter meter;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(LindirEQAudioProcessor)
};

} // namespace lindir
