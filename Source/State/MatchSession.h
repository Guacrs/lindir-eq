// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "DSP/EqMatch.h"
#include "ParameterHistory.h"
#include "PluginState.h"

namespace lindir
{

// The state behind EQ match, on the message thread.
//
// While listening, the editor hands over each analyzer frame: this track's
// input, and the sidechain when it is connected. Both are averaged over the
// whole listen. The reference is either that sidechain average or a stored
// snapshot. A snapshot is kept in the session tree under <MatchReference>,
// and can be saved to and loaded from a .lindirref file in the References
// folder beside the presets, which is how one instance's spectrum reaches
// another track.
//
// apply() turns the difference into ordinary bands in empty slots, as one
// undo step, so the result stays editable.
class MatchSession
{
public:
    enum class Source
    {
        sidechain = 0,
        snapshot = 1
    };

    static inline const juce::Identifier treeType { "MatchReference" };
    static inline const juce::String fileExtension { ".lindirref" };

    MatchSession(PluginState& state, ParameterHistory& history, juce::File referenceFolder = defaultFolder());

    static juce::File defaultFolder();
    void setFolder(const juce::File& folder) { references = folder; }
    const juce::File& folder() const noexcept { return references; }

    // The frequency of each analyzer bin. Clears both averages when it changes.
    void setGrid(const std::vector<float>& hz);
    const std::vector<float>& grid() const noexcept { return hz; }

    void setListening(bool shouldListen) noexcept { listening = shouldListen; }
    bool isListening() const noexcept { return listening; }

    // One analyzer frame of each signal, in dB on the grid. sidechainDb is
    // null when no sidechain frame came with it. Ignored unless listening.
    void addFrames(const float* currentDb, const float* sidechainDb);
    void clear();

    int currentFrames() const noexcept { return current.frames(); }
    int sidechainFrames() const noexcept { return sidechain.frames(); }

    void setSource(Source newSource) noexcept { source = newSource; }
    Source getSource() const noexcept { return source; }

    void setAmount(float newAmount) noexcept { amount = juce::jlimit(0.0f, 1.0f, newAmount); }
    float getAmount() const noexcept { return amount; }
    void setBandCount(int count) noexcept { bandCount = juce::jlimit(1, eqmatch::maximumBandCount, count); }
    int getBandCount() const noexcept { return bandCount; }

    std::vector<float> currentDb() const { return current.decibels(); }
    std::vector<float> referenceDb() const;
    bool hasCurrent() const noexcept { return current.frames() > 0; }
    bool hasReference() const;

    // Snapshot handling.
    bool hasSnapshot() const;
    std::vector<float> snapshot() const;
    void setSnapshot(const std::vector<float>& db);
    bool storeSidechainAsSnapshot();
    bool storeCurrentAsSnapshot();

    juce::StringArray savedNames() const;
    bool saveSnapshot(const juce::String& name) const;
    bool loadSnapshot(const juce::String& name);

    // The curve that apply() fits: empty while either side is missing.
    std::vector<float> target() const;

    // Writes the fitted bands into empty band slots. Returns the indices
    // written, or an empty list when there is nothing to match or no room.
    std::vector<int> apply(double sampleRate);

private:
    juce::File fileFor(const juce::String& name) const;

    PluginState& state;
    ParameterHistory& history;
    juce::File references;
    std::vector<float> hz;
    eqmatch::Average current;
    eqmatch::Average sidechain;
    Source source = Source::sidechain;
    float amount = 1.0f;
    int bandCount = eqmatch::defaultBandCount;
    bool listening = false;
};

} // namespace lindir
