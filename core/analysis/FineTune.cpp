#include "analysis/FineTune.hpp"

#include <algorithm>
#include <cmath>

#include "analysis/Numeric.hpp"
#include "dsp/Fft.hpp"
#include "engines/fdn_b/tables/third_octave.inc"

#if defined(__clang__)
#pragma clang fp contract(off)   // round like the reference (see Numeric.cpp)
#endif

namespace roommatch::analysis
{
std::vector<double> schroederT30 (std::span<const double> x, std::span<const double> bandsHz)
{
    // Zero-padded to 2n: a band-pass rings, and without padding its tail wraps round and lifts the decay's end.
    const auto n = x.size();
    const auto spec = dsp::rfft ({ x.begin(), x.end() }, 2 * n);
    std::vector<double> t (n);
    for (std::size_t i = 0; i < n; ++i)
        t[i] = static_cast<double> (i) / kFs;

    std::vector<double> out;
    for (const auto fc : bandsHz)
    {
        const auto lo = fc / std::pow (2.0, 0.5), hi = fc * std::pow (2.0, 0.5);
        auto band = spec;
        for (std::size_t k = 0; k < band.size(); ++k)
        {
            const auto f = std::max (rfftHz (k, 2 * n), 1e-3);
            band[k] *= (1.0 / std::sqrt (1.0 + std::pow (lo / f, 8))) * (1.0 / std::sqrt (1.0 + std::pow (f / hi, 8)));
        }
        const auto y = dsp::irfft (band, 2 * n);

        std::vector<double> db (n);
        double acc = 0.0;
        for (auto i = n; i-- > 0;)
        {
            acc += y[i] * y[i];
            db[i] = acc;
        }
        const auto e0 = std::max (db[0], 1e-30);
        for (auto& v : db)
            v = 10.0 * std::log10 (v / e0 + 1e-30);

        // Least squares over every sample in [-35, -5] dB (two crossing times are unstable when the direct
        // sound dominates a band's first drop).
        double count = 0.0, st = 0.0, sd = 0.0;
        for (std::size_t i = 0; i < n; ++i)
            if (db[i] <= -5.0 && db[i] >= -35.0)
            {
                count += 1.0;
                st += t[i];
                sd += db[i];
            }
        count = std::max (count, 2.0);
        const auto tm = st / count, dm = sd / count;
        double cov = 0.0, var = 0.0;
        for (std::size_t i = 0; i < n; ++i)
            if (db[i] <= -5.0 && db[i] >= -35.0)
            {
                cov += (t[i] - tm) * (db[i] - dm);
                var += (t[i] - tm) * (t[i] - tm);
            }
        const auto slope = cov / std::max (var, 1e-12);
        out.push_back (slope < 0.0 ? -60.0 / slope : kNan);
    }
    return out;
}

ToneCorrection lateToneCorrection (std::span<const double> target, std::span<const double> render, double tEndS,
                                   double edgeHz)
{
    namespace tables = roommatch::fdnb::tables;
    const auto len = static_cast<long long> (target.size());
    const auto p = static_cast<long long> (peakIndex (target, 480));
    const auto w0 = p + static_cast<long long> (0.05 * kFs);
    const auto end = std::isfinite (tEndS) ? static_cast<long long> (tEndS * kFs) : len;
    const auto w1 = std::max (w0 + static_cast<long long> (0.1 * kFs), std::min (len, end));
    std::size_t nf = 1;
    while (nf < static_cast<std::size_t> (w1 - w0))
        nf *= 2;

    const auto bands = [&] (std::span<const double> y) {
        const auto a = std::min (static_cast<std::size_t> (w0), y.size());
        const auto b = std::min (static_cast<std::size_t> (w1), y.size());
        const auto spec = dsp::rfft ({ y.begin() + static_cast<long> (a), y.begin() + static_cast<long> (b) }, nf);
        std::vector<double> pw (spec.size());
        for (std::size_t k = 0; k < spec.size(); ++k)
            pw[k] = power (spec[k]);
        return bandSums (pw, nf, tables::kThirdOctaveHz, std::pow (2.0, -1.0 / 6.0), std::pow (2.0, 1.0 / 6.0));
    };
    const auto et = bands (target), er = bands (render);

    // broadband level over the knots from 200 Hz (the first is 250 Hz) to 8 kHz
    std::vector<double> midT, midR;
    for (std::size_t k = 0; k < et.size(); ++k)
        if (tables::kThirdOctaveHz[k] >= 200.0 && tables::kThirdOctaveHz[k] <= 8000.0)
        {
            midT.push_back (et[k]);
            midR.push_back (er[k]);
        }
    ToneCorrection c;
    c.levelDb = 10.0 * std::log10 (pairwiseSum (midT) / std::max (pairwiseSum (midR), 1e-30));
    const auto strongest = *std::max_element (et.begin(), et.end());
    for (std::size_t k = 0; k < et.size(); ++k)
    {
        const auto ok = et[k] > strongest * 1e-6 && er[k] > 0.0 && tables::kThirdOctaveHz[k] < edgeHz;
        const auto d = ok ? 10.0 * std::log10 (std::max (et[k], 1e-30) / std::max (er[k], 1e-30)) - c.levelDb : 0.0;
        c.bandDb[k] = std::clamp (d, -6.0, 6.0);
    }
    return c;
}
} // namespace roommatch::analysis
