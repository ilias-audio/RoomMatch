#include "dsp/Fft.hpp"

#include <algorithm>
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

std::vector<double> convolve (const std::vector<double>& a, const std::vector<double>& b)
{
    if (a.empty() || b.empty())
        return {};

    const auto n = a.size() + b.size() - 1;
    auto fa = rfft (a, n);
    const auto fb = rfft (b, n);
    for (std::size_t k = 0; k < fa.size(); ++k)
        fa[k] *= fb[k];
    return irfft (fa, n);
}
} // namespace roommatch::dsp
