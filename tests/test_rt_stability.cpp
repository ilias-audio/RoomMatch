// The streaming reverb under stress (plan test C5): random parameter sets, the longest decays at the shortest
// delays, and Size moving while audio runs.
#include <doctest.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <numbers>
#include <random>
#include <string>
#include <vector>

#include "engines/fdn_b/Processor.hpp"
#include "test_rt_common.hpp"

using roommatch::dsp::Sos;
using roommatch::fdnb::Options;
using roommatch::fdnb::Params;
using roommatch::fdnb::Processor;

namespace
{
constexpr double kCalibration = 7.68;   // ~1 / sqrt(e_train): the bundle's gains are the network's times this

Params networkCase() { return rmtest::paramsFrom (rmtest::readCase (rmtest::fs::path (RM_GOLDEN_DIR) / "engine" / "net_ir_r05")); }

/** A cascade of sections run sample by sample, keeping its state between calls. */
struct Filter
{
    std::vector<Sos> sections;
    std::vector<roommatch::dsp::BiquadState> state = std::vector<roommatch::dsp::BiquadState> (sections.size());

    double operator() (double v)
    {
        for (std::size_t k = 0; k < sections.size(); ++k)
            v = state[k].tick (sections[k], v);
        return v;
    }
};

std::vector<Sos> octaveBand (double fc)
{
    auto s = rmtest::butterworth (fc / std::numbers::sqrt2, 4, true);
    const auto lp = rmtest::butterworth (fc * std::numbers::sqrt2, 4, false);
    s.insert (s.end(), lp.begin(), lp.end());
    return s;
}

/** Runs x through a processor in blocks of `every` samples; `change` may send new parameters before each block. */
std::vector<float> run (const std::vector<float>& x, const Params& p, const Options& o, std::size_t every,
                        const std::function<void (Processor&, std::size_t)>& change = {})
{
    Processor proc;
    proc.prepare (static_cast<int> (every));
    proc.setParams (p, o, 0.0, 0);
    std::vector<float> left (x.size()), right (x.size());
    for (std::size_t i = 0; i < x.size(); i += every)
    {
        if (change)
            change (proc, i);
        const auto n = std::min (every, x.size() - i);
        proc.process (x.data() + i, left.data() + i, right.data() + i, static_cast<int> (n));
    }
    return left;
}

bool allFinite (const std::vector<float>& y)
{
    return std::all_of (y.begin(), y.end(), [] (float v) { return std::isfinite (v); });
}
} // namespace

