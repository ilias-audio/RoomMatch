#include "engines/fdn_b/Design.hpp"

#include <algorithm>
#include <cmath>
#include <complex>
#include <numbers>

#include "dsp/Spectral.hpp"
#include "engines/fdn_b/tables/delays.inc"
#include "engines/fdn_b/tables/early_reflections.inc"
#include "engines/fdn_b/tables/geq.inc"

namespace roommatch::fdnb
{
namespace
{
constexpr double ln10Over20 = std::numbers::ln10 / 20.0;
constexpr int erLength = tables::kErLen;

dsp::Sos normalise (double b0, double b1, double b2, double a0, double a1, double a2)
{
    return { b0 / a0, b1 / a0, b2 / a0, a1 / a0, a2 / a0 };
}

dsp::Sos peak (double wc, double g, double q)
{
    const auto t = std::tan (wc / q / 2.0);
    const auto sg = std::sqrt (g);
    const auto c = std::cos (wc);
    return normalise (sg + g * t, -2.0 * sg * c, sg - g * t, sg + t, -2.0 * sg * c, sg - t);
}

dsp::Sos shelf (double wc, double g, bool high)
{
    const auto t = std::tan (wc / 2.0);
    const auto t2 = t * t;
    const auto g2 = std::sqrt (g);
    const auto g4 = std::pow (g, 0.25);
    const auto r2 = std::numbers::sqrt2;
    const double b[3] { g2 * (g2 * t2 + r2 * t * g4 + 1.0), g2 * (2.0 * g2 * t2 - 2.0), g2 * (g2 * t2 - r2 * t * g4 + 1.0) };
    const double a[3] { g2 + r2 * t * g4 + t2, 2.0 * t2 - 2.0 * g2, g2 - r2 * t * g4 + t2 };

    if (high)   // FLAMO: b, a = a * g, b
        return normalise (a[0] * g, a[1] * g, a[2] * g, b[0], b[1], b[2]);
    return normalise (b[0], b[1], b[2], a[0], a[1], a[2]);
}

double radians (double hz) { return 2.0 * std::numbers::pi * hz / kFs; }
} // namespace

std::array<double, kLines> delayLengths (const Params& p, bool roundDelays)
{
    std::array<double, kLines> d {};
    for (int i = 0; i < kLines; ++i)
    {
        const auto k = static_cast<std::size_t> (i);
        d[k] = tables::kDelays48k[i] * p.size * p.lineScale[k];   // exactly d0 * Size at the model's lineScale 1
        if (d[k] < kMinDelaySamples || d[k] > kMaxDelaySamples)   // never at the model's Size range
            d[k] = std::clamp (d[k], kMinDelaySamples, kMaxDelaySamples);
        if (roundDelays)
            d[static_cast<std::size_t> (i)] = std::nearbyint (d[static_cast<std::size_t> (i)]);  // half to even
    }
    return d;
}

SectionBank geqSections (const std::array<double, kSections>& commandDb)
{
    SectionBank s {};
    const auto gain = [&] (int k) { return std::pow (10.0, commandDb[static_cast<std::size_t> (k)] / 20.0); };
    s[0] = shelf (radians (tables::kShelfHz[0]), gain (0), false);
    for (int k = 0; k < tables::kNumBands; ++k)
        s[static_cast<std::size_t> (k + 1)] = peak (radians (tables::kCentreHz[k]), gain (k + 1), tables::kQ);
    s[kSections - 1] = shelf (radians (tables::kShelfHz[1]), gain (kSections - 1), true);
    return s;
}

std::array<double, kSections> attenuationCommands (const std::array<double, kBands>& rt60, double delay,
                                                   const Options& options)
{
    std::array<double, kBands> slope {};   // dB per sample
    for (int k = 0; k < kBands; ++k)
        slope[static_cast<std::size_t> (k)] = -60.0 / (kFs * rt60[static_cast<std::size_t> (k)]);

    std::array<double, kSections> cmd {};
    for (int s = 0; s < kSections; ++s)
    {
        double acc = 0.0;
        for (int k = 0; k < kBands; ++k)
            acc += slope[static_cast<std::size_t> (k)] * tables::kBandToCmd[s][k];
        cmd[static_cast<std::size_t> (s)] = std::clamp (acc * delay, -60.0, 0.0);
    }

    if (options.shelfGuard)
    {
        // Every peak is 0 dB at DC and Nyquist, so there the loop gain is the shelf's alone.
        const auto low = slope.front() * delay / options.shelfGuardRatio;
        const auto high = slope.back() * delay / options.shelfGuardRatio;
        cmd.front() = std::min (cmd.front(), low);
        cmd.back() = std::min (cmd.back(), high);
    }
    return cmd;
}

Matrix kroneckerMatrix (const std::array<double, 3>& angles)
{
    Matrix u {};
    for (int i = 0; i < kLines; ++i)
        for (int j = 0; j < kLines; ++j)
        {
            double v = 1.0;
            for (int m = 0; m < 3; ++m)   // angle 0 acts on the most significant bit of the line index
            {
                const auto bi = (i >> (2 - m)) & 1, bj = (j >> (2 - m)) & 1;
                const auto c = std::cos (angles[static_cast<std::size_t> (m)]);
                const auto s = std::sin (angles[static_cast<std::size_t> (m)]);
                v *= (bi == 0) ? (bj == 0 ? c : s) : (bj == 0 ? s : -c);
            }
            u[static_cast<std::size_t> (i)][static_cast<std::size_t> (j)] = v;
        }
    return u;
}

std::vector<double> directFir (const Params& p)
{
    const auto n = static_cast<std::size_t> (erLength);
    auto lm = dsp::thirdOctaveInterpDb (p.directEqDb, n, kFs);
    for (auto& v : lm)
        v *= ln10Over20;
    auto h = dsp::minimumPhase (lm, n);
    const auto damping = dsp::onePoleResponse (p.directDamping, n);
    for (std::size_t k = 0; k < h.size(); ++k)
        h[k] *= p.direct * damping[k];
    return dsp::irfft (h, n);
}

std::vector<double> earlyFir (const Params& p, int seed)
{
    const auto* taps = seed == 0 ? tables::kErTapSeed0 : tables::kErTapSeed1;
    const auto* thresholds = seed == 0 ? tables::kErUSeed0 : tables::kErUSeed1;
    const auto* signs = seed == 0 ? tables::kErSignSeed0 : tables::kErSignSeed1;
    constexpr int count = tables::kErCount;

    const auto tOn = p.erOnsetMs * 1e-3;
    const auto decay = p.erDecayMs * 1e-3;
    std::array<double, count> env {}, active {};
    double envSum = 0.0;
    for (int c = 0; c < count; ++c)
    {
        const auto t = taps[c] / kFs;
        const auto onset = 1.0 / (1.0 + std::exp (-(t - tOn) / 3e-4));
        env[static_cast<std::size_t> (c)] = onset * std::exp (-13.8155 * std::max (t - tOn, 0.0) / decay);
        envSum += env[static_cast<std::size_t> (c)];
        const auto lambda = 4.0 * std::numbers::pi * std::pow (tables::kSpeedOfSound, 3) * t * t / p.roomVolumeM3;
        active[static_cast<std::size_t> (c)] = std::clamp (lambda * tables::kErCell / kFs, 1e-3, 1.0);
    }

    const auto scale = std::pow (10.0, p.erLevelDb / 10.0) * p.direct * p.direct / (envSum + 1e-12);
    std::vector<double> x (static_cast<std::size_t> (erLength), 0.0);
    for (int c = 0; c < count; ++c)
    {
        const auto prob = active[static_cast<std::size_t> (c)];
        const auto w = 1.0 / (1.0 + std::exp (-(prob - thresholds[c]) / 0.05));
        const auto amp = signs[c] * w * std::sqrt (std::max (scale * env[static_cast<std::size_t> (c)] / prob, 1e-24));
        x[static_cast<std::size_t> (taps[c])] += amp;
    }

    const auto n = static_cast<std::size_t> (erLength);
    auto spec = dsp::rfft (x, n);
    const auto damping = dsp::onePoleResponse (p.erDamping, n);
    for (std::size_t k = 0; k < spec.size(); ++k)
        spec[k] *= damping[k];
    return dsp::irfft (spec, n);
}

std::vector<double> outputFir (const Params& p, int n)
{
    const auto len = static_cast<std::size_t> (n);
    auto lm = dsp::thirdOctaveInterpDb (p.eq3Db, len, kFs);
    for (auto& v : lm)
        v *= ln10Over20;

    if (p.edgeHz < 20000.0)
    {
        // The band limit: 4th-order Butterworth high-pass at 20 Hz times low-pass at the edge (magnitudes),
        // floored at 1e-6; made minimum-phase together with the EQ (the product of two minimum-phase
        // responses is the minimum-phase response of the summed log magnitudes).
        const auto hi = std::clamp (p.edgeHz, 1000.0, kFs / 2.0);
        for (std::size_t k = 0; k < lm.size(); ++k)
        {
            const auto f = std::max (static_cast<double> (k) * kFs / static_cast<double> (len), 0.1);
            const auto mag = 1.0 / std::sqrt (1.0 + std::pow (20.0 / f, 8)) / std::sqrt (1.0 + std::pow (f / hi, 8));
            lm[k] += std::log (std::max (mag, 1e-6));
        }
    }
    return dsp::irfft (dsp::minimumPhase (lm, len), len);
}
} // namespace roommatch::fdnb
