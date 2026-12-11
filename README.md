# RoomMatch

A reverb plugin (VST3, AU) and standalone app that sets itself from a room recording. Load an impulse response, or
a voice recorded in a room. A small neural network sets every parameter of an efficient algorithmic reverb (a
feedback delay network). The match is a compact, readable description of the room: listen to it, read its acoustics,
adjust it with ordinary reverb controls, and watch its technical graphs.

## What it is for

- **Acoustic information retrieval.** Read a room's acoustics from a recording. Under the graphs, the plugin gives
  the room acoustic parameters of ISO 3382 (decay time, early decay time, clarity, definition, direct-to-reverberant
  ratio, centre time) for the reverb you hear, beside the original's when you loaded an impulse response. From speech
  alone, the match estimates the decay per octave and the clarity of a room that was never measured.
- **Position interpolation.** Match impulse responses at two microphone positions and blend the two matches. After
  the Fine-tune, the blend's decay and clarity follow the measured room between the two positions, so a voice can
  move through a film, game or virtual-reality scene without measuring every position. (Not in the interface yet.)
- **Dialogue and post-production.** Give re-recorded or added dialogue a reverb matched to the decay and clarity of
  the original take.
- **Measured rooms.** Turn an impulse response into a reverb that can still be made longer, brighter or larger,
  rather than a fixed convolution.
- **Teaching.** See what each parameter does to the decay per octave, the energy decay relief and the spectrum.

**Status:** 1.0.0, the first public release, shown at DMRN+21 (11 December 2026). Ready-built downloads for macOS,
Windows and Linux are on the Releases page; `INSTALL.md` says how to install them. The plugin opens on a built-in
example room, with the reverb running in real time: the controls are host parameters and the graphs follow them.
Drop an impulse response or a voice recording on the window (or use "Match a file...") to match its room.

- **Match** page: drop a file or pick an example, and say whether to match it as an impulse response or as
  reverberant speech (the plugin guesses, and asks if your choice looks wrong). The decay time of each octave,
  measured against the original (drag a point to change how long that octave rings), the energy decay curve and the
  room's acoustic numbers sit beside it, and the 16 macro controls below.
- **Tune** page: for fixing a match by hand. The decay per octave and the tone EQ side by side, each with how far the
  reverb is from the original in every octave; below them the spectrum, the energy decay curve of each octave (click
  one to see it wide, with both T30 fits) or the energy decay relief (original, match or their difference).
- **Engine** page: the reverb itself, every part editable while it plays: direct sound, early reflections, the eight
  delay lines (drag a line to change its length), their gains, the mixing matrix and its three angles, the tone per
  octave, and the impulse response as heard, against the measured room.
- In the header: **Hear** the measured room (the input convolved with the impulse response), the match or the dry
  input, switched instantly; **Play** the track's input or a built-in voice, drum loop or clicks; **Listen** to the
  input and match its room as it plays (speech, refined every 4 s); **Learn**, a short guided tour of reverb matching.

## Build on a Mac (Apple silicon, macOS 14+)

You need:
- Xcode, opened once;
- `brew install cmake ninja`;
- optionally, [pluginval](https://github.com/Tracktion/pluginval/releases) 1.0.4 in `/Applications`.

```sh
git clone <repo-url> RoomMatch && cd RoomMatch
git submodule update --init --recursive
tools/mac_check.sh          # builds, validates, writes check_report.txt
```

The script does three things:
- builds with `cmake --preset mac && cmake --build --preset mac`;
- installs the VST3 and AU into `~/Library/Audio/Plug-Ins/`;
- leaves the standalone app in `build/mac/wrapper/RoomMatchPlugin_artefacts/Release/Standalone/`.

To debug inside a host, use `cmake --preset mac-xcode` and open the Xcode project in `build/mac-xcode`.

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
| `core/` | engine, estimator, analysis and conditioning code (no JUCE) |
| `gui/` | the interface: main view, graphs, knobs, theme (JUCE, no plugin code) |
| `wrapper/` | the JUCE plugin: parameters, processor, editor, graph worker, built-in examples |
| `models/` | the network bundle: ONNX graph, manifest, golden cases, weights licence |
| `assets/` | fonts and the built-in example rooms, with their credits |
| `tests/` | unit and parity tests (doctest), with golden data from the research code |
| `tools/` | `mac_check.sh` (Mac build and validation report), `check_public.sh` (release hygiene), `match_check` (match files from the command line), `ui_snapshot` and `plugin_snapshot` (headless PNGs and checks) |
| `external/` | JUCE (submodule) and vendored libraries |

Finding your way around the code: `CLAUDE.md` explains how it fits together, what must not break and the common
tasks. It is written for people and for coding assistants such as Claude Code.

## Licence

- Code: GNU AGPLv3 (see `LICENSE`).
- Network weights: a separate non-commercial licence, shipped with them.
- Third-party components: see `THIRD_PARTY.md`.
