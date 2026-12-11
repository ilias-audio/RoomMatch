#include "engines/fdn_b/Render.hpp"

#include <algorithm>
#include <cmath>
#include <complex>
#include <numbers>
#include <numeric>

#include "dsp/Biquad.hpp"
#include "dsp/Fft.hpp"
#include "dsp/Spectral.hpp"
#include "engines/fdn_b/Design.hpp"

namespace roommatch::fdnb
{
std::vector<double> loopImpulse (const Params& p, const Options& o, int length)
{
    const auto delays = delayLengths (p, true);
    const auto u = kroneckerMatrix (p.diffusion);
    const auto outScale = 1.0 / std::sqrt (static_cast<double> (kLines));

    std::array<SectionBank, kLines> sections {};
    std::array<std::array<dsp::BiquadState, kSections>, kLines> states {};
    std::array<std::vector<double>, kLines> lines {};
    std::array<std::size_t, kLines> pos {};
    for (std::size_t i = 0; i < kLines; ++i)
    {
        sections[i] = geqSections (attenuationCommands (p.rt60, delays[i], o));
        lines[i].assign (static_cast<std::size_t> (delays[i]), 0.0);
    }

    std::vector<double> y (static_cast<std::size_t> (length), 0.0);
    std::array<double, kLines> s {};
    for (std::size_t n = 0; n < y.size(); ++n)
    {
        const auto x = n == 0 ? 1.0 : 0.0;
        double out = 0.0;
        for (std::size_t i = 0; i < kLines; ++i)
        {
            auto w = lines[i][pos[i]];                 // written delays[i] samples ago
            for (std::size_t k = 0; k < kSections; ++k)
                w = states[i][k].tick (sections[i][k], w);
            s[i] = w;
            out += p.outGains[i] * w;
        }
        y[n] = out * outScale;

        for (std::size_t i = 0; i < kLines; ++i)
        {
            double v = p.inGains[i] * x;
            for (std::size_t j = 0; j < kLines; ++j)
                v += u[i][j] * s[j];
            lines[i][pos[i]] = v;
            pos[i] = (pos[i] + 1) % lines[i].size();
        }
    }
    return y;
}

PartEnergies partEnergies (const Params& p, const std::vector<double>& loop)
{
    const auto direct = directFir (p);
    const auto early = earlyFir (p, 0);
    const auto n = dsp::fastLength (std::max ({ loop.size(), direct.size(), early.size(), std::size_t { 2 } }));
    const auto bins = n / 2 + 1;

    // The output EQ and band limit as outputFir designs them, and the tone EQ's sections: magnitudes squared.
    const auto outDb = dsp::thirdOctaveInterpDb (p.eq3Db, n, kFs);
    const auto tone = geqSections (p.toneDb);
    std::vector<double> out2 (bins), tone2 (bins);
    for (std::size_t k = 0; k < bins; ++k)
    {
        const auto f = std::max (static_cast<double> (k) * kFs / static_cast<double> (n), 0.1);
        auto g2 = std::pow (10.0, outDb[k] / 10.0);
        if (p.edgeHz < 20000.0)
        {
            const auto hi = std::clamp (p.edgeHz, 1000.0, kFs / 2.0);
            const auto mag = std::max (1.0 / std::sqrt (1.0 + std::pow (20.0 / f, 8)) / std::sqrt (1.0 + std::pow (f / hi, 8)), 1e-6);
            g2 *= mag * mag;
        }
        out2[k] = g2;

        const auto z1 = std::polar (1.0, -2.0 * std::numbers::pi * static_cast<double> (k) / static_cast<double> (n));
        const auto z2 = z1 * z1;
        double t2 = 1.0;
        for (const auto& sec : tone)
            t2 *= std::norm ((sec.b0 + sec.b1 * z1 + sec.b2 * z2) / (1.0 + sec.a1 * z1 + sec.a2 * z2));
        tone2[k] = t2;
    }

    // Parseval on an rfft grid: the bins strictly between DC and Nyquist stand for two.
    const auto energy = [&] (const std::vector<double>& x, bool throughTone) {
        const auto spectrum = dsp::rfft (x, n);
        double sum = 0.0;
        for (std::size_t k = 0; k < bins; ++k)
        {
            const auto weight = k == 0 || (n % 2 == 0 && k == bins - 1) ? 1.0 : 2.0;
            sum += weight * std::norm (spectrum[k]) * out2[k] * (throughTone ? tone2[k] : 1.0);
        }
        return sum / static_cast<double> (n);
    };
    return { energy (direct, false), energy (early, true), energy (loop, true) };
}

std::vector<double> renderImpulse (const Params& p, const Options& o, int length, bool circular, PartEnergies* parts)
{
    auto y = loopImpulse (p, o, length);
    if (parts != nullptr)
        *parts = partEnergies (p, y);

    const auto early = earlyFir (p, 0);
    for (std::size_t n = 0; n < early.size() && n < y.size(); ++n)
        y[n] += early[n];

    const auto tone = geqSections (p.toneDb);
    std::array<dsp::BiquadState, kSections> toneState {};
    for (auto& v : y)
        for (std::size_t k = 0; k < kSections; ++k)
            v = toneState[k].tick (tone[k], v);

    const auto direct = directFir (p);
    for (std::size_t n = 0; n < direct.size() && n < y.size(); ++n)
        y[n] += direct[n];

    const auto full = dsp::convolve (y, outputFir (p));
    const auto tau = static_cast<long> (std::nearbyint (p.predelay));   // half to even, as the model

    if (circular)
    {
        std::vector<double> folded (kIrLength, 0.0);
        for (std::size_t n = 0; n < full.size(); ++n)
            folded[(n + static_cast<std::size_t> (tau)) % kIrLength] += full[n];
        return folded;
    }

    std::vector<double> out (static_cast<std::size_t> (length), 0.0);
    for (std::size_t n = 0; n + static_cast<std::size_t> (tau) < out.size() && n < full.size(); ++n)
        out[n + static_cast<std::size_t> (tau)] = full[n];
    return out;
}
} // namespace roommatch::fdnb
