#pragma once

#include <array>
#include <cstddef>
#include <vector>

#include "dsp/Fft.hpp"

namespace roommatch::dsp
{
/** 31 gains (dB) at the third-octave knots 1000 * 2^(k/3), k = -16..14, interpolated onto an n-point rfft
    grid: linear in log frequency, flat outside the knots, DC taken at 1 Hz (the reverb's
    `third_octave_interp`). */
std::vector<double> thirdOctaveInterpDb (const std::array<double, 31>& gainDb, std::size_t n, double fs);

/** The minimum-phase response with natural-log magnitude `logMag` (n/2 + 1 bins), by real-cepstrum
    folding (the reverb's `minphase_response`). */
Spectrum minimumPhase (const std::vector<double>& logMag, std::size_t n);

/** (1 - a) / (1 - a z^-1) on an n-point rfft grid: unit-DC one-pole low-pass. */
Spectrum onePoleResponse (double a, std::size_t n);
} // namespace roommatch::dsp
