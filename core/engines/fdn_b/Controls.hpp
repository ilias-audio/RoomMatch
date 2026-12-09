#pragma once

#include <array>
#include <cstddef>
#include <span>
#include <string_view>

#include "engines/fdn_b/Params.hpp"

namespace roommatch::fdnb
{
/** The engineer's controls, all relative to a matched base set, so automation keeps its meaning after a
    re-match. Every neutral value leaves the base set unchanged bit for bit. The controls that act after the
    model (pre-delay of the reverb only, width, cuts, mix, output, direct mode) are read by the processor;
    applyControls() maps the others onto the model's knobs.

    Two layers: the macro controls of the first version (decay, size, levels, ...) and, for exploring the engine,
    a control on every band, line and angle (per-band decay and tone, per-line delay and gains, the three mixing
    angles, the early reflections' timing and density). The per-band and per-line controls act after the macros. */
struct Controls
{
    double predelayMs = 0.0;     // 0..250: delays early reflections and late reverb only
    double decay = 1.0;          // x0.25..x4 on every band's decay time
    double bassDecay = 1.0;      // x0.5..x2, weights 1, 1, 0.5 on the 62.5, 125, 250 Hz bands
    double trebleDecay = 1.0;    // x0.25..x2, weights 0.5, 1, 1, 1 on the 2, 4, 8, 16 kHz bands
    double size = 1.0;           // x0.5..x2: delay lengths, early onset and decay x u, room volume x u^3 (Size kept in 0.33..3)
    double diffusion = 0.0;      // -1..+1: each angle moves toward no mixing (-) or full mixing (+)
    double width = 0.0;          // 0..1; 0 is the model exactly (mono)
    bool directMatched = true;   // the matched room's direct sound (true) or the host's dry signal with Mix
    double directDb = 0.0;       // -30..+12; the early level is compensated, so early reflections keep theirs
    double earlyDb = 0.0;        // -30..+12
    double lateDb = 0.0;         // -30..+12
    double lowDb = 0.0;          // -12..+12 on the tone EQ's low sections (early + late)
    double highDb = 0.0;         // -12..+12 on its high sections
    double lowCutHz = 0.0;       // 0 = off, else 20..1000: an extra filter outside the model
    double highCutHz = 0.0;      // 0 = off, else 1000..20000
    double mix = 1.0;            // 0..1, From input only
    double outputDb = 0.0;       // -24..+12

    // The engine, band by band and line by line.
    std::array<double, kBands> bandDecay { 1.0, 1.0, 1.0, 1.0, 1.0, 1.0, 1.0, 1.0, 1.0 };   // x0.25..x4 per octave
    std::array<double, kBands> bandToneDb {};                                             // -12..+12 dB per octave
    std::array<double, kLines> lineDelay { 1.0, 1.0, 1.0, 1.0, 1.0, 1.0, 1.0, 1.0 };     // x0.25..x4 per line
    std::array<double, kLines> lineInDb {};                                               // -24..+12 dB per line
    std::array<double, kLines> lineOutDb {};                                              // -24..+12 dB per line
    std::array<double, 3> angleDeg {};                    // -45..+45 degrees on each mixing angle, after Diffusion
    double earlyOnset = 1.0;     // x0.25..x4 on when the early reflections start
    double earlyLength = 1.0;    // x0.25..x4 on how long they last (their 60 dB envelope decay)
    double earlyDensity = 1.0;   // x0.1..x10 on the room volume that sets how fast their echo density grows

    bool operator== (const Controls&) const;   // exact, member by member (defaulted in Controls.cpp)
};

/** The model's knobs after the controls: decay, bass and treble decay, size, diffusion, direct, early, late,
    low and high, then the per-band, per-line and early-reflection controls. Decay times and Size are kept within
    what the engine realises (Params.hpp), tone commands within +/-15 dB, delay lines within kMin/kMaxDelaySamples. */
Params applyControls (const Params& base, const Controls&);

// ------------------------------------------------------------------------------------------------ control table

enum class ControlScale { linear, log, square };

/** One continuous control as a host parameter shows it: its id, name, range and neutral value in the units the host
    displays (x factors, dB, ms, Hz, %, degrees). `fromMatch`: it acts on the model's knobs, so it has a matched
    position (its neutral value) to mark. `version`: the parameter-id version it was added in. */
struct ControlSpec
{
    std::string_view id, name;
    double lo, hi, neutral;
    ControlScale scale;
    bool fromMatch;
    int version;
};

/** Every continuous control, in the order the host lists them. The switches (Direct mode, Monitor, Audition) are
    the plugin's. Ids never change meaning: a control whose meaning changes gets a new id. */
std::span<const ControlSpec> controlSpecs() noexcept;

/** The index of a control in controlSpecs(), or -1. */
int controlIndex (std::string_view id) noexcept;

/** Sets control `index` of controlSpecs() from its host value (the spec's units), converting where the struct's units
    differ (% -> 0..1, the cuts' open ends -> off). Allocation-free: safe on the audio thread. */
void setControl (Controls&, std::size_t index, double hostValue) noexcept;

/** The host value of control `index` (the inverse of setControl; an off cut reads as its open end). */
double getControl (const Controls&, std::size_t index) noexcept;

/** A control's position in 0..1 on its scale, and back. */
double controlTo01 (const ControlSpec&, double hostValue) noexcept;
double controlFrom01 (const ControlSpec&, double position) noexcept;
} // namespace roommatch::fdnb
