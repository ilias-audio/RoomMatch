# AutoRoomMatch

A reverb plugin (VST3, AU) and standalone app that sets its own controls from a room recording. Load an impulse
response, or a voice recorded in a room. A small neural network sets every control of an efficient algorithmic
reverb (a feedback delay network). Adjust it with ordinary reverb controls, and watch its technical graphs.

**Status:** pre-release, being built for a demo at DMRN+21 (11 December 2026). The plugin opens on a built-in
example room, with the reverb running in real time: the knobs are host parameters and the graphs follow them. Drop
an impulse response or a voice recording on the window (or use "Match a file...") to match its room.

To hear the match, play something through it from the header: built-in drums, clicks, or a dry file of your own
(a voice, drums). The Monitor switch compares the matched reverb with the impulse response itself (Reference) and
with no reverb (Dry). The card's play button plays the loaded file, and Room details lists what the match says
about the room. Set the host to 48 kHz: the reverb is not resampled yet.

## Build on a Mac (Apple silicon, macOS 14+)

You need:
- Xcode, opened once;
- `brew install cmake ninja`;
- optionally, [pluginval](https://github.com/Tracktion/pluginval/releases) (1.0.4 or 2.x) in `/Applications`.

```sh
git clone <repo-url> AutoRoomMatch && cd AutoRoomMatch
git submodule update --init --recursive
tools/mac_check.sh          # builds, validates, writes check_report.txt
```

The script does three things:
- builds with `cmake --preset mac && cmake --build --preset mac`;
- installs the VST3 and AU into `~/Library/Audio/Plug-Ins/`;
- leaves the standalone app in `build/mac/wrapper/RoomMatchPlugin_artefacts/Release/Standalone/`.

To debug inside a host, use `cmake --preset mac-xcode` and open the Xcode project in `build/mac-xcode`.

## Build on Windows (x64, Windows 10 or 11)

Build natively, not in WSL: WSL builds Linux binaries, which Windows hosts cannot load.

Install once:
1. [Git for Windows](https://git-scm.com/download/win). Its credential manager signs you in to GitHub the first
   time you clone.
2. [Visual Studio 2022](https://visualstudio.microsoft.com/downloads/) (Community is free) or, without the editor,
   "Build Tools for Visual Studio 2022". In the installer choose the **Desktop development with C++** workload, and
   keep its "C++ CMake tools for Windows" component: it brings the MSVC compiler, the Windows SDK, CMake and Ninja.
   Visual Studio Code is a different program and is not needed.
3. Optionally, a host to test in ([REAPER](https://www.reaper.fm/download.php) runs VST3) and
   [pluginval](https://github.com/Tracktion/pluginval/releases).

Build:
1. Clone to a short path outside WSL, for example `C:\dev\AutoRoomMatch`, then
   `git submodule update --init --recursive`.
2. Open **x64 Native Tools Command Prompt for VS 2022** from the Start menu, **as administrator**: each build
   copies the VST3 into `C:\Program Files\Common Files\VST3`, which needs it. Without administrator rights that
   last step fails; copy the VST3 there by hand instead.
3. In that prompt:
   ```bat
   cd C:\dev\AutoRoomMatch
   cmake --preset win
   cmake --build --preset win
   ctest --preset win
   ```
   The first configure downloads ONNX Runtime into `%USERPROFILE%\.cache\autoroommatch` (internet once).
4. The VST3 and the standalone app are in `build\win\wrapper\RoomMatchPlugin_artefacts\Release\` (`VST3\`,
   `Standalone\`). Windows has no AU.

Test at 48 kHz: set the audio device to 48000 Hz (Windows sound settings, or the host's audio preferences; ASIO
drivers set it there). The reverb is not resampled yet.

Not done yet on Windows:
- The plugin has not been built on Windows before; expect a first round of compiler fixes.
- The Windows VST3 does not carry ONNX Runtime and the model inside it (the Mac bundle does). On the PC that built
  it, matching finds them in the download cache and the source tree's `models\`; copied to another PC, the plugin
  plays and its knobs work, but matching a new file says the network is unavailable.
- `tools/mac_check.sh` is for the Mac; on Windows run the steps above, then pluginval on the VST3 if you have it.

## Build and test the core on Linux

`core/` is plain C++20 with no JUCE.
- Its tests build with `pixi run test`; `pixi.toml` provides cmake, ninja and a compiler.
- Without pixi: `cmake --preset linux-core && cmake --build --preset linux-core && ctest --preset linux-core`.

The interface also builds on a headless Linux machine, for review without a Mac: `pixi run -e gui build-gui`
builds `ui_snapshot` (the view from data files) and `plugin_snapshot` (the plugin's own processor and editor:
checks the audio, the match surviving a host-style reset and the saved state, then writes PNGs).

The first configure on any platform downloads this platform's ONNX Runtime 1.31.0 release (11-83 MB, checked
against its SHA-256) into `~/.cache/autoroommatch`; set `RM_DEPS_DIR` to use another folder, for example one
filled in advance on a machine with internet access.

## Layout

| folder | contents |
|---|---|
| `core/` | engine, estimator, analysis, conditioning and listening code (no JUCE) |
| `gui/` | the interface: main view, graphs, knobs, theme (JUCE, no plugin code) |
| `wrapper/` | the JUCE plugin: parameters, processor, editor, graph worker, built-in examples |
| `models/` | the network bundle: ONNX graph, manifest, golden cases, weights licence |
| `assets/` | fonts and the built-in example rooms, with their credits |
| `tests/` | unit and parity tests (doctest), with golden data from the research code |
| `tools/` | `mac_check.sh` (Mac build and validation report), `check_public.sh` (release hygiene), `ui_snapshot` and `plugin_snapshot` (headless PNGs) |
| `external/` | JUCE (submodule) and vendored libraries |

## Licence

- Code: GNU AGPLv3 (see `LICENSE`).
- Network weights: a separate non-commercial licence, shipped with them.
- Third-party components: see `THIRD_PARTY.md`.
