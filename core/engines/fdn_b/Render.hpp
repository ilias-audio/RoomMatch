#pragma once

#include <vector>

#include "engines/fdn_b/Params.hpp"

namespace roommatch::fdnb
{
/** The FDN alone (no early reflections, tone, direct sound or output EQ) driven by a unit impulse:
    `length` samples, double precision, integer delay lines. */
std::vector<double> loopImpulse (const Params&, const Options&, int length);

/** The energy of each part of the reverb as heard, for a unit impulse: the direct sound through its damping and EQ,
    the early reflections and the late reverb (the loop) through the tone EQ, all three through the output EQ and
    band limit. Computed from their spectra (Parseval); the parts overlap in time, so their energies are what each
    would give alone. */
struct PartEnergies
{
    double direct = 0.0, early = 0.0, late = 0.0;
};

/** `loop`: loopImpulse's output for these parameters. */
PartEnergies partEnergies (const Params&, const std::vector<double>& loop);

/** The reverb's impulse response at 48 kHz, offline: the loop simulated for `length` samples, then the
    early reflections and tone EQ, the direct sound, the output EQ and band limit (one FFT convolution)
    and the pre-delay. `circular` folds the result modulo 192000 samples, as the model's 4 s render
    is; otherwise the first `length` samples of the linear response are returned. `parts`, if given, receives
    partEnergies for the loop simulated here (over `length` samples). */
std::vector<double> renderImpulse (const Params&, const Options&, int length, bool circular, PartEnergies* parts = nullptr);
} // namespace roommatch::fdnb
