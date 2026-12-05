// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

#include <algorithm>
#include <initializer_list>
#include <vector>

namespace lindir
{

// Where a band plays on a surround bus.
enum class ChannelRoute
{
    all = 0,
    front,
    centre,
    lfe,
    surround,
    rear,
    height,
    allButLfe,
    count
};

inline constexpr int channelRouteCount = static_cast<int>(ChannelRoute::count);
inline constexpr const char* channelRouteNames[] = {
    "All", "Front L/R", "Centre", "LFE", "Surround", "Rear", "Height", "All but LFE"
};

// The group a processing unit belongs to. `other` is any speaker outside
// the named groups; only All and All but LFE reach it.
enum class ChannelGroup
{
    front,
    centre,
    lfe,
    surround,
    rear,
    height,
    other
};

inline bool routeIncludes(ChannelRoute route, ChannelGroup group) noexcept
{
    switch (route)
    {
        case ChannelRoute::all: return true;
        case ChannelRoute::allButLfe: return group != ChannelGroup::lfe;
        case ChannelRoute::front: return group == ChannelGroup::front;
        case ChannelRoute::centre: return group == ChannelGroup::centre;
        case ChannelRoute::lfe: return group == ChannelGroup::lfe;
        case ChannelRoute::surround: return group == ChannelGroup::surround;
        case ChannelRoute::rear: return group == ChannelGroup::rear;
        case ChannelRoute::height: return group == ChannelGroup::height;
        case ChannelRoute::count: break;
    }

    return false;
}

// One or two channels processed together. A pair keeps left/right and
// mid/side placement meaningful.
struct ChannelUnit
{
    int channels[2] { 0, 0 };
    int count = 1;
    ChannelGroup group = ChannelGroup::front;
};

inline constexpr int maxSurroundChannels = 12;

// The surround layouts the plug-in accepts on its main bus, up to 7.1.4.
inline std::vector<juce::AudioChannelSet> namedSurroundLayouts()
{
    using Set = juce::AudioChannelSet;
    return { Set::createLCR(), Set::createLRS(), Set::createLCRS(), Set::quadraphonic(), Set::create5point0(),
             Set::create5point1(), Set::create6point0(), Set::create6point1(), Set::create7point0(), Set::create7point1(),
             Set::create5point0point2(), Set::create5point1point2(), Set::create5point0point4(), Set::create5point1point4(),
             Set::create7point0point2(), Set::create7point1point2(), Set::create7point0point4(), Set::create7point1point4() };
}

// A discrete layout is read as the usual speaker order for its size.
inline juce::AudioChannelSet namedForCount(int channels)
{
    using Set = juce::AudioChannelSet;

    switch (channels)
    {
        case 1: return Set::mono();
        case 2: return Set::stereo();
        case 3: return Set::createLCR();
        case 4: return Set::quadraphonic();
        case 5: return Set::create5point0();
        case 6: return Set::create5point1();
        case 7: return Set::create7point0();
        case 8: return Set::create7point1();
        case 10: return Set::create7point1point2();
        case 12: return Set::create7point1point4();
        default: return Set::discreteChannels(channels);
    }
}

inline bool isSupportedMainLayout(const juce::AudioChannelSet& set)
{
    const int channels = set.size();

    if (channels < 1 || channels > maxSurroundChannels)
        return false;

    if (set == juce::AudioChannelSet::mono() || set == juce::AudioChannelSet::stereo())
        return true;

    if (set == juce::AudioChannelSet::discreteChannels(channels))
        return true;

    for (const auto& named : namedSurroundLayouts())
        if (set == named)
            return true;

    return false;
}

inline ChannelGroup groupFor(juce::AudioChannelSet::ChannelType type) noexcept
{
    using T = juce::AudioChannelSet;
    auto in = [type] (std::initializer_list<T::ChannelType> list) {
        return std::find(list.begin(), list.end(), type) != list.end();
    };

    if (in({ T::left, T::right, T::wideLeft, T::wideRight, T::leftCentre, T::rightCentre }))
        return ChannelGroup::front;

    if (in({ T::centre }))
        return ChannelGroup::centre;

    if (in({ T::LFE, T::LFE2 }))
        return ChannelGroup::lfe;

    if (in({ T::leftSurround, T::rightSurround, T::leftSurroundSide, T::rightSurroundSide }))
        return ChannelGroup::surround;

    if (in({ T::leftSurroundRear, T::rightSurroundRear, T::centreSurround }))
        return ChannelGroup::rear;

    if (in({ T::topFrontLeft, T::topFrontRight, T::topFrontCentre, T::topMiddle, T::topRearLeft,
             T::topRearRight, T::topRearCentre, T::topSideLeft, T::topSideRight }))
        return ChannelGroup::height;

    return ChannelGroup::other;
}

// Splits a layout into units: left/right style pairs stay together, every
// other speaker is its own unit. Mono and stereo are one unit.
inline std::vector<ChannelUnit> unitsFor(const juce::AudioChannelSet& layout)
{
    std::vector<ChannelUnit> units;
    const int channels = layout.size();

    if (channels <= 2)
    {
        ChannelUnit unit;
        unit.count = std::max(1, channels);
        unit.channels[0] = 0;
        unit.channels[1] = channels > 1 ? 1 : 0;
        units.push_back(unit);
        return units;
    }

    const auto named = layout == juce::AudioChannelSet::discreteChannels(channels) ? namedForCount(channels) : layout;
    const bool usable = named.size() == channels;

    using T = juce::AudioChannelSet;
    const std::pair<T::ChannelType, T::ChannelType> pairs[] = {
        { T::left, T::right }, { T::wideLeft, T::wideRight }, { T::leftSurround, T::rightSurround },
        { T::leftSurroundSide, T::rightSurroundSide }, { T::leftSurroundRear, T::rightSurroundRear },
        { T::topFrontLeft, T::topFrontRight }, { T::topRearLeft, T::topRearRight }, { T::topSideLeft, T::topSideRight }
    };

    std::vector<bool> used(static_cast<size_t>(channels), false);

    if (usable)
    {
        for (const auto& pair : pairs)
        {
            const int a = named.getChannelIndexForType(pair.first);
            const int b = named.getChannelIndexForType(pair.second);

            if (a < 0 || b < 0)
                continue;

            ChannelUnit unit;
            unit.channels[0] = a;
            unit.channels[1] = b;
            unit.count = 2;
            unit.group = groupFor(pair.first);
            units.push_back(unit);
            used[static_cast<size_t>(a)] = true;
            used[static_cast<size_t>(b)] = true;
        }
    }

    for (int channel = 0; channel < channels; ++channel)
    {
        if (used[static_cast<size_t>(channel)])
            continue;

        ChannelUnit unit;
        unit.channels[0] = channel;
        unit.channels[1] = channel;
        unit.count = 1;
        unit.group = usable ? groupFor(named.getTypeOfChannel(channel)) : ChannelGroup::other;
        units.push_back(unit);
    }

    return units;
}

} // namespace lindir
