#pragma once

#include <array>
#include <span>
#include <vector>

// The two measurements the fine-tune's render-measure-correct passes make (FDN2FDN real_rir_eval.py), at 48 kHz.
// On a worker thread: both allocate, and the T30 builds FFT plans.
namespace roommatch::analysis
{
/** amortised_module.schroeder_t30 in double precision, for noise-free renders: per octave, a zero-phase
    4th-order Butterworth band-pass on a 2n-point FFT, the Schroeder integral normalised to its start, and an
    unweighted least-squares line over every sample between -5 and -35 dB; NaN if the slope is not negative.
    (The research code runs it in float32; the two agree to 2.2e-7 relative on the golden renders.) */
std::vector<double> schroederT30 (std::span<const double> x, std::span<const double> bandsHz);

/** real_rir_eval.late_tone_correction for one target and one render: from 50 ms after the target's direct
    peak (searched in its first 10 ms) to max(+100 ms, the target's intersection `tEndS`), the broadband level
    difference over the third-octave knots 250 Hz .. 8 kHz, and the difference per knot with that level removed
    (0 at or above `edgeHz`, where the target is empty, or 60 dB below its strongest knot; clipped to
    +-6 dB). A non-finite `tEndS` reads as the target's end (the Python raises there). */
struct ToneCorrection
{
    double levelDb = 0.0;                // target over render
    std::array<double, 31> bandDb {};    // at the output EQ's knots, 1000 * 2^(k/3), k = -16..14
};
ToneCorrection lateToneCorrection (std::span<const double> target, std::span<const double> render, double tEndS,
                                   double edgeHz);
} // namespace roommatch::analysis
