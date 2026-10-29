#include "engines/fdn_b/FineTune.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

#include "analysis/FineTune.hpp"
#include "analysis/Iso.hpp"
#include "engines/fdn_b/Render.hpp"

namespace roommatch::fdnb
{
namespace
{
constexpr int kDecayPasses = 1, kTonePasses = 2;
// The research code's 4 s render is circular: the reverb's whole tail folds into it. Three 4 s periods of the loop,
// folded, hold every decay the bounds allow (3.964 s) to about -180 dB; one period left St Paul's colour 0.007 dB off.
constexpr int kRenderPeriods = 3;
constexpr std::size_t kMeasured = kFineTuneBandsHz.size();

double norm (const std::array<double, kLines>& v)
{
    auto s = 0.0;
    for (const auto x : v)
        s += x * x;
    return std::sqrt (s);
}

/** The output gains at a raw log level. The level is a sum the passes keep adding to, clamped only where it is read,
    so a pass that pushes it past a bound is remembered (as the research code's raw parameter). */
void setLevel (Params& p, double outLog, const FineTuneBounds& b)
{
    const auto n = norm (p.outGains);
    const auto g = std::exp (std::clamp (outLog, b.outLogMin, b.outLogMax));
    for (auto& v : p.outGains)
        v = v / n * g;
}

/** real_rir_eval.measured_rt60 with its "copy" rule: the measured octave T30 become the 9 decay knobs. Invalid octaves
    are interpolated in log T30 over log2 frequency, constant beyond the valid ones (np.interp); 62.5 Hz takes 125 Hz
    and 16 kHz takes 8 kHz; with no valid octave the network's knobs stay. */
std::array<double, kBands> measuredRt60 (const std::array<double, kMeasured>& t30, const std::array<double, kBands>& fallback)
{
    std::vector<double> xs, ys;
    for (std::size_t k = 0; k < kMeasured; ++k)
        if (std::isfinite (t30[k]))
        {
            xs.push_back (std::log2 (kFineTuneBandsHz[k]));
            ys.push_back (std::log (t30[k]));
        }
    if (xs.empty())
        return fallback;

    std::array<double, kMeasured> v {};
    for (std::size_t k = 0; k < kMeasured; ++k)
    {
        const auto x = std::log2 (kFineTuneBandsHz[k]);
        auto y = ys.back();
        if (x <= xs.front())
            y = ys.front();
        else
            for (std::size_t j = 0; j + 1 < xs.size(); ++j)
                if (x <= xs[j + 1])
                {
                    y = ys[j] + (x - xs[j]) * (ys[j + 1] - ys[j]) / (xs[j + 1] - xs[j]);
                    break;
                }
        v[k] = std::exp (y);
    }
    std::array<double, kBands> out {};
    out[0] = v[0];
    for (std::size_t k = 0; k < kMeasured; ++k)
        out[k + 1] = v[k];
    out[kBands - 1] = v[kMeasured - 1];
    return out;
}
} // namespace

FineTuneMeasurement measureTarget (const std::vector<double>& target, double isoScale)
{
    auto x = target;
    for (auto& v : x)
        v *= isoScale;
    const auto iso = analysis::analyseIso (x);

    FineTuneMeasurement m;
    for (std::size_t k = 0; k < kMeasured; ++k)
    {
        const auto& t = iso.bands[k + 1].t30;   // the analysis's octaves run from 63 Hz
        m.t30[k] = t.valid && std::isfinite (t.value) ? t.value : std::numeric_limits<double>::quiet_NaN();
    }
    const auto end = iso.bands[analysis::kBroadband].intersectionS;
    m.tEndS = std::isfinite (end) ? end : static_cast<double> (target.size()) / kFs;
    return m;
}

FineTuneResult fineTune (const Params& network, const std::vector<double>& target, const FineTuneMeasurement& m,
                         const FineTuneBounds& b, const Options& options)
{
    // The start: the network's knobs, read through the research code's raw-space bounds, with the measured decay.
    auto k = network;
    for (auto& t : k.toneDb)
        t = std::clamp (t, -b.toneDb, b.toneDb);
    auto outLog = std::log (norm (network.outGains));
    setLevel (k, outLog, b);
    k.rt60 = measuredRt60 (m.t30, network.rt60);
    for (auto& t : k.rt60)
        t = std::clamp (t, b.rt60Min, b.rt60Max);

    FineTuneResult result;
    result.start = k;
    const auto render = [&] { return renderImpulse (k, options, kRenderPeriods * kIrLength, true); };

    // Decay: each knob x the measured over the rendered Schroeder T30 of its octave (62.5 Hz with 125 Hz, 16 kHz with
    // 8 kHz).
    for (int i = 0; i < kDecayPasses; ++i)
    {
        FineTunePass pass;
        pass.decay = true;
        const auto rendered = analysis::schroederT30 (render(), kFineTuneBandsHz);
        for (std::size_t j = 0; j < kMeasured; ++j)
        {
            pass.renderedT30[j] = rendered[j];
            const auto ratio = m.t30[j] / rendered[j];
            pass.ratio[j] = std::clamp (std::isfinite (ratio) && ratio > 0.0 ? ratio : 1.0, b.ratioMin, b.ratioMax);
        }
        for (std::size_t q = 0; q < kBands; ++q)
            k.rt60[q] = std::clamp (k.rt60[q] * pass.ratio[std::clamp<std::size_t> (q, 1, kMeasured) - 1], b.rt60Min, b.rt60Max);
        pass.after = k;
        pass.outLogAfter = outLog;
        result.passes.push_back (pass);
    }

    // Tone: the late part's level moves the output gains; its colour (a share of it) the output EQ, and the same
    // change comes back out of the direct EQ so the direct sound keeps its colour.
    for (int i = 0; i < kTonePasses; ++i)
    {
        FineTunePass pass;
        pass.decay = false;
        const auto c = analysis::lateToneCorrection (target, render(), m.tEndS, k.edgeHz);
        pass.levelDb = c.levelDb;
        pass.colourDb = c.bandDb;
        outLog += c.levelDb * std::log (10.0) / 20.0;
        setLevel (k, outLog, b);
        for (std::size_t q = 0; q < kThird; ++q)
        {
            const auto d = b.colourGain * c.bandDb[q];
            k.eq3Db[q] = std::clamp (k.eq3Db[q] + d, -b.eqDb, b.eqDb);
            k.directEqDb[q] = std::clamp (k.directEqDb[q] - d, -b.eqDb, b.eqDb);
        }
        pass.after = k;
        pass.outLogAfter = outLog;
        result.passes.push_back (pass);
    }
    result.knobs = k;
    return result;
}
} // namespace roommatch::fdnb
