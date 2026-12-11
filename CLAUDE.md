# RoomMatch: a guide to the code

RoomMatch is an open-source reverb plugin (VST3, AU, Standalone) that sets its own controls from a recording of a
room. Drop an impulse response, or a voice recorded in the room, on the window. A small neural network (ONNX)
predicts every control of a real-time feedback delay network (FDN). For impulse responses, a C++ "Fine-tune" then
measures the result and corrects decay and colour per octave. Everything stays editable: 16 macro controls plus 50
engine parameters (decay and tone per octave, each delay line's length and gains, the three mixing angles, the
early reflections), all relative to the match and automatable.

This file is for anyone, person or coding assistant, finding their way around the repository. `README.md` covers
building and the folder layout; read it first. This file covers how the code fits together, what must not break,
the common tasks, and what is known to be missing.

## Map

```
core/          plain C++20, no JUCE; static library roommatch_core; tested against the research code's Python
  dsp/           FFTs (pocketfft offline, pffft real time), partitioned Convolver, biquads, StreamingFir
                 (a mono FIR whose taps swap lock-free: Hear > Reference, the input convolved with the IR)
  engines/fdn_b/ the reverb: Params (the network's controls), Controls + applyControls + controlSpecs() (the
                 66 relative controls and their table: ids, ranges, scales, versions), Design (FIRs, filters),
                 Render (offline impulse response), Processor (real time), FineTune, tables/ (frozen)
  analysis/      ISO 3382 analysis (T30 per octave, Lundeby, decay curves, the data behind every graph)
  conditioning/  input rules: resampling to 48 kHz, IR onset and 4 s window, band edge, speech windows,
                 detect_v2 (impulse response, recording or silence)
  estimator/     OrtRuntime (loads ONNX Runtime at run time), Bundle (manifest checks), Estimator (the session)
gui/           JUCE components only: MainView draws a ViewModel (plain data) and never computes acoustics.
                 GraphData fills the ViewModel from core results (fillGraphs, fillEngine, fillParams)
wrapper/       the plugin: Parameters, PluginProcessor, PluginEditor, Matcher, GraphWorker, Match (and the
                 built-in examples), Handover (lock-free hand-over of an object to the audio thread)
assets/        fonts, examples/ (pre-matched rooms and their credits), audition/ (dry voice and drums)
models/roomnet-2026-10/   estimator.onnx, manifest.json (calibration, bounds, rules), golden cases
tests/         doctest unit and parity tests; golden/ holds float64 references from the research code
tools/         mac_check.sh, check_public.sh, match_check, ui_snapshot, plugin_snapshot
external/      JUCE 9.0.4 (submodule) and vendored libraries
.github/workflows/release.yml   builds, tests and packages macOS, Windows and Linux; a tag v* publishes a release
INSTALL.md     how to install the downloads (also the release notes)
```

## Build, test, debug

```sh
git submodule update --init --recursive        # JUCE
cmake --preset mac && cmake --build --preset mac && ctest --preset mac      # Apple silicon, Release
cmake --preset mac-debug && cmake --build --preset mac-debug                # Debug (assertions, DBG output)
cmake --preset mac-xcode                                                    # Xcode project in build/mac-xcode
tools/mac_check.sh            # Release build, codesign, auval, pluginval, tests -> check_report.txt
cmake --preset linux-core && cmake --build --preset linux-core && ctest --preset linux-core   # core only
```

- Presets: `mac`, `mac-debug`, `mac-xcode`, `win`, `linux-core`, `linux-gui` (headless interface tools). On Linux,
  `pixi run test` builds and runs the core tests with pixi's toolchain.
- The first configure downloads ONNX Runtime 1.31.0 for the platform (SHA-256 checked) into
  `~/.cache/autoroommatch`; set `RM_DEPS_DIR` to use another folder.
- Artefacts: `build/<preset>/wrapper/RoomMatchPlugin_artefacts/<Release|Debug>/{VST3,AU,Standalone}/`. By default
  every build copies the VST3 and AU into `~/Library/Audio/Plug-Ins/`, so the last build is the one hosts load.
  Configure with `-DRM_COPY_PLUGIN_AFTER_BUILD=OFF` to build without touching the installed plugin.
  `tools/mac_check.sh` validates the **installed** plugin.
