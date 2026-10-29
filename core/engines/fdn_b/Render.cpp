#include "engines/fdn_b/Render.hpp"

#include <cmath>
#include <numeric>

#include "dsp/Biquad.hpp"
#include "dsp/Fft.hpp"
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

std::vector<double> renderImpulse (const Params& p, const Options& o, int length, bool circular)
{
    auto y = loopImpulse (p, o, length);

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
