# Lindir EQ

Personal-use parametric EQ Audio Unit for Logic Pro. Stage 1 is the host shell: bypass, smoothed output gain, session save and recall, and a placeholder editor. The source tree is split so later stages can add bands, an analyzer, and dynamic EQ without rearranging the project.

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

- `Source/DSP` renders audio. `SignalPath` is the only place the sample loop should grow. Stage 1 applies `OutputGain`. Later bell, shelf, cut, notch, tilt, and band-pass filters, phase modes, dynamic EQ, and auto gain go in front of that trim.
- `Source/State` owns the `AudioProcessorValueTreeState` parameters and the session `ValueTree`. Undo, redo, and A/B are swaps of that tree.
- `Source/UI` is the editor. The stage 1 view is a plain dark panel with one gain knob and a bypass button. An analyzer and draggable band nodes replace this view later.
- `tests` links the same processor the plug-in uses and runs through CTest.

Reported latency is 0 samples. Output gain is −24 dB to +24 dB and ramps over 20 ms so moves do not zipper. Bypass is the parameter returned by `getBypassParameter()`, so Logic’s bypass drives the same switch as the editor button. While bypassed, the buffer is left unchanged.

## Build

Needs a Mac with Xcode, CMake 3.22 or newer, and Ninja. The Audio Unit target is macOS-only. CI uses the `macos-15` runner and Xcode 16.4. JUCE 7 still calls `CGWindowListCreateImage`, which the macOS 26 SDK marks unavailable, so a newer default Xcode has to be pointed at the 16.4 toolchain first:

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

Unit tests cover +6 dB (about 2× amplitude), a 0 dB null, a bypass null, state round-trip, and zero reported latency. On Linux or Windows the same tests configure and run; the `.component` is not built there.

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

`LindirPreview` hosts the installed Audio Unit with JUCE's `AudioPluginFormatManager` and `AudioUnitPluginFormat`. It does not call the processor in-process. Presets are the list in [previews/presets.json](previews/presets.json). Each entry sets `outputGainDb` and `bypass`. Add another object to that list to render another setting. A later stage can put an EQ curve on an entry as a `bands` array (`type`, `frequencyHz`, `gainDb`, `q`); the current renderer records that the curve is present and still applies only gain and bypass.

After the plug-in is installed:

```bash
build/LindirPreview_artefacts/Release/LindirPreview \
  "$HOME/Library/Audio/Plug-Ins/Components/Lindir EQ.component" \
  previews/presets.json \
  /tmp/lindir-previews
```

The folder contains `source.wav`, one WAV per preset, `presets.json`, and `render-notes.txt`. The tool checks the settled level of each render (bypass is compared with the dry source, including the bypass preset that asks for +6 dB underneath).

## Licence

Lindir EQ is free software licensed under the GNU General Public License version 3, or any later version. See [LICENSE](LICENSE).

It is built with [JUCE](https://juce.com) 7.0.14-security, Copyright Raw Material Software Limited. JUCE 7 is dual-licensed under the [GNU GPL v3](https://www.gnu.org/licenses/gpl-3.0.html) and a commercial licence. This project uses JUCE under the GPL for personal use. The GPL build shows the JUCE splash screen; that splash is part of the GPL terms and is left enabled (`JUCE_DISPLAY_SPLASH_SCREEN=1`). JUCE’s own licence and third-party notices live in the JUCE tree at tag `7.0.14-security`: <https://github.com/juce-framework/JUCE/blob/7.0.14-security/LICENSE.md>.

The modules `juce_audio_basics`, `juce_audio_devices`, `juce_core`, and `juce_events` are also offered under the ISC licence. The rest of JUCE used here, including the Audio Unit wrapper and the GUI, is used under the GPL.

Unit tests use [Catch2](https://github.com/catchorg/Catch2) v3.9.1, licensed under the Boost Software License 1.0.

This project is not affiliated with any commercial EQ vendor. The interface, presets, and code are original.