- Tests: one doctest binary, `build/<preset>/tests/roommatch_tests`. Run a subset with `-tc="*fine-tune*"`, list
  them with `-ltc`. The CPU benchmark is skipped by default: `--no-skip -tc="rt CPU*"`.
- Headless tools (configure with `-DRM_BUILD_UI_SNAPSHOT=ON`):
  - `plugin_snapshot <out-dir> [scale]` drives the real processor and editor with no host: audio parity at the
    match, a host-style reset, the saved state, files dropped through the real match path in both modes, Listen,
    the built-in examples, and PNGs of every page and view. Exit code 1 on any failed check. Use it to reproduce
    a bug and to check a fix without a DAW.
  - `ui_snapshot <out-dir> [scale]` renders every page from golden data with no processor (fast interface work).
  - `match_check [--examples <dir>] <file>...` matches files from the command line: the detected kind, the
    network's and Fine-tune's mid decay, notices and time. With `--examples` it writes built-in example files.
- The engine is defined at 48 kHz and is **not resampled yet**: set the device or host to 48 kHz when testing.
- AU missing or stale on the Mac: `killall -9 AudioComponentRegistrar`, then `auval -v aufx Arm1 Iaud`.
- Debug in a host: `lldb -- /Applications/REAPER.app/Contents/MacOS/REAPER` with the Debug build installed, or run
  the Standalone under lldb. JUCE `DBG()` goes to stderr.
- Hosts: REAPER for VST3 and AU; GarageBand or Logic check the AU most strictly.

## How the code fits together

**A match.** A file is dropped (`PluginEditor::filesDropped`, or "Match a file...") ->
`RoomMatchProcessor::matchFile` -> the `Matcher` thread: decode (first 2 channels, first 60 s) -> mono at 48 kHz ->
`detect` guesses impulse response or recording -> the "Match the file as" switch decides (when it disagrees with
the guess, the card asks whether to match the other way) -> for an impulse response: `prepareIr`, the network on the
4 s window, then `measureTarget` and `fineTune`; for a recording: up to eight 4 s speech windows through the network
-> a `Match` (network controls, optional fine-tuned controls, the reference IR, card data, notices) -> back on the
message thread, `setMatch` -> `updateEngine (true)`. Requests carry a serial: a newer request overtakes an older one.

**Listen.** `setListening (true)`: `processBlock` copies the host's mono input into a lock-free FIFO; the processor's
20 Hz timer drains it and, every 4 s of new audio while the matcher is idle, sends everything heard so far (up to
60 s) to `Matcher::matchAudio` as a recording. Each live match replaces the last, so the reverb converges as more
speech is heard. A file or an example stops Listen; a stale live result is dropped. The heard audio becomes the
match's `recording`, which Hear > Reference plays (looped) when there is no IR.

**Control sets.** `activeBase()` is the fine-tuned set when Fine-tune is on and exists, else the network's.
`applyControls (activeBase(), controls)` gives the effective `Params`; every control at its neutral value leaves the
base **bit for bit** unchanged. Width, the reverb's pre-delay, the cuts, Mix, Output and Direct mode act outside the
model (in `Processor` or `processBlock`). The engine controls (version 2) act inside it: `bandDecay[k]` and
`bandToneDb[k]` per octave (62.5 Hz to 16 kHz), `lineDelay[i]` (delays clamped to 32 to 24000 samples),
`lineInDb` / `lineOutDb`, `angleDeg` (added to the matched mixing angles), and the early reflections' onset,
length and density. The host parameters are generated from `controlSpecs()`; their ids and versions live there.

**Hear and Play** (`processBlock`). Play picks the source: the host input, or a looped built-in voice, drum loop or
clicks. The reverb, the reference convolver and Dry all hear that source. Hear cross-fades (20 ms) between Match
(the reverb), Reference (the source convolved with the measured IR by `StreamingFir`, running all the time so the
switch is instant; or the heard recording for a voice match) and Dry.

**Threads.**
- Audio thread: `processBlock` sums to mono, picks the source, writes the Listen FIFO, runs `engine.process`, the
  cuts, the reference convolver, the Hear cross-fade, smoothed gains and peak meters (atomics). It reads controls
  through `ControlReader::readAll` (cached parameter atomics). No locks, no allocation: `StreamingFir` and
  `Handover` park old objects for another thread to free, and tests check the engine for allocation.