TEST_CASE ("C5a 10k random parameter sets, extremes included: every output is finite")
{
    std::mt19937 rng (2026);
    std::uniform_real_distribution<double> u (0.0, 1.0);
    const auto pick = [&] (double lo, double hi) {   // a quarter of the draws at an end of the range
        const auto r = u (rng);
        return r < 0.125 ? lo : r < 0.25 ? hi : lo + (hi - lo) * u (rng);
    };
    const auto pickLog = [&] (double lo, double hi) { return std::exp (pick (std::log (lo), std::log (hi))); };
    const auto direction = [&] {
        std::normal_distribution<double> g;
        std::array<double, roommatch::fdnb::kLines> v {};
        double norm = 0.0;
        for (auto& e : v)
        {
            e = g (rng);
            norm += e * e;
        }
        for (auto& e : v)
            e /= std::sqrt (norm);
        return v;
    };

    // Ranges: the network's (gains in calibrated units) widened by the controls (Decay 0.05-20 s, Size 0.33-3, tone
    // and EQ +-24 dB, width 0-100 %, pre-delay 0-250 ms); the stat early-reflection decay range is the wider one.
    auto p = networkCase();
    Processor proc;
    proc.prepare (256);
    std::vector<float> x (256), left (256), right (256);
    long bad = 0, sets = 0, held = 0, growing = 0;
    for (int k = 0; k < 10000; ++k)
    {
        p.inGains = direction();
        const auto c = direction();
        const auto level = pickLog (0.0498 * kCalibration, 20.1 * kCalibration);
        for (std::size_t i = 0; i < c.size(); ++i)
            p.outGains[i] = c[i] * level;
        for (auto& t : p.rt60)
            t = pickLog (0.05, 20.0);
        for (auto& g : p.toneDb)
            g = pick (-24.0, 24.0);
        p.direct = pickLog (1e-3 * kCalibration, 10.0 * kCalibration);
        p.size = pick (Processor::kMinSize, Processor::kMaxSize);
        for (auto& a : p.diffusion)
            a = pick (-std::numbers::pi, std::numbers::pi);
        p.predelay = pick (0.0, 480.0);
        if (k % 50 == 0)   // each FIR knob change costs 192000-point designs, so these move on every 50th set
        {
            p.directDamping = pick (0.0, 0.9);
            for (auto& g : p.directEqDb)
                g = pick (-24.0, 24.0);
            p.erOnsetMs = pick (1.0, 10.0);
            p.erLevelDb = pick (-30.0, 10.0);
            p.erDecayMs = pickLog (9.04, 358.0);
            p.roomVolumeM3 = pickLog (9.96, 4017.0);
            p.erDamping = pick (0.0, 0.95);
            for (auto& g : p.eq3Db)
                g = pick (-24.0, 24.0);
            p.edgeHz = pick (1000.0, 23000.0);
        }
        Options o;
        o.roundDelays = u (rng) < 0.5;
        o.shelfGuard = u (rng) < 0.8;
        // Every 100th set is held for 2 s from a fresh start, so it plays at its own values at once (the others glide
        // toward theirs for one block): an impulse in, and its energy must not grow from 0.5-1 s to 1.5-2 s.
        const auto hold = k % 100 == 99;
        if (hold)
            proc.prepare (256);
        proc.setParams (p, o, pick (0.0, 1.0), static_cast<int> (pick (0.0, 12000.0)));
        ++sets;

        // Full-scale noise, an impulse or silence.
        const auto kind = hold ? 1 : k % 3;
        for (auto& v : x)
            v = kind == 0 ? static_cast<float> (2.0 * u (rng) - 1.0) : 0.0f;
        if (kind == 1)
            x[0] = 1.0f;
        double first = 0.0, last = 0.0;
        for (std::size_t b = 0; b < (hold ? 375u : 1u); ++b)
        {
            proc.process (x.data(), left.data(), right.data(), 256);
            x[0] = 0.0f;
            for (std::size_t i = 0; i < left.size(); ++i)
            {
                bad += ! std::isfinite (left[i]) || ! std::isfinite (right[i]);
                const auto t = b * 256 + i;
                const auto e = static_cast<double> (left[i]) * left[i] + static_cast<double> (right[i]) * right[i];
                first += t >= 24000 && t < 48000 ? e : 0.0;
                last += t >= 72000 && t < 96000 ? e : 0.0;
            }
        }
        if (hold)
        {
            ++held;
            growing += ! (last <= 1.01 * first + 1e-20);   // NaN counts as growing
        }
    }
    MESSAGE ("C5a: " << sets << " random sets, " << bad << " non-finite output samples; " << held
                     << " held sets, " << growing << " with energy growing");
    CHECK (bad == 0);
    CHECK (growing == 0);
}

