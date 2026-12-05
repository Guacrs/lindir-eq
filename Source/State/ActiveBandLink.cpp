// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ActiveBandLink.h"

#include "ParameterIDs.h"

#include <cmath>

namespace lindir
{

namespace
{
constexpr float sameValue = 1.0e-6f;
const char* const bandFields[ActiveBandLink::fieldCount] = { ParameterIDs::frequency, ParameterIDs::gain, ParameterIDs::q };

void write(juce::RangedAudioParameter& parameter, float normalised)
{
    if (std::abs(parameter.getValue() - normalised) <= sameValue)
        return;

    parameter.beginChangeGesture();
    parameter.setValueNotifyingHost(normalised);
    parameter.endChangeGesture();
}
} // namespace

ActiveBandLink::ActiveBandLink(juce::AudioProcessorValueTreeState& stateIn)
    : state(stateIn)
{
    active[0] = state.getParameter(ParameterIDs::activeFrequency);
    active[1] = state.getParameter(ParameterIDs::activeGain);
    active[2] = state.getParameter(ParameterIDs::activeQ);
}

ActiveBandLink::~ActiveBandLink()
{
    stopTimer();
}

void ActiveBandLink::select(int band)
{
    if (band < 0 || band >= maxBands)
        band = -1;

    state.state.setProperty(selectionProperty, band, nullptr);
    sync();
}

int ActiveBandLink::selected() const
{
    const int band = static_cast<int>(state.state.getProperty(selectionProperty, -1));
    return band >= 0 && band < maxBands ? band : -1;
}

juce::RangedAudioParameter* ActiveBandLink::bandField(int band, int field) const
{
    return state.getParameter(ParameterIDs::bandId(band, bandFields[field]));
}

void ActiveBandLink::sync()
{
    const int band = selected();

    if (band < 0)
    {
        linkedBand.store(-1);
        return;
    }

    // The band parameters and the active ones share ranges, so their
    // normalised values can be copied across directly.
    if (band != linkedBand.load())
    {
        linkedBand.store(band);

        for (int field = 0; field < fieldCount; ++field)
        {
            const float value = bandField(band, field)->getValue();
            write(*active[static_cast<size_t>(field)], value);
            lastActive[static_cast<size_t>(field)] = active[static_cast<size_t>(field)]->getValue();
            lastBand[static_cast<size_t>(field)] = value;
        }

        return;
    }

    for (int field = 0; field < fieldCount; ++field)
    {
        const auto slot = static_cast<size_t>(field);
        auto& bandParameter = *bandField(band, field);
        const float activeNow = active[slot]->getValue();
        const float bandNow = bandParameter.getValue();

        if (std::abs(activeNow - lastActive[slot]) > sameValue)
        {
            write(bandParameter, activeNow);
            lastActive[slot] = activeNow;
            lastBand[slot] = bandParameter.getValue();
        }
        else if (std::abs(bandNow - lastBand[slot]) > sameValue)
        {
            write(*active[slot], bandNow);
            lastBand[slot] = bandNow;
            lastActive[slot] = active[slot]->getValue();
        }
    }
}

} // namespace lindir
