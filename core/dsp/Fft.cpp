#include "dsp/Fft.hpp"

#include <algorithm>
#include <limits>
#include <stdexcept>

#include "pocketfft_hdronly.h"

namespace roommatch::dsp
{
Spectrum rfft (const std::vector<double>& x, std::size_t n)
{
    std::vector<double> in (n, 0.0);
    std::copy_n (x.begin(), std::min (n, x.size()), in.begin());

    Spectrum out (n / 2 + 1);
    pocketfft::r2c ({ n }, { sizeof (double) }, { sizeof (std::complex<double>) }, 0, pocketfft::FORWARD,
                    in.data(), out.data(), 1.0);
    return out;
}

std::vector<double> irfft (const Spectrum& bins, std::size_t n)
{
    if (bins.size() != n / 2 + 1)
        throw std::invalid_argument ("irfft: expected n/2 + 1 bins");

    std::vector<double> out (n);
    pocketfft::c2r ({ n }, { sizeof (std::complex<double>) }, { sizeof (double) }, 0, pocketfft::BACKWARD,
                    bins.data(), out.data(), 1.0 / static_cast<double> (n));
    return out;
}

std::size_t fastLength (std::size_t n)
{
    auto best = std::numeric_limits<std::size_t>::max();
    for (std::size_t f5 = 1; f5 < 2 * n; f5 *= 5)
        for (auto f35 = f5; f35 < 2 * n; f35 *= 3)
        {
            auto v = f35;
            while (v < n)
                v *= 2;
            best = std::min (best, v);
        }
    return best;
}

std::vector<double> convolve (const std::vector<double>& a, const std::vector<double>& b)
{
    if (a.empty() || b.empty())
        return {};

    // At a fast length: the exact output length of two 4 s responses, 383999 = 7 x 11 x 4987, would send pocketfft
    // through Bluestein's algorithm, several times slower than the 384000 = 2^10 x 3 x 5^3 it pads to.
    const auto n = a.size() + b.size() - 1;
    const auto m = fastLength (n);
    auto fa = rfft (a, m);
    const auto fb = rfft (b, m);
    for (std::size_t k = 0; k < fa.size(); ++k)
        fa[k] *= fb[k];
    auto y = irfft (fa, m);
    y.resize (n);
    return y;
}
} // namespace roommatch::dsp
