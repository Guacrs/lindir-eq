# Lindir EQ

Personal-use parametric EQ Audio Unit for Logic Pro. The editor is a resizable graphic EQ: a full-window spectrum, the composite curve and a faint curve per band, colour-coded nodes, and a floating panel for the selected band. Up to 24 bands: bell, low shelf, high shelf, low cut, high cut, notch, tilt, flat tilt, all-pass, and band pass. Cuts can use a brickwall slope. A gain scale multiplies every band gain, and phase invert flips polarity after the EQ. Processing mode is Zero Latency, Natural Phase, or Linear Phase. Zero Latency is the minimum-phase bank and reports no delay. Natural Phase follows that bank with one first-order all-pass and a short delay so steep cuts sit closer to the analog phase, and it reports that delay to the host. Linear Phase keeps that magnitude and uses a symmetric FIR instead, so the phase is a pure delay. Quality is Coarse, Even, or Fine: finer is a longer FIR, a tighter frequency grid, and more latency. The plot can show ±3, ±6, ±12, or ±30 dB, a piano strip can snap frequencies to notes, and a click near the spectrum can grab a peak. Shift-click selects several bands, double-click types a value, and bands copy and paste. The window scales and can open full screen. Each band can be routed to stereo, left, right, mid, or side. Mid and side are encoded and decoded around that band, so the other component passes through it unchanged. On a mono layout every placement processes the only channel. Bells and shelves can add dynamic gain: threshold, signed range, attack, and release, triggered from the band's own input or from the Audio Unit sidechain. The detector listens to that band's frequency region. The plot shades that band's colour between the static curve and the full range, draws the gain the detector is applying, and puts a range handle on the node. Per-band phase mode is still reserved.

Manufacturer **Guacrs**. Product name **Lindir EQ**.

| Audio Unit field | Value |
| --- | --- |
| Type | `aufx` (`kAudioUnitType_Effect`) |
| Plugin code | `Lndr` |
| Manufacturer code | `Guac` |

Validate an installed copy with:

```bash
auval -v aufx Lndr Guac
```

## Layout