TEST_CASE ("C5b every band at 15.9 s with Size 0.5..0.67 for 60 s, shelf guard on: DC and 63 Hz keep decaying")
{
    auto p = networkCase();
    for (auto& t : p.rt60)
        t = 3.964 * 4.0;   // the network's longest decay times the Decay control's x4
    const Options o;       // shelf guard on, rounded delays
    constexpr std::size_t kSeconds = 60, kWindow = 5 * 48000, kBlockSize = 4800;
    for (const double size : { 0.5, 0.58, 0.67 })
    {
        CAPTURE (size);
        p.size = size;
        Processor proc;
        proc.prepare (static_cast<int> (kBlockSize));
        proc.setParams (p, o, 0.0, 0);
        Filter dc { rmtest::butterworth (20.0, 4, false) }, band { octaveBand (63.0) };
        std::vector<float> x (kBlockSize, 0.0f), left (kBlockSize), right (kBlockSize);
        x[0] = 1.0f;
        std::vector<double> eDc (kSeconds * 48000 / kWindow, 0.0), eBand (eDc.size(), 0.0);
        long nonFinite = 0;
        for (std::size_t i = 0; i < kSeconds * 48000; i += kBlockSize)
        {
            proc.process (x.data(), left.data(), right.data(), static_cast<int> (kBlockSize));
            x[0] = 0.0f;
            nonFinite += ! allFinite (left);
            for (std::size_t j = 0; j < kBlockSize; ++j)
            {
                const auto a = dc (left[j]), b = band (left[j]);
                eDc[(i + j) / kWindow] += a * a;
                eBand[(i + j) / kWindow] += b * b;
            }
        }
        std::vector<double> stepDc, stepBand;   // dB from one 5 s window to the next
        for (std::size_t w = 1; w < eDc.size(); ++w)
        {
            stepDc.push_back (10.0 * std::log10 (eDc[w] / eDc[w - 1]));
            stepBand.push_back (10.0 * std::log10 (eBand[w] / eBand[w - 1]));
        }
        MESSAGE ("C5b Size " << size << ": DC (< 20 Hz) energy change per 5 s (dB) " << rmtest::join (stepDc, 3)
                             << "; 63 Hz octave " << rmtest::join (stepBand, 3));
        // Keeps decaying: every window at least 3 dB below the one before (the guard bounds DC at a third of the
        // 62.5 Hz band's rate, 6.3 dB per window; the band itself is set to 18.9 dB per window).
        REQUIRE (nonFinite == 0);
        const auto decaying = [] (const std::vector<double>& steps) {
            return std::all_of (steps.begin(), steps.end(), [] (double d) { return d < -3.0; });   // false on NaN
        };
        CHECK (decaying (stepDc));
        CHECK (decaying (stepBand));
    }
}

