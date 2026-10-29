#include "analysis/Graphs.hpp"

#include <algorithm>
#include <cmath>
#include <complex>
#include <numbers>

#include "dsp/Fft.hpp"
#include "pocketfft_hdronly.h"

#if defined(__clang__)
#pragma clang fp contract(off)   // round like the reference (see Numeric.cpp)
#endif

namespace roommatch::analysis
{
namespace
{
constexpr double kOctaveHz[kOctaves] { 63.0, 125.0, 250.0, 500.0, 1000.0, 2000.0, 4000.0, 8000.0 };
} // namespace

// ------------------------------------------------------------------ energy decay relief

Relief energyDecayRelief (std::span<const double> x, std::size_t length, std::span<const double> maskAfterS)
{
    Relief r;
    if (length < kReliefFft)
        return r;

    // scipy.signal.stft(boundary=None, padded=True): frames from sample 0, zeros appended to fill the last one.
    const auto padded = length + (kReliefHop - (length - kReliefFft) % kReliefHop) % kReliefHop;
    std::vector<double> xs (padded, 0.0);
    std::copy_n (x.begin(), std::min (x.size(), length), xs.begin());
    const auto frames = (padded - kReliefFft) / kReliefHop + 1;

    // scipy's periodic Hann: the first kReliefFft points of a 4097-point linspace(-pi, pi) cosine.
    std::vector<double> window (kReliefFft);
    const auto step = (std::numbers::pi - -std::numbers::pi) / static_cast<double> (kReliefFft);
    for (std::size_t k = 0; k < kReliefFft; ++k)
        window[k] = 0.5 + 0.5 * std::cos (static_cast<double> (k) * step + -std::numbers::pi);
    const auto sum = pairwiseSum (window);
    const auto scale = std::sqrt (1.0 / (sum * sum));

    // Power of every bin and frame. One plan serves every frame (pocketfft::r2c would build one per call); its
    // in-place output is [r0, r1, i1, r2, i2, .., r(n/2)], which r2c only unpacks.
    constexpr std::size_t nBins = kReliefFft / 2 + 1;
    const pocketfft::detail::pocketfft_r<double> plan (kReliefFft);
    std::vector<double> p (frames * nBins), buf (kReliefFft);
    for (std::size_t j = 0; j < frames; ++j)
    {
        for (std::size_t k = 0; k < kReliefFft; ++k)
            buf[k] = window[k] * xs[j * kReliefHop + k];
        plan.exec (buf.data(), 1.0, true);
        auto* row = &p[j * nBins];
        row[0] = power (std::complex<double> (buf[0], 0.0) * scale);
        for (std::size_t k = 1; k < nBins - 1; ++k)
            row[k] = power (std::complex<double> (buf[2 * k - 1], buf[2 * k]) * scale);
        row[nBins - 1] = power (std::complex<double> (buf[kReliefFft - 1], 0.0) * scale);
    }

    // Backward integration over every frame, then the 50 Hz - 20 kHz bins of the first 4 s.
    r.frames = std::min (frames, kReliefMaxFrames);
    while (rfftHz (r.firstBin, kReliefFft) < 50.0)
        ++r.firstBin;
    auto last = r.firstBin;
    while (last + 1 < nBins && rfftHz (last + 1, kReliefFft) <= 20000.0)
        ++last;
    r.bins = last - r.firstBin + 1;
    r.db.resize (r.bins * r.frames);
    double top = 0.0;
    for (std::size_t b = 0; b < r.bins; ++b)
    {
        double acc = 0.0;
        for (auto j = frames; j-- > 0;)
        {
            acc += p[j * nBins + r.firstBin + b];
            if (j < r.frames)
            {
                r.db[b * r.frames + j] = acc;
                top = std::max (top, acc);
            }
        }
    }
    for (auto& v : r.db)
        v = 10.0 * std::log10 (v / top);

    if (! maskAfterS.empty())
        for (std::size_t b = 0; b < r.bins; ++b)
        {
            // the octave nearest the bin on a log axis
            const auto f = r.hz (b);
            std::size_t o = 0;
            for (std::size_t k = 1; k < kOctaves; ++k)
                if (std::abs (std::log2 (f / kOctaveHz[k])) < std::abs (std::log2 (f / kOctaveHz[o])))
                    o = k;
            for (std::size_t j = 0; j < r.frames; ++j)
                if (static_cast<double> (j) * 0.01 >= maskAfterS[o])
                    r.db[b * r.frames + j] = kNan;
        }
    return r;
}

std::array<double, kOctaves> octaveIntersections (const IsoResult& iso)
{
    std::array<double, kOctaves> t {};
    for (std::size_t o = 0; o < kOctaves; ++o)
        t[o] = static_cast<double> (iso.start) / kFs + iso.bands[o].intersectionS;
    return t;
}

// ------------------------------------------------------------------ spectra

BandLevels powerResponse (std::span<const double> x)
{
    // rirdb spectral.frac_octave_grid(24, 20 Hz, 20 kHz) and _band_edges
    constexpr double fractions = 24.0;
    const auto kLo = static_cast<int> (std::ceil (fractions * std::log2 (20.0 / 1000.0)));
    const auto kHi = static_cast<int> (std::floor (fractions * std::log2 (20000.0 / 1000.0)));
    const auto half = std::pow (2.0, 1.0 / (2.0 * fractions));

    const auto n = x.size();
    const auto spectrum = dsp::rfft ({ x.begin(), x.end() }, n);
    std::vector<double> cs (spectrum.size() + 1, 0.0);   // the band means come from differences of this sum
    for (std::size_t k = 0; k < spectrum.size(); ++k)
        cs[k + 1] = cs[k] + power (spectrum[k]);

    BandLevels out;
    std::vector<double> p;
    for (auto k = kLo; k <= kHi; ++k)
    {
        const auto c = 1000.0 * std::pow (2.0, static_cast<double> (k) / fractions);
        const auto lo = c / half, hi = c * half;
        const auto a = searchBin (lo, n, spectrum.size()), b = searchBin (hi, n, spectrum.size());
        out.centresHz.push_back (c);
        p.push_back (hi < kFs / 2.0 && b > a ? (cs[b] - cs[a]) / static_cast<double> (b - a) : kNan);
    }
    const auto ref = p[static_cast<std::size_t> (-kLo)];   // the 1 kHz band
    for (const auto v : p)
        out.db.push_back (10.0 * std::log10 (v / ref));
    return out;
}

Colour colourWindows (std::span<const double> x, std::size_t peakSearch, std::size_t lateEnd)
{
    // real_rir_eval._FC and _COLOUR_WIN
    std::vector<double> fc;
    for (int k = -12; k <= 12; ++k)
        fc.push_back (1000.0 * std::pow (2.0, static_cast<double> (k) / 3.0));
    const auto p = static_cast<long long> (peakIndex (x, peakSearch));
    const auto len = static_cast<long long> (x.size());

    const auto window = [&] (double startS, double endS, double lowestHz) {
        BandLevels w;
        std::vector<double> centres;
        for (const auto c : fc)
            if (c >= lowestHz)
                centres.push_back (c);
        w.centresHz = centres;
        const auto a = std::max (0LL, p + static_cast<long long> (startS * kFs));
        const auto b = std::min (len, endS > 0.0 ? p + static_cast<long long> (endS * kFs) : static_cast<long long> (lateEnd));
        const auto m = b > a ? static_cast<std::size_t> (b - a) : 0;
        if (m < 32)
        {
            w.db.assign (centres.size(), kNan);
            return w;
        }

        // np.hanning (symmetric), zero-padded FFT of at least 8192 points
        std::vector<double> y (m);
        for (std::size_t i = 0; i < m; ++i)
        {
            const auto t = 1.0 - static_cast<double> (m) + 2.0 * static_cast<double> (i);
            y[i] = x[static_cast<std::size_t> (a) + i] * (0.5 + 0.5 * std::cos (std::numbers::pi * t / (static_cast<double> (m) - 1.0)));
        }
        std::size_t nf = 8192;
        while (nf < m)
            nf *= 2;
        const auto spec = dsp::rfft (y, nf);
        std::vector<double> pw (spec.size());
        for (std::size_t k = 0; k < spec.size(); ++k)
            pw[k] = power (spec[k]);
        auto levels = bandSums (pw, nf, centres, std::pow (2.0, -1.0 / 6.0), std::pow (2.0, 1.0 / 6.0));
        for (auto& v : levels)
            v += 1e-20;
        const auto total = pairwiseSum (levels);
        for (auto& v : levels)
            w.db.push_back (10.0 * std::log10 (v / total));
        return w;
    };
    return { window (-0.0005, 0.0025, 400.0), window (0.0025, 0.05, 100.0), window (0.05, 0.0, 63.0) };
}

std::size_t lateWindowEnd (std::span<const double> reference, const IsoResult& referenceIso)
{
    std::size_t measured = reference.size();
    while (measured > 0 && reference[measured - 1] == 0.0)
        --measured;
    const auto tEnd = referenceIso.bands[kBroadband].intersectionS;
    const auto k = (std::isnan (tEnd) ? static_cast<double> (measured) / kFs : tEnd) * kFs;
    return static_cast<std::size_t> (std::min (std::max (k, 0.1 * kFs), static_cast<double> (measured)));
}

// ------------------------------------------------------------------ envelopes and decay

std::array<double, kEnvelopeFrames> earlyEnvelope (std::span<const double> x)
{
    constexpr std::size_t frame = 48;
    std::array<double, kEnvelopeFrames> out {};
    std::array<double, frame> sq {};
    for (std::size_t j = 0; j < kEnvelopeFrames; ++j)
    {
        for (std::size_t i = 0; i < frame; ++i)
        {
            const auto k = j * frame + i;
            sq[i] = k < x.size() ? x[k] * x[k] : 0.0;
        }
        out[j] = mean (sq);
    }
    return out;
}

std::array<double, kEnvelopeFrames> envelopeDb (const std::array<double, kEnvelopeFrames>& power, double refPower)
{
    std::array<double, kEnvelopeFrames> out {};
    for (std::size_t j = 0; j < kEnvelopeFrames; ++j)
        out[j] = 10.0 * std::log10 (std::max (power[j], refPower * 1e-6) / refPower);
    return out;
}

DecayCurve schroederCurve (std::span<const double> x)
{
    DecayCurve curve;
    const auto prepared = isoPrepare (x);
    if (prepared.empty())
        return curve;
    const auto y = broadbandFilter (prepared);
    std::vector<double> e (y.size());
    for (std::size_t i = 0; i < y.size(); ++i)
        e[i] = y[i] * y[i];
    auto s = backwardCumsum (e);
    const auto s0 = s[0];
    for (auto& v : s)
        v = 10.0 * std::log10 (v / s0);
    for (std::size_t k = 0; k < s.size(); k += kCurveStep)
        curve.db.push_back (s[k]);
    curve.t30Fit = t30Regression (s, true);
    return curve;
}

// ------------------------------------------------------------------ numbers row

Numbers numbers (const IsoResult& iso)
{
    return { iso.mid (&IsoBand::t30), iso.mid (&IsoBand::edt), iso.mid (&IsoBand::c50), iso.mid (&IsoBand::c80),
             iso.mid (&IsoBand::d50), iso.mid (&IsoBand::ts), iso.drrDb };
}
} // namespace roommatch::analysis
