// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#include "PluginProcessor.h"
#include "UI/BandEdit.h"
#include "UI/PluginEditor.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <set>

namespace
{

constexpr double rate = 48000.0;
constexpr double pi = 3.14159265358979323846;
namespace ids = lindir::ParameterIDs;
using Set = juce::AudioChannelSet;

bool prepareLayout(lindir::LindirEQAudioProcessor& processor, const Set& layout, int block = 256)
{
    juce::AudioProcessor::BusesLayout buses;
    buses.inputBuses.add(layout);
    buses.inputBuses.add(Set::disabled());
    buses.outputBuses.add(layout);

    if (! processor.setBusesLayout(buses))
        return false;

    processor.setRateAndBufferSizeDetails(rate, block);
    processor.prepareToPlay(rate, block);
    return true;
}

void setPlain(lindir::LindirEQAudioProcessor& processor, const juce::String& id, float value)
{
    auto* p = processor.getState().apvts.getParameter(id);
    REQUIRE(p != nullptr);
    p->setValueNotifyingHost(p->convertTo0to1(value));
}

void bell(lindir::LindirEQAudioProcessor& processor, int band, float hz, float db, lindir::ChannelRoute route)
{
    lindir::applyDraft(processor.getState(), band, lindir::draftAt(hz, db));
    setPlain(processor, ids::bandId(band, ids::type), static_cast<float>(lindir::EqType::bell));
    setPlain(processor, ids::bandId(band, ids::frequency), hz);
    setPlain(processor, ids::bandId(band, ids::gain), db);
    setPlain(processor, ids::bandId(band, ids::channels), static_cast<float>(route));
}

// Plays the same 1 kHz sine into every channel; returns each channel's level
// in dB over the last half of the render, relative to the input.
std::vector<double> channelGains(lindir::LindirEQAudioProcessor& processor, int channels, double hz = 1000.0, int total = 16384)
{
    juce::MidiBuffer midi;
    std::vector<double> sumIn(static_cast<size_t>(channels), 0.0);
    std::vector<double> sumOut(static_cast<size_t>(channels), 0.0);
    long n = 0;

    for (int done = 0; done < total; done += 256)
    {
        juce::AudioBuffer<float> buffer(channels, 256);

        for (int i = 0; i < 256; ++i, ++n)
        {
            const float x = 0.25f * static_cast<float>(std::sin(2.0 * pi * hz * static_cast<double>(n) / rate));

            for (int c = 0; c < channels; ++c)
                buffer.setSample(c, i, x);

            if (done >= total / 2)
                for (int c = 0; c < channels; ++c)
                    sumIn[static_cast<size_t>(c)] += static_cast<double>(x) * x;
        }

        processor.processBlock(buffer, midi);

        if (done >= total / 2)
            for (int c = 0; c < channels; ++c)
                for (int i = 0; i < 256; ++i)
                    sumOut[static_cast<size_t>(c)] += static_cast<double>(buffer.getSample(c, i)) * buffer.getSample(c, i);
    }

    std::vector<double> gains;

    for (int c = 0; c < channels; ++c)
        gains.push_back(10.0 * std::log10(sumOut[static_cast<size_t>(c)] / sumIn[static_cast<size_t>(c)]));

    return gains;
}

} // namespace

TEST_CASE("Surround layouts up to 7.1.4 are accepted, others are not")
{
    lindir::LindirEQAudioProcessor processor;

    for (const auto& layout : { Set::mono(), Set::stereo(), Set::createLCR(), Set::create5point1(), Set::create7point1(),
                                Set::create7point1point2(), Set::create7point1point4(), Set::discreteChannels(12) })
    {
        INFO(layout.getDescription());
        CHECK(prepareLayout(processor, layout));
    }

    // More than 12 channels, or a different input and output, is refused.
    CHECK_FALSE(prepareLayout(processor, Set::discreteChannels(16)));

    juce::AudioProcessor::BusesLayout mismatched;
    mismatched.inputBuses.add(Set::stereo());
    mismatched.outputBuses.add(Set::create5point1());
    CHECK_FALSE(processor.checkBusesLayoutSupported(mismatched));
}

TEST_CASE("7.1.4 splits into pairs and single speakers, each channel once")
{
    const auto units = lindir::unitsFor(Set::create7point1point4());
    std::multiset<int> seen;
    std::map<lindir::ChannelGroup, int> groups;

    for (const auto& unit : units)
    {
        for (int k = 0; k < unit.count; ++k)
            seen.insert(unit.channels[k]);

        groups[unit.group] += unit.count;
    }

    CHECK(seen.size() == 12);

    for (int c = 0; c < 12; ++c)
        CHECK(seen.count(c) == 1);

    CHECK(groups[lindir::ChannelGroup::front] == 2);
    CHECK(groups[lindir::ChannelGroup::centre] == 1);
    CHECK(groups[lindir::ChannelGroup::lfe] == 1);
    CHECK(groups[lindir::ChannelGroup::surround] == 2);
    CHECK(groups[lindir::ChannelGroup::rear] == 2);
    CHECK(groups[lindir::ChannelGroup::height] == 4);

    // Stereo stays one unit.
    CHECK(lindir::unitsFor(Set::stereo()).size() == 1);
}

TEST_CASE("A band routed to the centre plays only on the centre")
{
    lindir::LindirEQAudioProcessor processor;
    const auto layout = Set::create7point1point4();
    REQUIRE(prepareLayout(processor, layout));
    bell(processor, 0, 1000.0f, 6.0f, lindir::ChannelRoute::centre);

    const auto gains = channelGains(processor, layout.size());
    const int centre = layout.getChannelIndexForType(Set::centre);

    for (int c = 0; c < layout.size(); ++c)
    {
        INFO("channel " << c << " " << Set::getAbbreviatedChannelTypeName(layout.getTypeOfChannel(c)) << " " << gains[static_cast<size_t>(c)]);

        if (c == centre)
            CHECK(gains[static_cast<size_t>(c)] == Catch::Approx(6.0).margin(0.2));
        else
            CHECK(std::abs(gains[static_cast<size_t>(c)]) < 1.0e-4);
    }
}