TEST_CASE ("C5c Size swept while running: no step above -60 dBFS; the 8 kHz octave within 2 dB of the static level")
{
    auto p = networkCase();
    for (auto& t : p.rt60)
        t = 3.964;   // the network's longest decay: the least loss per pass, so interpolation loss shows most
    p.size = 1.0;
    constexpr std::size_t kRate = 48000, kEvery = 480;   // new parameters every 10 ms, as a control moves
    const std::size_t n = 12 * kRate;
    const auto sizeAt = [] (std::size_t i) {
        const auto t = static_cast<double> (i) / kRate;
        if (t < 2.0)
            return 1.0;
        if (t < 6.0)
            return 1.0 + 0.3 * std::sin (2.0 * std::numbers::pi * (t - 2.0) / 4.0);   // sweeps up to 0.47 per second
        if (t < 7.0)
            return 1.45;   // jumps: the slew limit takes over
        if (t < 8.5)
            return 0.7;
        return 1.0;        // then settling on the resting delays
    };

    for (const bool round : { true, false })
    {
        CAPTURE (round);
        Options o;
        o.roundDelays = round;

        // Steps: low-passed noise in, so the output has nothing above 12 kHz unless something jumps.
        const auto noise = rmtest::uniformNoise (n, 51, 0.17);
        const auto x = rmtest::toFloat (rmtest::filtered (noise, rmtest::butterworth (2000.0, 8, false)));
        const auto statik = run (x, p, o, kEvery);
        const auto swept = run (x, p, o, kEvery, [&] (Processor& proc, std::size_t i) {
            auto q = p;
            q.size = sizeAt (i);
            proc.setParams (q, o, 0.0, 0);
        });
        REQUIRE (allFinite (statik));
        REQUIRE (allFinite (swept));
        const auto hp = rmtest::butterworth (12000.0, 8, true);
        const auto peak = [&] (const std::vector<float>& y) {
            double m = 0.0;
            for (const auto v : rmtest::filtered (y, hp))
                m = std::max (m, std::abs (v));
            return 20.0 * std::log10 (m);
        };
        double rms = 0.0;
        for (const auto v : statik)
            rms += static_cast<double> (v) * v;
        rms = 10.0 * std::log10 (rms / static_cast<double> (n));
        const auto stepDb = peak (swept);
        MESSAGE ("C5c " << std::string (round ? "rounded" : "Thiran") << ": output " << rms << " dBFS RMS; above 12 kHz, peak "
                        << peak (statik) << " dBFS static, " << stepDb << " dBFS while Size moves");
        CHECK (stepDb < -60.0);

        // Octave levels: the late reverb alone (Size moves neither the direct sound nor the early reflections, which
        // scale with the direct gain), window by window against static runs at the Sizes swept through. 1 and 4 kHz
        // are reported to show where a change comes from; 8 kHz is the check.
        auto late = p;
        late.direct = 0.0;
        const auto white = rmtest::toFloat (rmtest::uniformNoise (n, 52, 0.17));
        const double sizes[] { 0.85, 1.0, 1.15 };
        std::vector<std::vector<float>> statics;
        for (const auto s : sizes)
        {
            auto q = late;
            q.size = s;
            statics.push_back (run (white, q, o, kEvery));
        }
        const auto sweepAt = [] (std::size_t i) {
            const auto t = static_cast<double> (i) / kRate;
            return t < 2.0 ? 1.0 : 1.0 + 0.15 * std::sin (2.0 * std::numbers::pi * (t - 2.0) / 3.0);
        };
        const auto y = run (white, late, o, kEvery, [&] (Processor& proc, std::size_t i) {
            auto q = late;
            q.size = sweepAt (i);
            proc.setParams (q, o, 0.0, 0);
        });
        REQUIRE (allFinite (y));
        for (const auto& st : statics)
            REQUIRE (allFinite (st));
        for (const double fc : { 1000.0, 4000.0, 8000.0 })
        {
            const auto band = octaveBand (fc);
            double levels[3] {};
            for (std::size_t k = 0; k < 3; ++k)
            {
                const auto f = rmtest::filtered (statics[k], band);
                double e = 0.0;
                for (auto i = 2 * kRate; i < n; ++i)
                    e += f[i] * f[i];
                levels[k] = 10.0 * std::log10 (e / static_cast<double> (n - 2 * kRate));
            }
            const auto f = rmtest::filtered (y, band);
            double worst = 0.0, mean = 0.0;
            int windows = 0;
            for (std::size_t w = 5 * kRate / 2; w + kRate / 4 <= n; w += kRate / 4)
            {
                double e = 0.0, s = 0.0;
                for (auto i = w; i < w + kRate / 4; ++i)
                {
                    e += f[i] * f[i];
                    s += sweepAt (i);
                }
                s /= static_cast<double> (kRate / 4);
                // static level at the window's mean Size: piecewise linear in log Size through the three static runs
                const auto ls = std::log (s);
                const auto k = ls < std::log (sizes[1]) ? 0 : 1;
                const auto a = (ls - std::log (sizes[k])) / (std::log (sizes[k + 1]) - std::log (sizes[k]));
                const auto want = levels[k] + a * (levels[k + 1] - levels[k]);
                const auto dev = 10.0 * std::log10 (e / static_cast<double> (kRate / 4)) - want;
                worst = std::max (worst, std::abs (dev));
                mean += dev;
                ++windows;
            }
            mean /= windows;
            MESSAGE ("C5c " << std::string (round ? "rounded" : "Thiran") << ": " << fc << " Hz octave static levels " << levels[0]
                            << " / " << levels[1] << " / " << levels[2] << " dB at Size 0.85 / 1 / 1.15; while sweeping, mean change "
                            << mean << " dB, largest window deviation " << worst << " dB");
            if (fc == 8000.0)
                CHECK (worst <= 2.0);
        }
    }
}
