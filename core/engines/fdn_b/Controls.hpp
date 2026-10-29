#pragma once

#include "engines/fdn_b/Params.hpp"

namespace roommatch::fdnb
{
/** The engineer's controls, all relative to a matched base set, so automation keeps its meaning after a
    re-match. Every neutral value leaves the base set unchanged bit for bit. The controls that act after the
    model (pre-delay of the reverb only, width, cuts, mix, output, direct mode) are read by the processor;
    applyControls() maps the others onto the model's knobs. */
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

    bool operator== (const Controls&) const;   // exact, member by member (defaulted in Controls.cpp)
};

/** The model's knobs after the controls: decay, bass and treble decay, size, diffusion, direct, early, late,
    low and high. Decay times and Size are kept within what the engine realises (Params.hpp), tone commands within
    +/-15 dB. */
Params applyControls (const Params& base, const Controls&);
} // namespace roommatch::fdnb
