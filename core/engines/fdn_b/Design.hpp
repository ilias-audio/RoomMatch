#pragma once

#include <array>
#include <vector>

#include "dsp/Biquad.hpp"
#include "engines/fdn_b/Params.hpp"

namespace roommatch::fdnb
{
using SectionBank = std::array<dsp::Sos, kSections>;
using Matrix = std::array<std::array<double, kLines>, kLines>;

/** Delay-line lengths in samples at 48 kHz: d0 * Size * lineScale, kept within kMin/kMaxDelaySamples, rounded to whole
    samples (half to even) if asked. */
std::array<double, kLines> delayLengths (const Params&, bool roundDelays);

/** Graphic-EQ sections for command gains in dB (FLAMO's peak and shelf formulas, normalised). */
SectionBank geqSections (const std::array<double, kSections>& commandDb);

/** Jot's rule for one line of length `delay`: the decay targets through the band -> command matrix,
    each command clamped to [-60, 0] dB. With the guard, a shelf never attenuates less than its edge
    band's target divided by `shelfGuardRatio`. Returns the commands in dB. */
std::array<double, kSections> attenuationCommands (const std::array<double, kBands>& rt60, double delay,
                                                   const Options& options);

/** The 8x8 mixing matrix: Kronecker product of [[cos, sin], [sin, -cos]] for the 3 diffusion angles. */
Matrix kroneckerMatrix (const std::array<double, 3>& angles);

/** The direct sound as an 8192-tap FIR at t = 0: gain, one-pole damping, minimum-phase 31-band EQ. */
std::vector<double> directFir (const Params&);

/** The statistical early reflections as an 8192-tap FIR at t = 0 (seed 0 = the model's grid, seed 1 = the
    side channel used for stereo width). */
std::vector<double> earlyFir (const Params&, int seed = 0);

/** Output EQ x band limit as one minimum-phase FIR, `n` taps designed on an n-point grid (192000 = the
    model's). */
std::vector<double> outputFir (const Params&, int n = kIrLength);
} // namespace roommatch::fdnb
