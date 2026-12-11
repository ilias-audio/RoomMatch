# RoomMatch: notes for Claude

A reverb plugin (VST3, AU, Standalone) that sets its own controls from a room recording. Drop an impulse response
or a voice recording on the window: a small network (ONNX) predicts every knob of a real-time feedback delay
network (FDN), and for impulse responses a C++ "Fine-tune" corrects decay and colour against the file. The
engineer then explores and edits it: 16 macro controls plus 50 engine parameters (decay and tone per octave, length
and gains of each delay line, the three mixing angles, the early reflections), all relative to the match and
automatable; Monitor switches between the measured room, the match and the dry input; Audition feeds it a built-in
voice, drum loop or clicks; Listen matches the room of the live input as it plays. First public demo: DMRN+21,
Fri 11 Dec 2026, on an Apple-silicon Mac, in REAPER.

`README.md` covers building and the folder layout; read it too. This file covers what the README does not: how the
code fits together, what must not break, and what is known to be missing or suspect.

## Where this repo sits

- It is a submodule of a private research repo (FDN2FDN), which is **not on this laptop**. The research repo holds
  the Python references, the golden-data generators (`scripts/plugin/*.py`, named in comments here), the design
  decisions and the plan. You cannot regenerate golden data here: treat `tests/golden/` and
  `models/roomnet-2026-10/` as frozen inputs.
- This clone's `origin` is a bare mirror on the cluster, reached over SSH. GitHub comes in December, when the repo
  goes public.
- **Getting fixes back:** commit on a branch (e.g. `mac-fixes-2026-10-30`) and `git push origin <branch>`. On the
  cluster they are fetched and merged into `main`, then the submodule pointer is bumped there. Push to `main` only
  as a fast-forward of the mirror's `main`; never force-push (the cluster pushes its branches to the same mirror).
- Commit only when the user asks. Before any commit run `tools/check_public.sh`: it fails on internal run names
  and cluster paths, which must never enter this repo.

## Build, test, debug on the Mac

```sh
git submodule update --init --recursive        # JUCE 9.0.4
tools/mac_check.sh                              # Release build + codesign + auval + pluginval + tests -> check_report.txt
cmake --preset mac && cmake --build --preset mac && ctest --preset mac      # the same without the checks
cmake --preset mac-debug && cmake --build --preset mac-debug                # Debug (assertions, DBG output)
cmake --preset mac-xcode                                                    # Xcode project in build/mac-xcode
```

- First configure downloads ONNX Runtime 1.31.0 (osx-arm64, SHA-256 checked) into `~/.cache/autoroommatch`; needs
  internet once.
- Artefacts: `build/<preset>/wrapper/RoomMatchPlugin_artefacts/<Release|Debug>/{VST3,AU,Standalone}/`. Every
  build (Release **and** Debug) copies the VST3 and AU into `~/Library/Audio/Plug-Ins/`, so the last one built is
  the one hosts load.
- One test binary (doctest): `build/mac/tests/roommatch_tests`. Run a subset with `-tc="*fine-tune*"`; list with
  `-ltc`. The CPU benchmark is skipped by default: `--no-skip -tc="rt CPU*"`.
- AU not showing / stale: `killall -9 AudioComponentRegistrar`, then `auval -v aufx Arm1 Iaud`.
- Debug in a host: `lldb -- /Applications/REAPER.app/Contents/MacOS/REAPER` with the Debug build installed, or
  run the Standalone under lldb. JUCE `DBG()` goes to stderr (visible in lldb or when the app is run from a terminal).
- **Headless harness** (built on Linux so far; should build on the Mac, untested there):
  `cmake --preset mac -DRM_BUILD_UI_SNAPSHOT=ON && cmake --build build/mac --target plugin_snapshot`, then run
  `plugin_snapshot <out-dir>`. It drives the real processor and editor with no host: audio parity at the match,
  From input with Mix 0 = dry, a host-style reset, the state round trip, dropping the bundle's golden IR and voice
  clip through the real match path, and PNGs of the editor. Exit code 1 on any failed check. Good for reproducing
  a bug and for checking a fix without a DAW.
