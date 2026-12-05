// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "ParameterHistory.h"
#include "PluginState.h"
#include "UI/GraphGeometry.h"

#include <algorithm>
#include <vector>

namespace lindir
{

// Writes generated bands (from EQ match or a sketch) into empty band slots
// as one undo step. Bands the user placed are never touched. Returns the
// slots written; there may be fewer than asked for when the bank is full.
inline std::vector<int> writeBandsIntoEmptySlots(PluginState& state, ParameterHistory& history, const std::vector<BandTarget>& bands)
{
    std::vector<int> written;

    if (bands.empty())
        return written;

    auto write = [&state] (int band, const char* field, float plain) {
        if (auto* parameter = state.apvts.getParameter(ParameterIDs::bandId(band, field)))
        {
            parameter->beginChangeGesture();
            parameter->setValueNotifyingHost(parameter->convertTo0to1(plain));
            parameter->endChangeGesture();
        }
    };

    history.commitNow();

    for (const auto& band : bands)
    {
        int slot = -1;

        for (int index = 0; index < maxBands; ++index)
        {
            if (! bandIsPlaced(state.bandTarget(index)) && std::find(written.begin(), written.end(), index) == written.end())
            {
                slot = index;
                break;
            }
        }

        if (slot < 0)
            break;

        write(slot, ParameterIDs::type, static_cast<float>(band.type));
        write(slot, ParameterIDs::frequency, band.frequencyHz);
        write(slot, ParameterIDs::gain, band.gainDb);
        write(slot, ParameterIDs::q, band.q);
        write(slot, ParameterIDs::slope, static_cast<float>(band.slopeIndex));
        write(slot, ParameterIDs::stereo, static_cast<float>(StereoPlacement::stereo));
        write(slot, ParameterIDs::dynamics, 0.0f);
        write(slot, ParameterIDs::spectral, 0.0f);
        write(slot, ParameterIDs::enabled, 1.0f);
        written.push_back(slot);
    }

    history.commitNow();
    return written;
}

} // namespace lindir
