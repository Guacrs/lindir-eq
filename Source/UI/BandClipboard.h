// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "BandEdit.h"

namespace lindir
{

// One line per band: type frequency gain q slope enabled. The first line is the header.
inline juce::String bandsToClipboard(const PluginState& state, const int* indices, int count)
{
    juce::String text = "LINDIR-BANDS 1\n";

    for (int item = 0; item < count; ++item)
    {
        const int index = indices[item];

        if (index < 0 || index >= maxBands)
            continue;

        const BandTarget band = state.bandTarget(index);
        text << eqTypeNames[static_cast<int>(band.type)] << " "
             << juce::String(band.frequencyHz, 4) << " "
             << juce::String(band.gainDb, 4) << " "
             << juce::String(band.q, 4) << " "
             << juce::String(slopeDbForIndex(band.slopeIndex)) << " "
             << (band.enabled ? "1" : "0") << " "
             << stereoPlacementNames[static_cast<int>(band.placement)] << "\n";
    }

    return text;
}

// Pastes into the first empty slots and leaves bands that are already in use.
inline int pasteBandsFromClipboard(PluginState& state, const juce::String& text)
{
    juce::StringArray lines;
    lines.addLines(text);

    if (lines.isEmpty() || ! lines[0].trim().startsWith("LINDIR-BANDS"))
        return 0;

    int pasted = 0;

    for (int lineIndex = 1; lineIndex < lines.size(); ++lineIndex)
    {
        const auto line = lines[lineIndex].trim();

        if (line.isEmpty())
            continue;

        juce::StringArray parts;
        parts.addTokens(line, " ", "");

        if (parts.size() < 6)
            continue;

        const int slot = firstEmptyBand(state);

        if (slot < 0)
            break;

        BandDraft draft;
        draft.type = static_cast<EqType>(eqTypeIndex(parts[0]));
        draft.frequencyHz = parts[1].getFloatValue();
        draft.gainDb = parts[2].getFloatValue();
        draft.q = parts[3].getFloatValue();
        draft.slopeDb = parts[4].getIntValue();
        draft.enabled = parts[5].getIntValue() != 0;

        if (parts.size() >= 7)
            draft.placement = static_cast<StereoPlacement>(stereoPlacementIndex(parts[6]));

        applyDraft(state, slot, draft);
        ++pasted;
    }

    return pasted;
}

} // namespace lindir