- Engine thread (`EngineThread`, 60 Hz): calls `updateEngine`, so automation reaches the engine with the editor
  closed and the message thread never waits for a filter design. `Processor::setParams` designs the FIRs on that
  thread and hands the set over through atomics; `engineLock` serialises `updateEngine`, `prepareToPlay` and
  `setMatch`. Delay-line changes glide (at most 0.25 samples per sample).
- Message thread: the processor's 20 Hz timer (Listen); the editor's 30 Hz timer refreshes the view model (meters
  every tick; controls, engine and graphs only when something changed).
- `Matcher` thread: the newest pending request wins; results arrive through `AsyncUpdater`. The estimator is
  created on the first match, so the first drop is slower.
- `GraphWorker` thread (low priority, newest request wins): renders the effective set offline and analyses it
  against the reference.

**Interface** (`gui/`). `MainView` scales one inner component by clamp(min(w/1280, h/800), 0.75, 2) and lays out
at least 1280 x 800 logical pixels. Header (`HeaderBar`): pages Match | Tune | Engine, Reset to match, Hear, Play,
Listen, the output meter, Learn.
- Match: `RoomCard` (file, "Match the file as", Match a file..., Examples, Fine-tune, notices), the draggable
  `DecayChart`, the energy decay, the room numbers, and the `KnobStrip` of 16 macro controls.
- Tune, for fixing a match by hand: `DecayChart` and `ToneChart` side by side, each with per-octave chips showing
  the gap to the room, over a choice of `SpectrumChart`, `BandDecayChart` (one decay curve per octave, one drawn
  wide with its T30 fits) or `ReliefChart`, and the numbers row.
- Engine: `EnginePage` + `EngineBlocks` (direct sound, early reflections, delay lines, loss per trip, mixing
  matrix, tone, live impulse response).
- `LearnPanel` (+ `LearnSketches`) is an overlay on the right.

Two ways an edit reaches a parameter: a `juce::Slider` whose component ID is a parameter id is attached by the
editor (`parameterSliders()`; the view never sets an attached slider's range or value); custom controls (decay and
tone points, delay bars, switches) call `onEdit (id, value in the parameter's units, Gesture)`, which the editor
turns into begin/set/end gestures. `ViewModel::params` carries every parameter's value, range, neutral and display
text, so the view never formats or converts units itself.