TEST_CASE("Routes reach the speakers they name")
{
    lindir::LindirEQAudioProcessor processor;
    const auto layout = Set::create7point1point4();
    REQUIRE(prepareLayout(processor, layout));
    bell(processor, 0, 1000.0f, -6.0f, lindir::ChannelRoute::allButLfe);
    bell(processor, 1, 1000.0f, 4.0f, lindir::ChannelRoute::height);

    const auto gains = channelGains(processor, layout.size());

    for (int c = 0; c < layout.size(); ++c)
    {
        const auto type = layout.getTypeOfChannel(c);
        const bool lfe = type == Set::LFE;
        const bool height = lindir::groupFor(type) == lindir::ChannelGroup::height;
        const double expected = lfe ? 0.0 : (height ? -2.0 : -6.0);
        INFO("channel " << Set::getAbbreviatedChannelTypeName(type) << " " << gains[static_cast<size_t>(c)]);
        CHECK(gains[static_cast<size_t>(c)] == Catch::Approx(expected).margin(0.25));
    }
}

TEST_CASE("On stereo, a band routed to speakers it does not have stays off")
{
    lindir::LindirEQAudioProcessor processor;
    REQUIRE(prepareLayout(processor, Set::stereo()));
    bell(processor, 0, 1000.0f, 6.0f, lindir::ChannelRoute::centre);
    auto gains = channelGains(processor, 2);
    CHECK(std::abs(gains[0]) < 1.0e-4);

    setPlain(processor, ids::bandId(0, ids::channels), static_cast<float>(lindir::ChannelRoute::front));
    gains = channelGains(processor, 2);
    CHECK(gains[0] == Catch::Approx(6.0).margin(0.2));
}

TEST_CASE("A spectral band on one group keeps every channel in time")
{
    lindir::LindirEQAudioProcessor processor;
    const auto layout = Set::create5point1();
    REQUIRE(prepareLayout(processor, layout));
    bell(processor, 0, 1000.0f, 0.0f, lindir::ChannelRoute::centre);
    setPlain(processor, ids::bandId(0, ids::dynamics), 1.0f);
    setPlain(processor, ids::bandId(0, ids::spectral), 1.0f);

    // An impulse on every channel arrives at the reported latency everywhere.
    juce::MidiBuffer midi;
    std::vector<int> arrival(static_cast<size_t>(layout.size()), -1);
    int latency = -1;

    for (int block = 0; block < 12; ++block)
    {
        juce::AudioBuffer<float> buffer(layout.size(), 256);
        buffer.clear();

        if (block == 0)
            for (int c = 0; c < layout.size(); ++c)
                buffer.setSample(c, 0, 1.0f);

        processor.processBlock(buffer, midi);
        latency = processor.getLatencySamples();

        for (int c = 0; c < layout.size(); ++c)
            for (int i = 0; i < 256; ++i)
                if (arrival[static_cast<size_t>(c)] < 0 && std::abs(buffer.getSample(c, i)) > 0.5f)
                    arrival[static_cast<size_t>(c)] = block * 256 + i;
    }

    REQUIRE(latency == 1024);

    for (int c = 0; c < layout.size(); ++c)
        CHECK(arrival[static_cast<size_t>(c)] == latency);
}

TEST_CASE("Routing defaults to All and a session without it opens that way")
{
    lindir::LindirEQAudioProcessor original;
    CHECK(original.getState().bandTarget(0).channelRoute == static_cast<int>(lindir::ChannelRoute::all));
    auto legacy = original.getState().copyState();

    for (int band = 0; band < lindir::maxBands; ++band)
        legacy.removeChild(legacy.getChildWithProperty("id", ids::bandId(band, ids::channels)), nullptr);

    lindir::LindirEQAudioProcessor opened;
    setPlain(opened, ids::bandId(4, ids::channels), static_cast<float>(lindir::ChannelRoute::lfe));
    opened.getState().replaceState(legacy);
    CHECK(opened.getState().bandTarget(4).channelRoute == static_cast<int>(lindir::ChannelRoute::all));
}

TEST_CASE("The band panel offers routing only on a surround bus")
{
    lindir::LindirEQAudioProcessor stereo;
    REQUIRE(prepareLayout(stereo, Set::stereo()));
    lindir::applyDraft(stereo.getState(), 0, lindir::draftAt(500.0f, 3.0f));

    lindir::LindirEQAudioProcessor surround;
    REQUIRE(prepareLayout(surround, Set::create7point1()));
    lindir::applyDraft(surround.getState(), 0, lindir::draftAt(500.0f, 3.0f));

    auto routeShown = [] (lindir::LindirEQAudioProcessor& processor) {
        lindir::PluginEditor editor(processor);
        editor.selectBand(0);
        std::vector<juce::Component*> stack { &editor };

        while (! stack.empty())
        {
            auto* component = stack.back();
            stack.pop_back();

            if (auto* box = dynamic_cast<juce::ComboBox*>(component))
                if (box->getNumItems() == lindir::channelRouteCount && box->getItemText(0) == "All")
                    return box->isVisible();

            for (auto* child : component->getChildren())
                stack.push_back(child);
        }

        return false;
    };

    CHECK_FALSE(routeShown(stereo));
    CHECK(routeShown(surround));
}
