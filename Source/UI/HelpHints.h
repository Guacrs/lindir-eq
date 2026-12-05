// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

// Hover hints for every control. They show after a short pause while
// "Help hints" is on in the View menu, which is the default.
namespace lindir::hints
{
inline constexpr const char* mode = "Processing mode. Zero Latency adds no delay. Natural Phase and Linear Phase report their delay to the host";
inline constexpr const char* quality = "Linear Phase quality. Finer is a longer filter and more latency";
inline constexpr const char* analyzer = "Spectrum analyzer: off, before the EQ, after it, or both";
inline constexpr const char* sidechain = "Show the sidechain spectrum when a sidechain input is connected. Red shading marks where it and this track are both loud";
inline constexpr const char* view = "Plot range, note snap, collisions, help hints, window scale and size";
inline constexpr const char* invert = "Flip the polarity of the output";
inline constexpr const char* undo = "Undo (Cmd-Z)";
inline constexpr const char* redo = "Redo (Shift-Cmd-Z)";
inline constexpr const char* compare = "Switch between the A and B states";
inline constexpr const char* presets = "Load, save, and manage presets";
inline constexpr const char* gainScale = "Gain scale: multiplies every band's gain. 100% is as drawn, 0% flattens, 200% doubles";
inline constexpr const char* output = "Output gain, after the EQ and auto gain";
inline constexpr const char* bypass = "Bypass the whole EQ. Same switch as the host's bypass";
inline constexpr const char* autoGain = "Auto gain: keeps the loudness of the static curve level with the input";
inline constexpr const char* meter = "Output level with peak hold. Click to clear the hold";

inline constexpr const char* bandType = "Filter shape";
inline constexpr const char* bandSlope = "Steepness of a cut, in dB per octave";
inline constexpr const char* bandPlacement = "Which part of the signal this band processes: stereo, left, right, mid, or side";
inline constexpr const char* bandChannels = "Which surround speakers this band plays on. Only shown on a surround track";
inline constexpr const char* bandFrequency = "Centre or corner frequency";
inline constexpr const char* bandGain = "Boost or cut";
inline constexpr const char* bandQ = "Width. Higher is narrower";
inline constexpr const char* bandDynamic = "Dynamic gain: the band moves by up to the range when its region crosses the threshold";
inline constexpr const char* bandSpectral = "Spectral: dynamic gain acts only on the parts of the band's region that cross the threshold, not the whole band. Adds about 21 ms of latency while any band uses it";
inline constexpr const char* bandThreshold = "Level at which dynamic gain starts to act";
inline constexpr const char* bandRange = "How far dynamic gain can move the band. Negative cuts, positive boosts";
inline constexpr const char* bandAttack = "How fast dynamic gain responds";
inline constexpr const char* bandRelease = "How fast dynamic gain lets go";
inline constexpr const char* bandTrigger = "What dynamic gain listens to: this band's own input, or the sidechain";
inline constexpr const char* bandBypass = "Turn this band off without deleting it";
inline constexpr const char* bandSolo = "Listen to just this band's region";
inline constexpr const char* bandDelete = "Delete this band";

inline constexpr const char* character = "Character after the EQ. Clean adds nothing. Gentle softly rounds peaks. Warm adds low even harmonics and eases the top. Gentle and Warm add a few samples of latency";
inline constexpr const char* match = "EQ match: make this track's tone follow a reference spectrum";
inline constexpr const char* matchSource = "Match against the live sidechain, or against a stored snapshot";
inline constexpr const char* matchSnapshot = "Store, save, or load a reference spectrum. Save one on the reference track and load it here";
inline constexpr const char* matchListen = "Average this track and the reference while the music plays";
inline constexpr const char* matchClear = "Forget what has been heard and start the averages again";
inline constexpr const char* matchAmount = "How much of the difference to apply";
inline constexpr const char* matchBands = "The most bands the match may use";
inline constexpr const char* matchApply = "Write the matching curve as ordinary bands you can edit. One undo step";

inline constexpr const char* tracks = "Other Lindir EQ instances in this session: show their curves here, or use one's spectrum as the match reference";
inline constexpr const char* sketch = "EQ Sketch: draw the curve you want across the plot and it becomes bands";
inline constexpr const char* plotSketch = "Drag to draw the curve you want. Release to turn it into bands. Esc cancels";
inline constexpr const char* plotEmpty = "Click to add a band. Shift-drag to select several. Click near the spectrum to grab a peak";
inline constexpr const char* plotNode = "Drag to move. Scroll or Cmd-drag for Q, Shift for fine. Option-click resets. Double-click to type. Right-click for more";
inline constexpr const char* plotRangeHandle = "Drag up or down to set the dynamic range";
inline constexpr const char* plotPiano = "Note strip. Turn on Snap to notes in the View menu to snap frequencies to notes";
} // namespace lindir::hints