- `Source/DSP` renders audio. `SignalPath` runs `EqBank`, then the processing mode, then `AutoGain`, then `OutputGain`. Auto gain is off by default. When it is on, a makeup in decibels — the negative of the pink-weighted RMS of the static magnitude, clamped to ±24 dB — ramps over 50 ms and is applied before the output trim. It follows the static curve, including gain scale, and leaves dynamic gain, solo, and the output knob alone. The id is `autoGain`. A session that does not contain it opens with auto gain off. Each band is a trapezoidal state-variable filter (or a one-pole for an odd order). Bells and shelves follow the Audio EQ Cookbook magnitude, prewarped so the stated frequency is exact. Cuts are cascaded Butterworth sections. The band Q scales the most resonant cut section; Q = 0.707 is a pure Butterworth. Notch and band-pass are one section. Tilt is a low shelf of −gain stacked with a high shelf of +gain around the same frequency. Natural Phase compares that bilinear phase with the same coefficients evaluated at the true frequency and, when a steep cut is far enough off, adds one first-order all-pass. The coefficient is a direct passband search over Thiran's one-pole all-pass, `(a + z⁻¹) / (1 + a z⁻¹)`, not a vendor table. An integer delay fills the rest of a fixed budget: 4 samples at 44.1 kHz and 48 kHz, 8 samples at 96 kHz. Changing mode crossfades over 10 ms. Linear Phase samples that same magnitude on a uniform FFT grid and inverse-transforms it into a real symmetric FIR. The impulse sits at half the length, which is the latency reported to the host. Coarse, Even, and Fine are 1024, 4096, and 8192 samples at 44.1 kHz and 48 kHz. At 96 kHz those delays double so the time and the bin spacing stay put. Changing quality crossfades to the new FIR and reports the new latency.
- `Source/State` owns the `AudioProcessorValueTreeState` parameters and the session `ValueTree`. Ids are `outputGain`, `autoGain`, `bypass`, `analyzer`, `sidechainTrace`, `phaseInvert`, `gainScale`, `displayRange`, `noteSnap`, `uiScale`, `fullScreen`, `processingMode`, `linearQuality`, and `bNN.enabled`, `bNN.type`, `bNN.freq`, `bNN.gain`, `bNN.q`, `bNN.slope`, `bNN.solo`, `bNN.stereo`, `bNN.dynamics`, `bNN.threshold`, `bNN.range`, `bNN.attack`, `bNN.release`, `bNN.trigger` for bands 01–24. `processingMode` is Zero Latency, Natural Phase, or Linear Phase. `linearQuality` is Coarse, Even, or Fine and is heard while Linear Phase is selected. `bNN.stereo` is the placement: Stereo, Left, Right, Mid, or Side. `bNN.dynamics` enables dynamic gain on bells and shelves. Threshold is −80 dB to 0 dB, range is −30 dB to +30 dB, attack is 0.1 ms to 500 ms, and release is 5 ms to 2000 ms. `bNN.trigger` is Internal or External. `sidechainTrace` draws the sidechain spectrum when that input is connected. `bNN.phase` is left unused so a later stage can add it without renumbering. The session tree stores `schemaVersion` 10, plus `editorWidth` and `editorHeight`. A session saved by v0.6.0-a1, v0.5.0-a2, v0.5.0-a1, or v0.4.0 still opens. Missing dynamic parameters come back off, a missing trigger stays internal, a missing processing mode opens as Zero Latency, and a v0.6.0-a1 Natural Phase session stays on Natural Phase. A missing linear quality opens as Even. A missing auto gain opens off.
- `Source/UI` is drawn with JUCE vector graphics. The plot runs from 10 Hz to 30 kHz and −30 dB to +30 dB. The global bar has the processing-mode control, and a quality control beside it while Linear Phase is selected. Click empty space to add a band (the type follows where you click), drag a node for frequency and gain, scroll or command-drag for Q, and shift for fine control. Option-click resets gain and Q. Right-click sets type, slope, bypass, solo, or delete. The floating panel edits the same parameters. Threshold, range, attack, release, and the internal or external trigger sit together under the band's dynamic gain. A dynamic band shades the region between its static curve and its range limit, and a second line follows the gain the detector is applying. That gain is a per-band atomic written once per audio block, with no allocation and no lock on the audio thread. Drag the handle on the node up or down to set the range. A small mark on the node shows that dynamics is on, and which side of the range is active. Solo replaces the bank with a band-pass around that band and is marked on the plot. The spectrum shows pre, post, or both, and the sidechain as a third trace when that input is connected and the sidechain toggle is on. It is fed by a lock-free FIFO that stays idle while the editor is closed or the analyzer is off. A meter column on the right of the plot shows the stereo output level after auto gain and the output trim. Each channel has a bar and a held peak. The numbers are that hold, and a click on the meter clears it on the next audio block. The audio thread only stores the block peak in atomics. The Auto button above the meter is the auto-gain parameter, and while it is on the column shows the makeup the curve is asking for. The View button opens a menu with the plot range, note snap, window scale, the small, medium, and large window sizes, and full screen. Window size has small, medium, and large presets and is restored with the session. It is not an automatable parameter. The A/B button switches between two complete EQ states, and the button beside it copies the active state over the other one (A→B while A is active, B→A while B is active). `CompareSlots` in `Source/State` keeps the inactive state as a `StateSnapshot` in a `Compare` child of the session tree, so A/B is saved and restored with the session. A snapshot holds the same parameters that undo covers, as plain values, and a parameter a snapshot does not name returns to its default. Until B has been visited it is a copy of A. A session saved before A/B opens on A. Switching slots starts a fresh undo history. The preset box at the end of the left group lists the saved presets, and has Save, Save As, Delete, Default Settings, and Show Preset Folder. `PresetLibrary` in `Source/State` writes one `.lindirpreset` XML file per preset to `~/Library/Audio/Presets/Guacrs/Lindir EQ`: a `LindirPreset` root with `formatVersion` 1 and the preset name, around the same `Snapshot` A/B uses. Loading a preset or Default Settings is one undo step, and parameters a preset does not name return to their defaults. Files that do not parse, have no snapshot, or come from a newer format are left out of the menu. A file renamed in the Finder still loads by the name inside it. The name of the last preset loaded or saved is kept with the session. Three automatable Active Band parameters (`activeFreq`, `activeGain`, `activeQ`, last in the parameter list) follow the band selected in the editor. `ActiveBandLink` in `Source/State` syncs them on a 30 Hz message-thread timer that runs with the editor open or closed. A new selection copies that band's values into them, a host move of an active parameter writes the selected band, and a move of the band (drag, panel, undo, preset) updates the active parameter so a mapped controller does not jump. With no band selected they do nothing, and after a session loads they are read from the band, never written to it, so an older session sounds the same. The selection is kept in the session as `activeBand`. They are outside undo, A/B, and presets.

