// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "ChannelGroups.h"
#include "SignalPath.h"

#include <array>
#include <memory>

namespace lindir
{

// The render path for any main-bus layout up to 7.1.4.
//
// configure() splits the layout into units (left/right style pairs, and
// single speakers) with ChannelGroups, and gives each unit its own
// SignalPath. A band plays in a unit only when its channel route includes
// that unit's group; elsewhere it is simply off, so it passes those channels
// untouched. Mono and stereo are one unit covering the whole buffer and
// are handed straight to that SignalPath, exactly as before.
//
// Every unit runs the same mode, quality, character, and spectral state, so
// the whole bus has one latency.
class MultiPath
{
public:
    static constexpr int maxUnits = maxSurroundChannels;

    // Message thread or prepareToPlay: may allocate.
    void configure(const juce::AudioChannelSet& layout)
    {
        units = unitsFor(layout);
        totalChannels = layout.size();

        for (size_t index = 0; index < units.size(); ++index)
            if (paths[index] == nullptr)
                paths[index] = std::make_unique<SignalPath>();
    }

    int unitCount() const noexcept { return static_cast<int>(units.size()); }
    const ChannelUnit& unit(int index) const noexcept { return units[static_cast<size_t>(index)]; }

    void prepare(double sampleRate, int samplesPerBlock, float outputGainDb, ProcessingMode initialMode)
    {
        if (units.empty())
            configure(juce::AudioChannelSet::stereo());

        forEach([&] (SignalPath& path) { path.prepare(sampleRate, samplesPerBlock, outputGainDb, initialMode); });

        for (int index = 0; index < maxBands; ++index)
            pushBand(index);
    }

    void reset() noexcept { forEach([] (SignalPath& path) { path.reset(); }); }

    void setBandTarget(int index, const BandTarget& target) noexcept
    {
        if (index < 0 || index >= maxBands)
            return;

        targets[static_cast<size_t>(index)] = target;
        pushBand(index);
    }

    void snapBands() noexcept { forEach([] (SignalPath& path) { path.snapBands(); }); }
    void setGainScale(float scale) noexcept { forEach([scale] (SignalPath& path) { path.setGainScale(scale); }); }
    void setProcessingMode(ProcessingMode mode, bool snap) noexcept { forEach([=] (SignalPath& path) { path.setProcessingMode(mode, snap); }); }
    void setLinearQuality(LinearQuality quality, bool snap) noexcept { forEach([=] (SignalPath& path) { path.setLinearQuality(quality, snap); }); }
    void setPhaseInvert(bool inverted) noexcept { forEach([inverted] (SignalPath& path) { path.setPhaseInvert(inverted); }); }
    void snapPhase() noexcept { forEach([] (SignalPath& path) { path.snapPhase(); }); }
    void setOutputGainDecibels(float db) noexcept { forEach([db] (SignalPath& path) { path.setOutputGainDecibels(db); }); }
    void snapOutputGain() noexcept { forEach([] (SignalPath& path) { path.snapOutputGain(); }); }
    void setAutoGainEnabled(bool on) noexcept { forEach([on] (SignalPath& path) { path.setAutoGainEnabled(on); }); }
    void snapAutoGain() noexcept { forEach([] (SignalPath& path) { path.snapAutoGain(); }); }
    void setCharacter(Character character) noexcept { forEach([character] (SignalPath& path) { path.setCharacter(character); }); }
    void silenceDynamicMeter() noexcept { forEach([] (SignalPath& path) { path.silenceDynamicMeter(); }); }

    int latencySamples() const noexcept { return units.empty() || paths[0] == nullptr ? 0 : paths[0]->latencySamples(); }
    float autoGainDecibels() const noexcept { return units.empty() || paths[0] == nullptr ? 0.0f : paths[0]->autoGainDecibels(); }

    // The strongest dynamic gain any unit applies to this band.
    float dynamicGainDb(int index) const noexcept
    {
        float strongest = 0.0f;

        for (size_t unit = 0; unit < units.size(); ++unit)
        {
            const float db = paths[unit]->dynamicGainDb(index);

            if (std::abs(db) > std::abs(strongest))
                strongest = db;
        }

        return strongest;
    }

    void process(juce::AudioBuffer<float>& buffer, const juce::AudioBuffer<float>* sidechain = nullptr) noexcept
    {
        run(buffer, [sidechain] (SignalPath& path, juce::AudioBuffer<float>& view) { path.process(view, sidechain); });
    }

    void processBypassed(juce::AudioBuffer<float>& buffer) noexcept
    {
        run(buffer, [] (SignalPath& path, juce::AudioBuffer<float>& view) { path.processBypassed(view); });
    }

private:
    template <typename Function>
    void forEach(Function&& function) noexcept
    {
        for (size_t index = 0; index < units.size(); ++index)
            if (paths[index] != nullptr)
                function(*paths[index]);
    }

    // Does this band play in that unit? Mono and stereo are a single front
    // unit, so routes that name other speakers leave it off there.
    bool playsIn(const BandTarget& target, size_t unit) const noexcept
    {
        const auto route = static_cast<ChannelRoute>(juce::jlimit(0, channelRouteCount - 1, target.channelRoute));
        return target.enabled && routeIncludes(route, units.size() == 1 ? ChannelGroup::front : units[unit].group);
    }

    void pushBand(int index) noexcept
    {
        const auto& target = targets[static_cast<size_t>(index)];

        for (size_t unit = 0; unit < units.size(); ++unit)
        {
            if (paths[unit] == nullptr)
                continue;

            BandTarget routed = target;
            routed.enabled = playsIn(target, unit);
            paths[unit]->setBandTarget(index, routed);
        }

        // One latency for the whole bus: if a spectral band plays anywhere,
        // every unit keeps the spectral stage running.
        bool anySpectral = false;

        for (const auto& band : targets)
        {
            if (! (band.dynamic.enabled && band.dynamic.spectral && dynamicShape(band.type)))
                continue;

            for (size_t unit = 0; unit < units.size() && ! anySpectral; ++unit)
                anySpectral = playsIn(band, unit);
        }

        forEach([anySpectral] (SignalPath& path) { path.setSpectralForced(anySpectral); });
    }

    template <typename Function>
    void run(juce::AudioBuffer<float>& buffer, Function&& function) noexcept
    {
        if (units.empty() || paths[0] == nullptr)
            return;

        const int channels = buffer.getNumChannels();

        // Mono and stereo: the one path sees the buffer as it always did.
        if (units.size() == 1)
        {
            function(*paths[0], buffer);
            return;
        }

        for (size_t index = 0; index < units.size(); ++index)
        {
            const auto& unit = units[index];

            if (unit.channels[0] >= channels || (unit.count > 1 && unit.channels[1] >= channels))
                continue;

            float* pointers[2] = { buffer.getWritePointer(unit.channels[0]),
                                   buffer.getWritePointer(unit.count > 1 ? unit.channels[1] : unit.channels[0]) };
            juce::AudioBuffer<float> view(pointers, unit.count, buffer.getNumSamples());
            function(*paths[index], view);
        }
    }

    std::vector<ChannelUnit> units;
    std::array<std::unique_ptr<SignalPath>, maxUnits> paths;
    std::array<BandTarget, maxBands> targets {};
    int totalChannels = 2;
};

} // namespace lindir
