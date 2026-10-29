#include "dsp/Spectral.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace roommatch::dsp
{
std::vector<double> thirdOctaveInterpDb (const std::array<double, 31>& gainDb, std::size_t n, double fs)
{
    constexpr int last = 30;
    std::vector<double> out (n / 2 + 1);
    for (std::size_t k = 0; k < out.size(); ++k)
    {
        const auto f = std::max (static_cast<double> (k) * fs / static_cast<double> (n), 1.0);
        const auto x = std::clamp (std::log2 (f / 1000.0) * 3.0 + 16.0, 0.0, static_cast<double> (last));
        const auto i0 = std::min (static_cast<int> (std::floor (x)), last - 1);
        const auto w = x - i0;
        out[k] = gainDb[static_cast<std::size_t> (i0)] * (1.0 - w) + gainDb[static_cast<std::size_t> (i0 + 1)] * w;
    }
    return out;
}

Spectrum minimumPhase (const std::vector<double>& logMag, std::size_t n)
{
    Spectrum lm (logMag.size());
    for (std::size_t k = 0; k < lm.size(); ++k)
        lm[k] = logMag[k];

    const auto c = irfft (lm, n);
    std::vector<double> fold (n, 0.0);
    fold[0] = c[0];
    for (std::size_t i = 1; i < n / 2; ++i)
        fold[i] = 2.0 * c[i];
    fold[n / 2] = c[n / 2];

    auto spec = rfft (fold, n);
    for (auto& v : spec)
        v = std::exp (v);
    return spec;
}

Spectrum onePoleResponse (double a, std::size_t n)
{
    Spectrum out (n / 2 + 1);
    for (std::size_t k = 0; k < out.size(); ++k)
    {
        const auto w = 2.0 * std::numbers::pi * static_cast<double> (k) / static_cast<double> (n);
        out[k] = (1.0 - a) / (1.0 - a * std::polar (1.0, -w));
    }
    return out;
}
} // namespace roommatch::dsp