A dynamic bell or shelf can switch to Spectral. `SpectralDynamics` in `Source/DSP` then takes over that band's dynamics as a short-time Fourier stage after the EQ: sqrt-Hann windows at 75% overlap, 1024 points at 44.1 and 48 kHz (2048 at 88.2 and 96 kHz), so about 21 ms. Each bin in the band's region has its own detector on the band's trigger (the EQ input or the sidechain) and its own gain, which moves to the range with the attack while that bin is at or above the threshold and returns with the release. The gain is weighted by the band's own curve at that bin, so only the parts of the region that cross the threshold move, not the whole band. Placement and the detector follow the band's stereo, left, right, mid, or side setting. The stage reports its frame length as latency, on top of Linear Phase when that is on, and only while some band is in spectral mode. Otherwise it is idle and the path is unchanged. Bypass keeps the delay. The id is `bNN.spectral`, appended after every earlier parameter, and a session without it opens with spectral off. The dynamic display shows the largest per-bin gain.

EQ match sits behind the Match button above the meter. Listen averages this track's input and the reference as power, on the analyzer's grid, skipping silent frames. The reference is the live sidechain, or a snapshot: the sidechain or this track stored into the session (`MatchReference`), or a `.lindirref` file saved to and loaded from `~/Library/Audio/Presets/Guacrs/Lindir EQ/References`, which is how one track's spectrum reaches an instance on another track. The panel draws both spectra and the curve that would be applied: their difference smoothed over a third of an octave, with its overall level removed (loudness is left to the output knob), between 25 Hz and 18 kHz, and scaled by Amount. Apply fits that curve with up to the chosen number of bands (`eqmatch::fit` in `Source/DSP/EqMatch`: a bell at the largest remaining error, or a shelf when it sits at either end, its Q from the error's width, then a joint least-squares pass on the gains, each band within ±12 dB) and writes them into empty band slots as one undo step. They are ordinary bands from then on.

While the sidechain trace is on, the plot shades collisions in red: the regions where this track (after the EQ, or before it when only pre is shown) and the sidechain are both loud. Loudness is relative to each signal's own loudest bin (from 36 dB below it, full at 18 dB above that floor, never below −72 dB), so a quiet sidechain still shows where it competes. Each bin's shading takes the smaller of the two loudnesses, rises quickly and fades slowly, fills up to the quieter of the two traces, and adds a strip along the floor. Show collisions in the View menu turns it off, saved with the session as `showCollisions`. The math is in `Source/UI/Collision.h`.