- The engine is defined at 48 kHz and is **not resampled yet**: set the device or host to 48 kHz when testing.
- Hosts: REAPER for VST3/AU; GarageBand or Logic for the AU (only Apple's hosts check it properly).

## The demo (DMRN+21, Fri 11 Dec 2026): setting up REAPER

1. `tools/mac_check.sh` must pass (it builds Release, signs, runs auval, pluginval and the tests). Then in REAPER:
   Preferences > Plug-ins > VST: "Clear cache/re-scan" so the 0.2.0 VST3 (70 parameters) is picked up.
2. Preferences > Audio > Device: request 48000 Hz, block size 256 or 512. The engine is defined at 48 kHz.
3. Track 1: insert the plugin (VST3). It opens on the built-in meeting room, Monitor on Match.
   - No source needed: Audition Voice, Drums or Clicks plays a built-in dry source through the reverb.
   - Live microphone (Listen): set the track's input to the microphone, arm it, record monitoring on,
     **headphones on** (speakers feed the microphone otherwise). Audition back to Input.
4. A folder of impulse responses in Finder to drag onto the window (any rate, mono or stereo, up to 60 s; only
   the first 4 s are matched).

What to show: Monitor Reference against Match (the measured room against the reverb, instantly, with any
source); drag a decay point on the Match page (or fix a band on Tune); on the Engine page, drag a delay line, the mixing angles (0 deg rings
like a metal tube, 45 deg is smooth) and the tone points with Clicks playing; the Learn panel tells the story in
seven steps; Listen matches the room you are in from your voice, refining every 4 s, and Monitor Reference then
plays back what it heard.

If something misbehaves on the day: the Standalone app mutes its input by default (Options > Audio/MIDI
Settings > untick "Mute audio input" for Listen); an IR longer than 4 s decays sooner in the match (Fine-tune's
bounds); a host at 44.1 kHz plays everything 9 % lower and longer (a notice says so).

## How the code fits together

```
core/          plain C++20, no JUCE; static lib roommatch_core; every line tested on Linux against Python
  dsp/           FFTs (pocketfft offline, pffft real time), partitioned Convolver, biquads
  engines/fdn_b/ the reverb: Params (the model's knobs), Controls + applyControls + controlSpecs() (the 66
                 relative controls and their table: ids, ranges, scales, versions), Design (FIRs, filters),
                 Render (offline IR), Processor (real time), FineTune, tables/ (frozen)
  dsp/StreamingFir a mono FIR whose taps swap lock-free (Monitor Reference: the input convolved with the IR)
  analysis/      port of the research ISO analysis (T30 per octave, Lundeby, decay curves, graphs data)
  conditioning/  decode-side rules: resample_poly port, IR onset + 4 s window, band edge, speech windows, detect_v2
  estimator/     OrtRuntime (dlopen ONNX Runtime by absolute path), Bundle (manifest checks), Estimator (session)
gui/           JUCE components only: MainView draws a ViewModel (plain data); it never computes acoustics.
                 GraphData fills the ViewModel from core results (fillGraphs, fillEngine, fillParams)
wrapper/       the plugin: Parameters, PluginProcessor, PluginEditor, Matcher, GraphWorker, Match (+ examples),
                 Handover (lock-free hand-over of an object to the audio thread)
assets/        fonts, examples/ (pre-matched rooms), audition/ (dry voice and drums for Audition)
tools/         mac_check.sh, check_public.sh, ui_snapshot, plugin_snapshot
models/roomnet-2026-10/   estimator.onnx, manifest.json (calibration, bounds, rules), golden cases
```

**Data flow.** A file is dropped (`PluginEditor::filesDropped`, or the card's "Match a file..." button) ->
`RoomMatchProcessor::matchFile` -> `Matcher` thread: decode (first 2 channels, first 60 s) -> mono at 48 kHz ->
`detect` (IR / recording / silent) -> for an IR: `prepareIr`, the network on the 4 s window, then `measureTarget` +
`fineTune`; for a recording: up to eight 4 s speech windows through the network -> a `Match` (network knobs,
optional fine-tuned knobs, the reference IR, card data, notices) -> back on the message thread `setMatch` ->
`updateEngine(true)`.

**Listen.** `setListening(true)`: `processBlock` copies the host's mono input into a lock-free FIFO; the
processor's 20 Hz timer drains it and, every 4 s of new audio while the matcher is idle, sends everything heard so
far (up to 60 s) to `Matcher::matchAudio` as a recording (`Match::live`). Each live match replaces the last, so the
reverb converges as more speech is heard; the network uses up to eight 4 s speech windows. A file or an example
stops Listen; a stale live result is dropped. The heard audio becomes the match's `recording`, which Monitor
Reference plays (looped) when there is no IR.

**Knob sets.** `activeBase()` is the fine-tuned set when Fine-tune is on and exists, else the network's.
`applyControls(activeBase(), controls)` gives the effective `Params`; every control at its neutral value leaves the
base **bit for bit** unchanged. Width, pre-delay of the reverb, the cuts, Mix, Output and Direct mode act outside
the model (in `Processor` or `processBlock`). The engine controls of version 2 act inside it: `bandDecay[k]` and
`bandToneDb[k]` per octave (62.5 Hz .. 16 kHz), `lineDelay[i]` (scales `Params::lineScale`, delays clamped to
32 .. 24000 samples), `lineInDb`/`lineOutDb`, `angleDeg` (added to the matched rotation angles), and the early
reflections' onset, length and density (room volume). The host parameters are generated from `controlSpecs()`;
their ids and versions live there.

**Monitor and Audition** (`processBlock`). Audition picks the source (host input, or a looped built-in voice, drum
loop or a 0.7 click every 2 s); the reverb, the reference convolver and Dry all hear that source. Monitor
cross-fades (20 ms) between Match (the reverb as set), Reference (the source convolved with the measured IR by
`StreamingFir`, which runs all the time so the switch is instant; or the heard recording for a voice match) and Dry.
Reference with nothing to play falls back to Match.

**Threads.**
- Audio thread: `processBlock` sums to mono, picks the Audition source, writes the Listen FIFO, `engine.process`,
  Butterworth cuts on the wet signal, the reference convolver, the Monitor cross-fade, smoothed output/wet/dry
  gains, peak meters (atomics). Reads controls through `ControlReader::readAll` (cached parameter atomics). No
  locks, no allocation (tests R4 check the engine for this; `StreamingFir` and `Handover` park old objects for a
  non-audio thread to free).
- Engine thread (`EngineThread`, 60 Hz): calls `updateEngine`, so automation reaches the engine with the editor
  closed and the message thread never waits for a filter design. `Processor::setParams` designs the FIRs
  synchronously on that thread and hands the set over through atomics; `engineLock` serialises `updateEngine`,
  `prepareToPlay` and `setMatch`. Per-line delay changes glide (at most 0.25 samples per sample, Lagrange reads
  while moving), as Size does.
- Message thread: the processor's 20 Hz timer drains the Listen FIFO, launches live matches and collects the
  recording hand-over; the editor's 30 Hz timer refreshes the view model (meters every tick; controls, engine and
  graphs only when something changed). An edit from a custom control (graph handle, delay bar) updates the view at
  once.
- `Matcher` thread (newest pending file wins; result via `AsyncUpdater`). The estimator is created lazily on the
  first match, so the first drop is slower.
- `GraphWorker` thread (low priority, newest request wins): renders the effective set offline and analyses it
  against the reference (analysed once per match). The editor's own 30 Hz timer requests graphs when controls,
  Fine-tune, host rate or match version change.

**Interface** (`gui/`). `MainView` takes the whole editor window and scales one inner component by
clamp(min(w/1280, h/800), 0.75, 2), then lays out the logical area (at least 1280 x 800) for its shape. Header
(`HeaderBar`): pages Match | Tune | Engine, Hear (Monitor), Play (Audition), Listen, output meter, Learn. Match
page: `RoomCard` (file, Match a file..., Examples, Fine-tune, notices), the draggable `DecayChart`, the energy decay
and the room numbers, the `KnobStrip` of 16 macro controls. Engine page: `EnginePage` + `EngineBlocks` (direct,
early reflections, delay-line bars, loss per trip, mixing matrix, tone curve, live impulse response). Tune page:
`DecayChart` and `ToneChart` side by side over a choice of `SpectrumChart`, `BandDecayChart` (one octave
per panel, one drawn wide) or `ReliefChart`, and the numbers row. `LearnPanel` (+ `LearnSketches`) is an overlay on the right. Two ways an edit
reaches a parameter: a `juce::Slider` whose component ID is a parameter id is attached by the editor
(`parameterSliders()`, slider property "attached" = true; the view never sets an attached slider's range or value);
custom controls (decay points, delay bars, tone points, switches) call `onEdit (id, value in the parameter's units,
Gesture)`, which the editor turns into begin/set/end gestures on the host parameter. `ViewModel::params` carries
every parameter's value, range, neutral and display text, so the view never formats or converts units itself.
`tools/ui_snapshot` renders every page from golden data with no processor (fast GUI iteration).

**Where the network finds its files** (`Matcher.cpp`): first inside the bundle (`Contents/Frameworks/` for
`libonnxruntime.1.31.0.dylib`, `Contents/Resources/models/roomnet-2026-10/`), then the build machine's paths
(`~/.cache/autoroommatch/...`, the source tree's `models/`). On the dev Mac the fallback always exists, so it
**hides a broken bundle payload**: to test the payload, temporarily rename `~/.cache/autoroommatch` and the source
tree's `models/` (rename them back before building again). The payload is copied and ad-hoc signed in
`wrapper/CMakeLists.txt` (library first, then the whole bundle).

**State** (`get/setStateInformation`): the parameter tree, the Fine-tune switch, and either the example's name or
the matched file's knob sets as JSON (training units). A session recalls without the network; an IR's reference is
not stored, so the graphs compare with it only after the file is dropped again (a notice says so).

## Invariants: do not break these

- `core/` stays JUCE-free; anything the plugin computes about sound lives there and is tested.
- The core compiles with `-ffp-contract=off`. The analysis port matches numpy to the last bit and an FMA changes
  those bits (Apple silicon has FMA). Keep the flag.
- Golden data are float64 references from the Python code. If a golden test fails **on the Mac only**, suspect
  platform numerics first (libc++ / Apple libm last-ulp differences, NEON paths in pffft) and report the size of
  the error; do not edit the golden files or loosen a tolerance without the user's OK.
- The engine tables (`core/engines/fdn_b/tables/tables.json`) carry a SHA-256 the model manifest names; the
  estimator refuses a mismatch. Never edit the tables.
- Parameter ids in `wrapper/Parameters.h` are versioned: a parameter whose meaning changes gets a new id, never a
  new range under the old one. The AU/VST3 codes `Iaud` / `Arm1` and the bundle id identify saved sessions: do not
  change them.
- The audio thread never locks, allocates, or calls `readControls` (which looks parameters up by id).
- The research 4 s render is circular: a C++ render meant to equal it folds several 4 s periods of the loop.
- Gains in `Params` are in the model's calibrated units (a matched IR has about unit energy). The ISO analysis runs
  at `iso_scale` times a unit-energy IR (manifest `calibration.iso_scale`, also `GraphWorker::kIsoScale`).

## Known gaps (planned, not built)

- No resampling: at 44.1 kHz the reverb (and Monitor Reference) plays about 9 % longer and lower (the editor shows
  a notice). Set REAPER's device to 48 kHz.
- Not yet built: the dry-file player (Audition has a built-in voice, drums and clicks instead), WAV/preset export and preset import, the first-run Fine-tune overlay, global settings (Core ML
  switch, Round delays switch, last folder), position interpolation in the interface.
- The built-in examples are six measured rooms (meeting room, office, theatre, studio, concert hall, cathedral), all
  impulse responses; recordings are dropped as files. `tools/match_check --examples` makes new ones.
- Core ML exists in `Estimator::Options` but nothing turns it on; the plugin runs the network on the CPU.
- Speech only: the network was trained on speech; music matches poorly (a notice says so). Listen needs speech.
- Fine-tune bounds cap decay at about 4 s: longer rooms decay sooner (a notice says so). Monitor Reference plays
  the first 4 s of an IR.
- The product was renamed from AutoRoomMatch to RoomMatch (0.2.0, `PRODUCT_NAME` in `CMakeLists.txt`). The bundle
  id (`com.github.ilias-audio.autoroommatch`) and the codes `Iaud` / `Arm1` keep the first name, so saved sessions
  still load. A Mac that had the old build needs `AutoRoomMatch.vst3` / `.component` deleted from
  `~/Library/Audio/Plug-Ins/`, or hosts see two plugins with the same codes.

## Suspects (noticed while reading the code; none verified)

Check each before acting on it; a confident review has been wrong in both directions on this project.

1. `setStateInformation` may run on a host thread. It replaces `current` (and `fineTune`) under `engineLock`, but
   the editor reads `owner.match()` and `fineTuneActive()` on the message thread without that lock: a possible
   race when a host restores a session or preset with the editor open.
2. (Addressed in 0.2.0: `updateEngine` now runs on its own engine thread, not the message thread.) If the interface
   still stutters while a control is dragged, time `Processor::setParams` on the Mac.
3. `Matcher::busy()` can read false for a moment while a newer file is still pending (`run()` clears `working`
   after `matchFile` set it): the card may briefly show the previous status.
4. Hosts with library validation (Logic, GarageBand) may refuse to `dlopen` the ad-hoc signed ONNX Runtime inside
   the bundle. The symptom would be the card saying "The network is unavailable: ..." while REAPER works.
5. `GraphWorker::kIsoScale` is a constant copied from the manifest (its comment predates the estimator being wired
   in); it is right for `roomnet-2026-10` only.
6. New in 0.2.0, untested on the Mac: CPU of the reference convolver (a 4 s IR streamed in blocks of 128, running
   all the time beside the engine); the Standalone's microphone permission prompt; REAPER calling `processBlock`
   while the transport is stopped (Audition sources and Listen need it: if silent, arm the track with monitoring
   on, or press play).

## Bug-fixing workflow

1. Reproduce: a failing doctest in `tests/` for core bugs, a check in `tools/plugin_snapshot/main.cpp` for plugin
   behaviour, or exact host steps when it only happens in a DAW. Note the host, format, sample rate and buffer size.
2. Fix with the smallest change; keep core fixes JUCE-free.
3. `ctest --preset mac`, and `tools/mac_check.sh` when bundles, signing or the AU are involved. Paste failing
   output, not a summary.
4. `tools/check_public.sh`, then commit (when asked) and push the branch to `origin`.

## Code and commit style

- JUCE style throughout: Allman braces, 4 spaces, a space before call parentheses (`foo (x)`), `auto` where the
  type is obvious, `const` liberally. Namespaces `roommatch::fdnb`, `roommatch::plugin`, `roommatch::ui`, ...
- Comments are plain full sentences that say why, in the units they mean (s, dB, samples at 48 kHz). Header
  comments state threads and units. No run codes or internal names anywhere (`tools/check_public.sh`).
- New core sources are picked up by glob (`core/<module>/*.cpp`); new tests by `tests/test_*.cpp`.
- Commit subjects say what changed in plain words ("Drop a file to match its room: the network in the plugin");
  bodies are short bullets with the measured evidence (errors, timings).
- Licences: code AGPLv3 (JUCE under AGPLv3), weights CC BY-NC 4.0; add any new third-party code to `THIRD_PARTY.md`.