**Where the network finds its files** (`Matcher.cpp`): inside the bundle first (`Contents/Frameworks/` for
`libonnxruntime.1.31.0.dylib`, `Contents/Resources/models/roomnet-2026-10/`), then the build machine's paths
(`~/.cache/autoroommatch/...`, the source tree's `models/`). On a development machine the fallback always exists,
so it **hides a broken bundle payload**: to test the payload, rename those two folders temporarily. The payload is
copied and ad-hoc signed in `wrapper/CMakeLists.txt`.

**State** (`get/setStateInformation`): the parameter tree, the Fine-tune switch, and either the example's name or
the matched file's control sets as JSON. A session recalls without running the network; an IR's reference audio is
not stored, so the graphs compare with it only after the file is dropped again (a notice says so).

## Invariants: do not break these

- `core/` stays JUCE-free; anything the plugin computes about sound lives there and is tested.
- The core compiles with `-ffp-contract=off`: the analysis matches numpy to the last bit, and a fused multiply-add
  changes those bits. Keep the flag.
- Golden data (`tests/golden/`, `models/roomnet-2026-10/`) are frozen float64 references from the research code,
  which is not in this repository. If a golden test fails on one platform only, suspect platform numerics first
  (libm last-ulp differences, SIMD paths in pffft) and report the size of the error; do not edit golden files or
  loosen a tolerance to make it pass.
- The engine tables (`core/engines/fdn_b/tables/tables.json`) carry a SHA-256 that the model manifest names; the
  estimator refuses a mismatch. Never edit the tables.
- Parameter ids are versioned: a parameter whose meaning changes gets a new id, never a new range under the old
  one. The AU/VST3 codes `Iaud` / `Arm1` and the bundle id `com.github.ilias-audio.autoroommatch` identify saved
  sessions: do not change them (they keep the project's first name, AutoRoomMatch, on purpose).
- The audio thread never locks, allocates, or calls `readControls` (which looks parameters up by id).
- The research 4 s render is circular: a C++ render meant to equal it folds several 4 s periods of the loop.
- Gains in `Params` are in the model's calibrated units (a matched IR has about unit energy). The ISO analysis runs
  at `iso_scale` times a unit-energy IR (manifest `calibration.iso_scale`, also `GraphWorker::kIsoScale`).

## Common tasks

- **Fix a bug.** Reproduce it first: a failing doctest in `tests/` for core bugs, a check in
  `tools/plugin_snapshot/main.cpp` for plugin behaviour, or exact host steps (host, format, sample rate, buffer
  size). Make the smallest fix, keep core fixes JUCE-free, then run the tests and `plugin_snapshot`.
- **Change the interface.** Iterate with `ui_snapshot` (no processor) or `plugin_snapshot` (the real plugin), and
  look at the PNGs. Add new display data to `ViewModel` and fill it in `GraphData`; the view only draws.
- **Add or change a control.** Edit its row in `controlSpecs()` (`core/engines/fdn_b/`), keep the neutral value
  bit-exact (a test checks it), and give a changed meaning a new id. The host parameter, the knob and the saved
  state follow from the table.
- **Add a built-in example room.** `match_check --examples assets/examples <impulse-response.wav>` writes
  `<stem>.json` and `<stem>.f32`. Set its name, source and credit in the JSON (only rooms whose licence allows
  redistribution), add the pair to `roommatch_examples` in `wrapper/CMakeLists.txt`, credit it in
  `assets/examples/CREDITS.md`, and update the examples check in `plugin_snapshot`.
- **Add a test.** New `tests/test_*.cpp` files and new `core/<module>/*.cpp` sources are picked up by glob.

## Known limits

- No resampling yet: at 44.1 kHz the reverb (and Hear > Reference) plays about 9 % longer and lower; the editor
  shows a notice.
- Recordings must be speech: the network was trained on speech, so music matches poorly (a notice says so).
- Fine-tune caps decay at about 4 s: longer rooms decay sooner (a notice says so). Only the first 4 s of an
  impulse response are matched.
- Core ML exists in `Estimator::Options`, but nothing turns it on: the network runs on the CPU (about 20 ms per
  4 s window on an Apple M1).
- Not built yet: a dry-file player (Play has a built-in voice, drums and clicks instead), WAV and preset export and
  import, global settings.
- A Mac that had a build from before the rename needs `AutoRoomMatch.vst3` / `.component` deleted from
  `~/Library/Audio/Plug-Ins/`, or hosts see two plugins with the same codes.

## Open questions (noticed in review, not verified)

Check each before acting on it.

1. `setStateInformation` may run on a host thread. It replaces the match under `engineLock`, but the editor reads
   `owner.match()` and `fineTuneActive()` on the message thread without that lock: a possible race when a host
   restores a session with the editor open.
2. `Matcher::busy()` can read false for a moment while a newer request is still pending: the card may briefly show
   the previous status.
3. Hosts with library validation (Logic, GarageBand) may refuse to load the ad-hoc signed ONNX Runtime inside the
   bundle. The symptom would be the card saying "The network is unavailable: ..." while REAPER works.
4. `GraphWorker::kIsoScale` is a constant copied from the manifest: right for `roomnet-2026-10` only.

## Style

- JUCE style: Allman braces, 4 spaces, a space before call parentheses (`foo (x)`), `auto` where the type is
  obvious, `const` liberally. Namespaces `roommatch::fdnb`, `roommatch::plugin`, `roommatch::ui`, ...
- Comments are plain full sentences that say why, in the units they mean (s, dB, samples at 48 kHz). Header
  comments state threads and units.
- Commit subjects say what changed in plain words; bodies are short bullets with the measured evidence (errors,
  timings). Work on a branch and open a pull request; never force-push a shared branch.
- `tools/check_public.sh` must pass before a commit: it keeps internal run names and paths out of the repository.
- Releases: set the version in the top `CMakeLists.txt` (`project(... VERSION x.y.z)`), push, wait for the
  "Build and release" workflow to pass on all three platforms, then push a tag `vx.y.z`: the workflow attaches the
  three packages to a GitHub release. On Windows and Linux the build copies ONNX Runtime beside the plug-in's
  binary and the model into `Contents/Resources/models` (the Standalone: `models/` beside the program).
- Licences: code GNU AGPLv3 (JUCE under AGPLv3), network weights CC BY-NC 4.0 (`models/`). Add any new third-party
  code to `THIRD_PARTY.md`.