The Character box under Match picks what follows the EQ. Clean is the default and is skipped entirely, so it adds nothing and no latency. Gentle is tanh(0.6 x) / 0.6: unity at low level, a little odd-harmonic rounding near full scale. Warm is an offset tanh scaled back to unity slope, which adds low even harmonics, then a 5 Hz DC blocker and a first-order shelf that eases the top by about half a dB at 16 kHz. Both curves run at twice the sample rate through JUCE's polyphase IIR half-band filters with integer latency, a few samples, which is reported to the host, and bypass delays the dry signal to match. `CharacterStage` lives in `Source/DSP`. The id is `character`, appended last, and a session without it opens Clean.

Every button, knob, and menu has a hover hint, and the plot gives a hint for what is under the pointer: a node, a range handle, the note strip, or empty space. The text lives in `Source/UI/HelpHints.h`. Help hints in the View menu turns them off, and that choice is kept with the session as `showHints`.

MIDI learn uses Logic's own controller learning, because Logic does not send MIDI to an `aufx` effect and changing the type would break saved sessions. Open the plug-in, choose Logic Pro > Control Surfaces > Learn Assignment (Cmd-L), click or move any Lindir EQ parameter, then turn the hardware knob. To control whichever band is selected, learn a knob to Active Band Frequency, Gain, or Q, which appear in Logic's parameter list and in Smart Controls. Undo and redo sit beside the global switches, as arrow buttons and Cmd-Z / Shift-Cmd-Z. `ParameterHistory` in `Source/State` keeps a baseline of every parameter except bypass and the view settings (analyzer, sidechain trace, range, snap, scale, full screen). Parameter callbacks only set atomic flags. The editor polls it on the message thread, and once the parameters have been still for 250 ms with no change gesture open, the parameters that moved become one step, so a node drag or a click that writes several parameters undoes in one go. A change only becomes a step when the editor saw mouse or key activity in the last 2 s, a gesture was open, or the transport was stopped. Playback automation moves the baseline without adding a step, and an undo only restores the parameters that step changed, so it leaves automated parameters alone. The history keeps 100 steps, lives with the plug-in instance while the editor is closed, and is cleared when a session loads. It is not saved.
- `tests` links the same processor the plug-in uses and runs through CTest.

Zero Latency reports 0 samples. Natural Phase reports 4 samples at 44.1 kHz and at 48 kHz, and 8 samples at 96 kHz. Linear Phase at 48 kHz reports 1024 samples on Coarse, 4096 on Even, and 8192 on Fine. There are 24 bands. A band can be a bell, low shelf, high shelf, low cut, high cut, notch, tilt, flat tilt, all-pass, or band pass. Frequency is 10 Hz to 30 kHz on a log scale, and it is limited to 45% of the sample rate so a 30 kHz setting at 44.1 or 48 kHz does not cross Nyquist. Gain is −30 dB to +30 dB. Q is 0.025 to 40 on a log scale. Cut and shelf slope is 6, 12, 18, 24, 30, 36, 48, 72, 96 dB/octave, or brickwall. Bell, notch, all-pass, and band-pass ignore slope. Cuts and notches ignore gain; a band-pass uses gain as its peak level. Flat tilt uses the gain as decibels per octave around the band frequency. Gain scale runs from 0% to 200% and defaults to 100%, so existing sessions keep their band gains. Phase invert defaults off and does not run while bypassed.

Frequency, gain, Q, and the band's enable mix each slew for about 10 ms, and the filter coefficients are rebuilt from those slewed values while they are moving. A band's type, slope, and stereo placement are discrete, so in Zero Latency and Natural Phase a change to them on an audible band fades that band to dry over 5 ms, switches while it is silent, and fades it back in over 5 ms. A later change during the fade only replaces what will be switched in. A disabled band switches at once. Linear Phase already crossfades to each new FIR. A settled band keeps its coefficients. Disabled bands pass audio unchanged, and a 0 dB bell, shelf, or tilt is bit-exact. Output gain is −24 dB to +24 dB and ramps over 20 ms. Auto gain, when enabled, ramps over 50 ms in front of that trim. With auto gain off the samples are left untouched by that stage, including a 0 dB session, so the bypass and unity-gain nulls stay bit-exact. Bypass is the parameter returned by `getBypassParameter()`, so Logic’s bypass drives the same switch as the editor button. While bypassed in Zero Latency, the buffer is left unchanged and the EQ is not applied. While bypassed in Natural Phase or Linear Phase, the dry signal is delayed by the reported latency so the host's compensation still lines up.

