#pragma once

#include <complex>
#include <cstddef>
#include <vector>

namespace roommatch::dsp
{
using Spectrum = std::vector<std::complex<double>>;

/** Real FFT of any length n (pocketfft): x is zero-padded or truncated to n; returns n/2 + 1 bins.
    Allocates, so never call it on the audio thread. */
Spectrum rfft (const std::vector<double>& x, std::size_t n);

/** Inverse of rfft: n/2 + 1 bins to n real samples, scaled by 1/n (numpy's irfft). */
std::vector<double> irfft (const Spectrum& bins, std::size_t n);

/** Linear convolution of two real signals, via one FFT of the full output length. */
std::vector<double> convolve (const std::vector<double>& a, const std::vector<double>& b);
} // namespace roommatch::dsp
