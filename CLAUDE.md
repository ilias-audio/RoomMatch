# AutoRoomMatch: notes for Claude

A reverb plugin (VST3, AU, Standalone) that sets its own controls from a room recording. Drop an impulse response
or a voice recording on the window: a small network (ONNX) predicts every knob of a real-time feedback delay
network (FDN), and for impulse responses a C++ "Fine-tune" corrects decay and colour against the file. The
engineer then adjusts 16 relative controls. First public demo: DMRN+21, Fri 11 Dec 2026, on an Apple-silicon Mac.

`README.md` covers building and the folder layout; read it too. This file covers what the README does not: how the
code fits together, what must not break, and what is known to be missing or suspect.

## Where this repo sits

- It is a submodule of a private research repo (FDN2FDN), which is **not on this laptop**. The research repo holds
  the Python references, the golden-data generators (`scripts/plugin/*.py`, named in comments here), the design
  decisions and the plan. You cannot regenerate golden data here: treat `tests/golden/` and
  `models/roomnet-2026-10/` as frozen inputs.
- This clone's `origin` is the private GitHub repository `ilias-audio/AutoRoomMatch`; it goes public in December.
- **Getting fixes back:** commit on a branch (e.g. `mac-fixes-2026-10-30`) and `git push origin <branch>`. On the
  cluster they are fetched and merged into `main`, then the submodule pointer is bumped there. Push to `main` only
  as a fast-forward of `origin/main`; never force-push (the cluster pushes its branches to the same remote).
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
- **Headless harness** (builds and passes on Linux and on the Mac):
  `cmake --preset mac -DRM_BUILD_UI_SNAPSHOT=ON && cmake --build build/mac --target plugin_snapshot`, then run
  `plugin_snapshot <out-dir>`. It drives the real processor and editor with no host: audio parity at the match,
  From input with Mix 0 = dry, the Monitor (Dry exact, Reference = the loaded IR), the drum loop and the card's
  player, clicks on the header, card and graph tabs, a host-style reset, the state round trip, dropping the bundle's
  golden IR and voice clip through the real match path (and as the other kind), and PNGs of the editor. Exit code 1
  on any failed check. Good for reproducing a bug and for checking a fix without a DAW.
