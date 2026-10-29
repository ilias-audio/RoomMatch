#pragma once

#include <complex>
#include <cstddef>
#include <limits>
#include <span>
#include <vector>

// Numerics shared by the analysis ports, written to round like the Python references (numpy, scipy, pyrato).
// The ISO analysis makes discrete decisions on these numbers (blocks above a noise threshold, a tail that "still
// decays"), and on noise-free renders some of them sit on rounding noise, so the order of every sum matters.
namespace roommatch::analysis
{
inline constexpr double kFs = 48000.0;   // the analysis is defined at 48 kHz only
inline constexpr double kNan = std::numeric_limits<double>::quiet_NaN();

/** np.sum / np.mean of a contiguous float64 array: pairwise summation with eight accumulators. */
double pairwiseSum (std::span<const double> a);
double mean (std::span<const double> a);

/** A least-squares line y = intercept + slope * t as numpy.linalg.lstsq returns it: no points give a zero line,
    one point the minimum-norm solution. */
struct Line
{
    double intercept = 0.0;
    double slope = 0.0;
};
Line fitLine (std::span<const double> t, std::span<const double> y);

/** A cascade of second-order sections [b0 b1 b2 a0 a1 a2] (a0 = 1) run causally from rest, with
    scipy.signal.sosfilt's operation order (transposed direct form II). */
std::vector<double> sosfilt (std::span<const double[6]> sos, std::span<const double> x);

/** For every k, the sum of y from k to the end, accumulated from the end (np.flip(np.cumsum(np.flip(y)))). */
std::vector<double> backwardCumsum (std::span<const double> y);

/** np.nanargmax / np.nanargmin: the first index of the largest / smallest value, NaN skipped; a.size() when
    every value is NaN. */
std::size_t nanArgmax (std::span<const double> a);
std::size_t nanArgmin (std::span<const double> a);

/** np.argmax(np.abs(x[:count])). */
std::size_t peakIndex (std::span<const double> x, std::size_t count);

/** np.fft.rfftfreq(n, 1 / fs)[k]. */
double rfftHz (std::size_t k, std::size_t n);

/** np.abs(z) ** 2: the hypotenuse, squared. */
double power (std::complex<double> z);

/** np.searchsorted(np.fft.rfftfreq(n, 1 / fs)[:count], edge): the first bin at or above `edge`. */
std::size_t searchBin (double edge, std::size_t n, std::size_t count);

/** For each centre c, the sum of an n-point rfft power spectrum over the bins in [c * lowRatio, c * highRatio)
    (numpy: spec[(f >= lo) & (f < hi)].sum()). */
std::vector<double> bandSums (std::span<const double> spec, std::size_t n, std::span<const double> centres,
                              double lowRatio, double highRatio);
} // namespace roommatch::analysis
