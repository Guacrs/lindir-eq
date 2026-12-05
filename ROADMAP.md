# Lindir EQ roadmap

Personal-use Audio Unit. Each stage is one pull request and one tagged release. Earlier tags stay where they are. New work lands in `Source/DSP`, `Source/UI`, and `Source/State`, and new parameters keep their ids so an older session still opens.

Shipped:

- v0.1.0 shell, validation, and tests
- v0.1.1 hosted audio previews
- v0.2.0 twenty-four band minimum-phase EQ
- v0.3.0 graphic editor, spectrum, and curve
- v0.3.1 brickwall slope, flat tilt, all-pass, phase invert, gain scale, and the editor tools
- v0.4.0 per-band stereo placement: stereo, left, right, mid, and side
- v0.5.0-a1 per-band dynamic gain on bells and shelves: threshold, signed range, attack, and release, triggered from the band input
- v0.5.0-a2 external sidechain input, per-band internal or external trigger, the detector filtered to the band region, and a sidechain spectrum trace
- v0.5.0 live dynamic display: a shaded range, a lock-free gain trace, a range handle, and a node indicator
- v0.6.0-a1 processing modes: Zero Latency (the minimum-phase path, no reported delay) and Natural Phase (one all-pass plus a short delay, latency reported to the host)
- v0.6.0 Linear Phase, with Coarse, Even, and Fine quality. The magnitude matches the minimum-phase curve. Latency is reported to the host and updated when the mode or quality changes
- v0.7.0-a1 optional auto gain, from the pink-weighted RMS of the static EQ curve, smoothed and placed before the output gain, plus a stereo output meter with peak hold
- v0.7.0-a2 undo and redo of parameter edits, with arrow buttons and Cmd-Z / Shift-Cmd-Z
- v0.7.0-a3 A/B compare saved with the session, with copy between the slots. The view controls move into one View menu
- v0.7.0-a4 preset save and load in an own XML format in the user's preset folder, with a preset menu
- v0.7.0-a5 Active Band frequency, gain, and Q parameters that follow the selected band, for MIDI learn through Logic's controller assignments
- v0.7.0 hover help hints with a View-menu switch, and click-free type, slope, and placement changes
- v0.8.0-a1 spectral dynamics per band: per-bin detection and gain inside the band's region, with latency only while in use
- v0.8.0-a2 EQ match against the sidechain or a stored or saved reference spectrum, fitted as editable bands with an amount control
- v0.8.0 collision shading where this track and the sidechain are both loud
- v0.9.0-a1 character modes: Clean, Gentle, and Warm, oversampled, Clean by default
- v0.9.0-a2 EQ Sketch: draw a curve on the plot and it becomes bands
- v0.9.0-a3 instance list: other Lindir instances' curves overlaid here, and their spectra as match references
- v0.9.0 surround up to 7.1.4 with a channel route per band

Planned:

- optional auto threshold for a dynamic band
- per-channel metering on surround tracks

Audio Unit only. No other plug-in formats, and no extra control surfaces.