The filter math follows Robert Bristow-Johnson's Audio EQ Cookbook, Vadim Zavalishin's *The Art of VA Filter Design* (trapezoidal integration), and Andrew Simper's shelf cutoff shift. Cuts use the Butterworth section Q `1 / (2 sin((2k−1)π / (2n)))`. The natural-phase section is an original fit. Its all-pass is the first-order form in Thiran's fractional-delay note and in Regalia, Mitra, and Vaidyanathan, "The Digital All-Pass Filter: A Versatile Signal Processing Building Block", Proceedings of the IEEE, 1988. Bell and shelf magnitude stays within 0.05 dB of the minimum-phase bank. Linear Phase matches that magnitude within 0.15 dB on a settled sine.

## Build

Needs a Mac with Xcode, CMake 3.22 or newer, and Ninja. The Audio Unit target is macOS-only. CI uses the `macos-15` runner and Xcode 16.4. A pull request builds one architecture and runs the unit tests and `auval`. A push to `main` or a version tag builds the universal binary, then renders the previews and the editor screenshot. JUCE 7 still calls `CGWindowListCreateImage`, which the macOS 26 SDK marks unavailable, so a newer default Xcode has to be pointed at the 16.4 toolchain first:

```bash
export DEVELOPER_DIR=/Applications/Xcode_16.4.app/Contents/Developer
export MACOSX_DEPLOYMENT_TARGET=11.0
```

Configure a universal binary the same way CI does:

```bash
cmake -S . -B build -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_OSX_ARCHITECTURES="arm64;x86_64" \
  -DCMAKE_OSX_DEPLOYMENT_TARGET=11.0
cmake --build build
ctest --test-dir build --output-on-failure
```

CMake fetches JUCE `7.0.14-security` and Catch2 `v3.9.1`. The plug-in bundle is written under `build/LindirEQ_artefacts/Release/AU/Lindir EQ.component`.

Check both architectures:

```bash
lipo -info "build/LindirEQ_artefacts/Release/AU/Lindir EQ.component/Contents/MacOS/Lindir EQ"
```

Unit tests cover output gain, bypass, state round-trip, zero reported latency and a bit-exact null against the minimum-phase path, natural-phase latency and magnitude, each filter type against its analog magnitude on the bilinear-warped frequency axis, cut slopes, notch depth, a disabled band, a 0 dB bell, a fast sweep that must stay finite, the drawn curve against the audio it describes, node hit testing, and the parameter mapping used to add and delete bands. On Linux or Windows the same tests configure and run; the `.component` is not built there. `LindirScreenshot` renders `LindirEQ-editor.png` on either platform.

## Install on a Mac

Ad-hoc sign the bundle if macOS has not already, then copy it into the user Audio Unit folder:

```bash
COMPONENT="build/LindirEQ_artefacts/Release/AU/Lindir EQ.component"
codesign --force --deep --sign - "$COMPONENT"
mkdir -p ~/Library/Audio/Plug-Ins/Components
ditto "$COMPONENT" ~/Library/Audio/Plug-Ins/Components/"Lindir EQ.component"
auval -v aufx Lndr Guac
```

Restart Logic Pro, or rescan plug-ins, and load **Lindir EQ** from the Guacrs manufacturer list. A zip made the same way as the CI artifact:

```bash
ditto -c -k --keepParent "$COMPONENT" LindirEQ-AU.zip
```

