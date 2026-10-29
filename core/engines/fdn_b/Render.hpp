#pragma once

#include <vector>

#include "engines/fdn_b/Params.hpp"

namespace roommatch::fdnb
{
/** The FDN alone (no early reflections, tone, direct sound or output EQ) driven by a unit impulse:
    `length` samples, double precision, integer delay lines. */
std::vector<double> loopImpulse (const Params&, const Options&, int length);

/** The reverb's impulse response at 48 kHz, offline: the loop simulated for `length` samples, then the
    early reflections and tone EQ, the direct sound, the output EQ and band limit (one FFT convolution)
    and the pre-delay. `circular` folds the result modulo 192000 samples, as the model's 4 s render
    is; otherwise the first `length` samples of the linear response are returned. */
std::vector<double> renderImpulse (const Params&, const Options&, int length, bool circular);
} // namespace roommatch::fdnb
