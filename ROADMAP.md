# Lindir EQ roadmap

Personal-use Audio Unit. Each stage is one pull request and one tagged release. Earlier tags stay where they are. New work lands in `Source/DSP`, `Source/UI`, and `Source/State`, and new parameters keep their ids so an older session still opens.

Shipped:

- v0.1.0 shell, validation, and tests
- v0.1.1 hosted audio previews
- v0.2.0 twenty-four band minimum-phase EQ
- v0.3.0 graphic editor, spectrum, and curve

Planned:

- v0.3.1 brickwall slope for the low and high cuts, flat tilt and all-pass shapes, phase invert, a gain scale that scales every band gain, display ranges of 3, 6, 12, and 30 dB, spectrum grab, a piano-roll strip with optional note snapping, multi-band selection and group editing, double-click text entry, copy and paste of bands, full-screen, and custom scaling
- v0.4.0 per-band stereo placement: stereo, left, right, mid, and side
- v0.5.0 dynamic EQ on bell and shelf shapes: threshold, range, attack, release, optional auto threshold, an external sidechain on the Audio Unit sidechain bus, sidechain band filtering, and an external spectrum
- v0.6.0 phase modes: zero latency minimum phase, natural phase, and linear phase with a quality choice. Latency is reported to the host and updated when it changes
- v0.7.0 auto gain, a large output meter with a peak readout, undo and redo, A/B compare, MIDI learn including control of the active band, help hints, smoothed parameter interpolation, and preset save and load
- v0.8.0 spectral dynamics, EQ match against the external sidechain or a saved reference spectrum, and collision detection with the sidechain
- v0.9.0 character modes with gentle and warm saturation, drawing a curve that is fit with bands, a list of other Lindir instances in the session through shared memory, and multichannel layouts up to 7.1.4

Audio Unit only. No other plug-in formats, and no extra control surfaces.
