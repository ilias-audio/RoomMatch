#include "conditioning/Resample.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <numbers>
#include <numeric>
#include <stdexcept>

#include "conditioning/Input.hpp"

namespace roommatch::conditioning
{
namespace
{
/** scipy's design: firwin(2 half + 1, 1 / max_rate, window=("kaiser", 5.0)) (unit DC gain), times up. */
std::vector<double> lowpass (int up, int down, int half)
{
    const auto cutoff = 1.0 / static_cast<double> (std::max (up, down));
    const auto taps = 2 * half + 1;
    const auto i0Beta = besselI0 (5.0);

    std::vector<double> h (static_cast<std::size_t> (taps));
    double sum = 0.0;
    for (int k = 0; k < taps; ++k)
    {
        const auto m = static_cast<double> (k - half);
        auto arg = std::numbers::pi * (cutoff * m);   // numpy's sinc: sin(pi x) / (pi x), eps at 0
        if (arg == 0.0)
            arg = std::numeric_limits<double>::epsilon();
        const auto r = m / static_cast<double> (half);
        auto v = cutoff * (std::sin (arg) / arg);
        v *= besselI0 (5.0 * std::sqrt (1.0 - r * r)) / i0Beta;
        h[static_cast<std::size_t> (k)] = v;
        sum += v;
    }
    for (auto& v : h)
        v = v / sum * up;
    return h;
}
} // namespace

double besselI0 (double x)
{
    const auto q = 0.25 * x * x;
    double term = 1.0, sum = 1.0;
    for (int k = 1; term > sum * 1e-17; ++k)
    {
        term *= q / (static_cast<double> (k) * static_cast<double> (k));
        sum += term;
    }
    return sum;
}

std::vector<double> resamplePoly (const std::vector<double>& x, int up, int down)
{
    if (up < 1 || down < 1)
        throw std::invalid_argument ("resamplePoly: up and down must be >= 1");

    const auto g = std::gcd (up, down);
    up /= g;
    down /= g;
    if (up == 1 && down == 1)
        return x;

    const auto half = 10 * std::max (up, down);
    const auto h = lowpass (up, down, half);
    const auto n = static_cast<std::int64_t> (x.size());
    const auto nOut = (n * up + down - 1) / down;

    // y[i] = sum_m x[m] h[i down + half - m up] over the taps that exist: the same sum as scipy's upfirdn
    // after its padding and trimming, taken in the same order (m ascending).
    std::vector<double> y (static_cast<std::size_t> (nOut));
    for (std::int64_t i = 0; i < nOut; ++i)
    {
        const auto base = i * down + half;
        const auto first = base > 2 * half ? (base - 2 * half + up - 1) / up : std::int64_t { 0 };
        const auto last = std::min (base / up, n - 1);
        double acc = 0.0;
        for (auto m = first; m <= last; ++m)
            acc += x[static_cast<std::size_t> (m)] * h[static_cast<std::size_t> (base - m * up)];
        y[static_cast<std::size_t> (i)] = acc;
    }
    return y;
}

std::vector<double> resampleTo48k (const std::vector<double>& x, int fs)
{
    if (fs < 1)
        throw std::invalid_argument ("resampleTo48k: bad sample rate");
    const auto g = std::gcd (kFs, fs);
    return resamplePoly (x, kFs / g, fs / g);
}
} // namespace roommatch::conditioning