Unzip and copy `Lindir EQ.component` into `~/Library/Audio/Plug-Ins/Components`.

## Audio previews

CI also renders a 10 second synthetic source through the built Audio Unit and uploads `LindirEQ-audio-previews.zip` on every run. The source is original: a short musical loop plus a sine sweep, 48 kHz, stereo, 24-bit. Nothing in it is a recording.

`LindirPreview` hosts the installed Audio Unit with JUCE's `AudioPluginFormatManager` and `AudioUnitPluginFormat`. It does not call the processor in-process. Presets are the list in [previews/presets.json](previews/presets.json). Each entry sets `outputGainDb` and `bypass`. An optional `autoGain` boolean defaults off. An optional `processingMode` is `Zero Latency`, `Natural Phase`, or `Linear Phase` and defaults to Zero Latency. An optional `linearQuality` is `Coarse`, `Even`, or `Fine` and defaults to Even. An optional `bands` array sets band number, type, frequency, gain, Q, and slope on the hosted Audio Unit. Optional `responseChecks` measure a sine at a frequency and fail the job if the level in dB is outside `minDb` / `maxDb`. Every preset also writes a PNG of its frequency response.

After the plug-in is installed:

```bash
build/LindirPreview_artefacts/Release/LindirPreview \
  "$HOME/Library/Audio/Plug-Ins/Components/Lindir EQ.component" \
  previews/presets.json \
  /tmp/lindir-previews
```

The folder contains `source.wav`, one WAV and one PNG per preset, `presets.json`, and `render-notes.txt`. CI then runs `LindirScreenshot` and adds `editor.png` before it zips the folder. Flat presets (no bands) are checked against the requested output gain, within 0.5 dB. The bypass preset asks for +6 dB underneath, so a bypass that does not engage fails that check. Presets with bands are checked for a finite, non-silent, unclipped render, and against the sine levels in `responseChecks`. The shipped curves are a +6 dB bell at 1 kHz, a 100 Hz low cut at 24 dB/octave, a +4 dB high shelf at 8 kHz, a notch at 3 kHz, a +3 dB tilt at 1 kHz, a five-band mix, a mid bell, a side bell, a dynamic bell that reaches +6 dB at 1 kHz, a 400 Hz bell that ducks about 8 dB from a pulsing sidechain, that same five-band mix in Natural Phase, the 1 kHz bell again in Linear Phase at Even quality, and a +6 dB high shelf at 400 Hz with auto gain on. `editor.png` is also published on its own as `LindirEQ-editor.png`. The headless editor in that picture includes a dynamic bell with its range shaded, and the output meter after a short stereo tone.

## Licence

The repository is public. Lindir EQ is free software licensed under the GNU General Public License version 3, or any later version, for personal use. See [LICENSE](LICENSE).

It is built with [JUCE](https://juce.com) 7.0.14-security, Copyright Raw Material Software Limited. JUCE 7 is dual-licensed under the [GNU GPL v3](https://www.gnu.org/licenses/gpl-3.0.html) and a commercial licence. This project uses JUCE under the GPL for personal use. The GPL build shows the JUCE splash screen; that splash is part of the GPL terms and is left enabled (`JUCE_DISPLAY_SPLASH_SCREEN=1`). JUCE’s own licence and third-party notices live in the JUCE tree at tag `7.0.14-security`: <https://github.com/juce-framework/JUCE/blob/7.0.14-security/LICENSE.md>.

The modules `juce_audio_basics`, `juce_audio_devices`, `juce_core`, and `juce_events` are also offered under the ISC licence. The rest of JUCE used here, including the Audio Unit wrapper and the GUI, is used under the GPL.

Unit tests use [Catch2](https://github.com/catchorg/Catch2) v3.9.1, licensed under the Boost Software License 1.0.

This project is not affiliated with any commercial EQ vendor. The interface, presets, and code are original.