- The engine is defined at 48 kHz and is **not resampled yet**: set the device or host to 48 kHz when testing.
- Hosts: REAPER for VST3/AU; GarageBand or Logic for the AU (only Apple's hosts check it properly).

## How the code fits together

```
core/          plain C++20, no JUCE; static lib roommatch_core; every line tested on Linux against Python
  dsp/           FFTs (pocketfft offline, pffft real time), partitioned Convolver, biquads
  engines/fdn_b/ the reverb: Params (the model's knobs), Controls + applyControls (the 16 relative controls),
                 Design (FIRs, filters), Render (offline IR), Processor (real time), FineTune, tables/ (frozen)
  analysis/      port of the research ISO analysis (T30 per octave, Lundeby, decay curves, graphs data)
  conditioning/  decode-side rules: resample_poly port, IR onset + 4 s window, band edge, speech windows, detect_v2
  estimator/     OrtRuntime (dlopen ONNX Runtime by absolute path), Bundle (manifest checks), Estimator (session)
  audition/      listening: built-in clips (drum loop, clicks), Player (clip playback), ReferenceRoom (the IR as a
                 real-time convolution for Monitor Reference)
gui/           JUCE components only: MainView draws a ViewModel (plain data); it never computes acoustics
wrapper/       the plugin: Parameters, PluginProcessor, PluginEditor, Matcher, GraphWorker, Match (+ examples),
               Sources (built-in sources, the loader for a file to listen with)
tools/         mac_check.sh, check_public.sh, ui_snapshot, plugin_snapshot
models/roomnet-2026-10/   estimator.onnx, manifest.json (calibration, bounds, rules), golden cases
```

**Data flow.** A file is dropped (`PluginEditor::filesDropped`, or the card's "Match a file..." button) ->
`RoomMatchProcessor::matchFile` -> `Matcher` thread: decode (first 2 channels, first 60 s) -> mono at 48 kHz ->
`detect` (IR / recording / silent; the header's kind chip can force either) -> for an IR: `prepareIr`, the network
on the 4 s window, then `measureTarget` + `fineTune`; for a recording: up to eight 4 s speech windows through the
network -> a `Match` (network knobs, optional fine-tuned knobs, the reference IR, the file's audio for the card's
player and Monitor Reference, card data, notices) -> back on the message thread `setMatch` -> `listenTo` (the
reference room and the card's player) and `updateEngine(true)`.

**Knob sets.** `activeBase()` is the fine-tuned set when Fine-tune is on and exists, else the network's.
`applyControls(activeBase(), controls)` gives the effective `Params`; every control at its neutral value leaves the
base **bit for bit** unchanged. Width, pre-delay of the reverb, the cuts, Mix, Output and Direct mode act outside
the model (in `Processor` or `processBlock`).

**Threads.**
- Audio thread: `processBlock` swaps in the source clip while one plays, sums to mono, `engine.process`, Butterworth
  cuts on the wet signal, the reference room (while the editor is open), smoothed output/wet/dry gains and the
  Monitor's cross-fade, then the card's player over everything. Reads controls through `ControlReader` (cached
  parameter atomics). No locks, no allocation (tests R4 check the engine, the players and the reference room).
- Listening (`core/audition`): clips and the reference filter reach the audio thread as raw pointers through
  pending/retired atomics, like `fdnb::Processor`'s parameter sets; the processor's timer `collect()`s what the audio
  thread retired. Monitor, source and card player are editor-only state: not saved, not automatable, reset when the
  editor closes (`setListening (false)`). At the Match monitor with nothing playing the output is bit for bit what it
  was before listening existed (`plugin_snapshot` checks it).
- Message thread: a 30 Hz processor timer calls `updateEngine`, so automation reaches the engine with the editor
  closed. `Processor::setParams` designs the FIRs **synchronously on the caller's thread** and hands the set over
  through atomics; `engineLock` serialises `updateEngine`, `prepareToPlay` and `setMatch`.
- `Matcher` thread (newest pending file wins; result via `AsyncUpdater`). The estimator is created lazily on the
  first match, so the first drop is slower.
- `GraphWorker` thread (low priority, newest request wins): renders the effective set offline and analyses it
  against the reference (analysed once per match). The editor's own 30 Hz timer requests graphs when controls,
  Fine-tune, host rate or match version change, and refreshes the listening state (`refreshTransport`) separately,
  so a moving playhead never redraws the graphs.
- `SourceLoader` thread (low priority, newest file wins): decodes a file to listen with to 48 kHz.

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

- No resampling: at 44.1 kHz the reverb plays about 9 % longer and lower (the editor shows a notice).
- Not yet built: an Examples menu (only the first built-in example loads at start), a built-in dry voice to listen
  with (only drums and clicks, made in code; a voice is any file of one's own), double-click to return a knob to
  its match, record-to-match (Standalone), WAV/preset export and preset import, the first-run Fine-tune overlay,
  global settings (Core ML switch, Round delays switch, last folder), match/before ghosts on the graphs.
- The players and Monitor make sound only while the host calls `processBlock`: hosts that stop processing with the
  transport stopped play nothing until it runs. A recalled session has no audio: the card's player and Monitor
  Reference wait for the file to be dropped again.
- Core ML exists in `Estimator::Options` but nothing turns it on; the plugin runs the network on the CPU.
- Speech only: the network was trained on speech; music matches poorly (a notice says so).
- Fine-tune bounds cap decay at about 4 s: longer rooms decay sooner (a notice says so).

## Suspects (noticed while reading the code; none verified)

Check each before acting on it; a confident review has been wrong in both directions on this project.

1. `setStateInformation` may run on a host thread. It replaces `current` (and `fineTune`) under `engineLock`, but
   the editor reads `owner.match()` and `fineTuneActive()` on the message thread without that lock: a possible
   race when a host restores a session or preset with the editor open.
2. `updateEngine` designs FIRs (up to 139264 taps) synchronously on the message thread from the 30 Hz timer: a
   likely cause if the interface stutters while a knob is dragged.
3. `Matcher::busy()` can read false for a moment while a newer file is still pending (`run()` clears `working`
   after `matchFile` set it): the card may briefly show the previous status.
4. Hosts with library validation (Logic, GarageBand) may refuse to `dlopen` the ad-hoc signed ONNX Runtime inside
   the bundle. The symptom would be the card saying "The network is unavailable: ..." while REAPER works.
5. `GraphWorker::kIsoScale` is a constant copied from the manifest (its comment predates the estimator being wired
   in); it is right for `roomnet-2026-10` only.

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
