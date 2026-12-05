// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "StateSnapshot.h"

namespace lindir
{

// User presets: one XML file per preset in a folder of the user's own.
//
//   <LindirPreset formatVersion="1" name="...">
//     <Snapshot> <V id="b01.gain" value="3.0"/> ... </Snapshot>
//   </LindirPreset>
//
// The extension is .lindirpreset. The default folder is
// ~/Library/Audio/Presets/Guacrs/Lindir EQ, where macOS keeps Audio Unit
// presets. Tests pass their own folder. Message thread only.
class PresetLibrary
{
public:
    static inline const juce::String extension { ".lindirpreset" };
    static inline const juce::Identifier rootType { "LindirPreset" };
    static constexpr int formatVersion = 1;

    explicit PresetLibrary(juce::File folder = defaultFolder());

    static juce::File defaultFolder();
    const juce::File& folder() const noexcept { return root; }

    // Preset names, sorted without regard to case.
    juce::StringArray names() const;

    // Writes the snapshot as the named preset, replacing one with that name.
    // Returns false for an empty name or when the file cannot be written.
    bool save(const juce::String& name, const juce::ValueTree& snapshot);

    // The snapshot stored under that name, or an invalid tree.
    juce::ValueTree load(const juce::String& name) const;

    bool remove(const juce::String& name);
    bool exists(const juce::String& name) const;

    // Filesystem-safe version of a name. Names are kept inside the file, so
    // the original spelling shows in the menu.
    static juce::String fileNameFor(const juce::String& name);

    static juce::ValueTree read(const juce::File& file);

private:
    juce::File fileFor(const juce::String& name) const;

    juce::File root;
};

} // namespace lindir
