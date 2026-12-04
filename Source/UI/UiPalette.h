// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <juce_graphics/juce_graphics.h>

namespace lindir
{
namespace palette
{
inline const juce::Colour canvas { 0xff100e0c };
inline const juce::Colour plot { 0xff171410 };
inline const juce::Colour card { 0xff241f1b };
inline const juce::Colour grid { 0xff3c342c };
inline const juce::Colour gridStrong { 0xff5c5146 };
inline const juce::Colour ivory { 0xfff4eee4 };
inline const juce::Colour muted { 0xffa59886 };
inline const juce::Colour copper { 0xffe09a55 };
inline const juce::Colour solo { 0xfff0d48a };
inline const juce::Colour preTrace { 0xff8d907c };
inline const juce::Colour sidechainTrace { 0xff6cb6ff };
inline const juce::Colour danger { 0xffc46a5a };

inline juce::Colour band(int index) noexcept
{
    static const juce::Colour colours[] = {
        juce::Colour(0xffe07a4c),
        juce::Colour(0xffd4a24c),
        juce::Colour(0xff8eae72),
        juce::Colour(0xff4ea3a0),
        juce::Colour(0xff7f97c2),
        juce::Colour(0xffa78bbd),
        juce::Colour(0xffd4899a),
        juce::Colour(0xffc48a62)
    };

    const int count = static_cast<int>(sizeof(colours) / sizeof(colours[0]));
    const int wrapped = index % count;
    return colours[wrapped < 0 ? wrapped + count : wrapped];
}
} // namespace palette
} // namespace lindir
