#pragma once

#include <vector>

namespace roommatch::conditioning
{
/** scipy.signal.resample_poly(x, up, down) with its defaults, in double precision: up and down reduced by
    their gcd; a zero-phase Kaiser (beta 5) windowed-sinc low-pass of 20 max(up, down) + 1 taps cut at
    1 / max(up, down) of Nyquist, scaled by up; zeros outside the signal; output sample i at input time
    i down / up; ceil(n up / down) samples. The network's numbers were made with it, and the onset and band
    edge react to single samples, so this is a port, not just any good resampler.
    Allocates: worker threads only. */
std::vector<double> resamplePoly (const std::vector<double>& x, int up, int down);

/** x at `fs` to 48 kHz by resamplePoly (48000 / g, fs / g), g = gcd(48000, fs), as the research
    pipeline does (real_rir_eval.prepare). A copy when fs is 48 kHz. */
std::vector<double> resampleTo48k (const std::vector<double>& x, int fs);

/** The modified Bessel function of the first kind, order 0, by its power series (libc++ has no
    std::cyl_bessel_i). Accurate to rounding for |x| <= 20. */
double besselI0 (double x);
} // namespace roommatch::conditioning
