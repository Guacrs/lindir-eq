// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "DSP/EqDesign.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <mutex>
#include <vector>

namespace lindir
{

// Every Lindir EQ instance in this process. Logic loads Audio Unit v2
// plug-ins into one process, so instances find each other here without any
// shared memory.
//
// Each instance publishes a small picture of itself a few times a second:
// its track name and colour from the host, its bands, and its latest
// spectrum after the EQ (while its own editor or analyzer is capturing).
// Another instance's editor reads those pictures to overlay that curve and
// to borrow that spectrum as an EQ match reference.
//
// All access goes through one mutex; nothing here runs on the audio thread.
class InstanceRegistry
{
public:
    static constexpr int spectrumBins = 320;

    struct Picture
    {
        int id = 0;
        juce::String name;
        juce::Colour colour;
        std::array<BandTarget, maxBands> bands {};
        float gainScale = 1.0f;
        std::array<float, spectrumBins> spectrumDb {};
        bool hasSpectrum = false;
        double sampleRate = 48000.0;
    };

    // Returns this instance's id (never 0).
    int add();
    void remove(int id);
    void publish(const Picture& picture);

    // Everyone but `self`, in the order they were added.
    std::vector<Picture> others(int self) const;
    bool find(int id, Picture& out) const;
    int count() const;

private:
    mutable std::mutex lock;
    std::vector<Picture> pictures;
    int nextId = 1;
};

// The process-wide registry.
InstanceRegistry& instanceRegistry();

} // namespace lindir
