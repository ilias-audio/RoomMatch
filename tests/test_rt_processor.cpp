// The streaming reverb (engine fdn-b): output FIR length, parity with the offline render (P1), Round delays off
// against the model's fractional Size, host block sizes (R3) and stereo width.
#include <doctest.h>

#include <cmath>
#include <limits>
#include <random>
#include <string>
#include <vector>

#include "dsp/Fft.hpp"
#include "engines/fdn_b/Controls.hpp"
#include "engines/fdn_b/Design.hpp"
#include "engines/fdn_b/Processor.hpp"
#include "engines/fdn_b/Render.hpp"
#include "test_rt_common.hpp"

using roommatch::fdnb::kIrLength;
using roommatch::fdnb::kOutputTaps;
using roommatch::fdnb::Options;
using roommatch::fdnb::Params;
using roommatch::fdnb::Processor;

namespace
{
struct Stereo
{
    std::vector<float> left, right;
};

/** Runs `x` through a fresh processor in host blocks of `block` samples. */
Stereo render (const std::vector<float>& x, const Params& p, const Options& o, double width = 0.0, int extra = 0, int block = 256,
               bool modelDirect = true)
{
    Processor proc;
    proc.prepare (block);
    proc.setParams (p, o, width, extra, modelDirect);
    Stereo y { std::vector<float> (x.size()), std::vector<float> (x.size()) };
    for (std::size_t i = 0; i < x.size(); i += static_cast<std::size_t> (block))
    {
        const auto n = std::min (x.size() - i, static_cast<std::size_t> (block));
        proc.process (x.data() + i, y.left.data() + i, y.right.data() + i, static_cast<int> (n));
    }
    return y;
}

std::vector<float> impulse (std::size_t n)
{
    std::vector<float> x (n, 0.0f);
    x[0] = 1.0f;
    return x;
}

/** The offline render with the real-time engine's output FIR: renderImpulse with a flat output stage, then the
    truncated FIR (every stage is linear and time-invariant, so the output stage commutes with the pre-delay). */
std::vector<double> offline (const Params& p, const Options& o, std::size_t length)
{
    auto flat = p;
    flat.eq3Db = {};
    flat.edgeHz = 23000.0;
    const auto delta = roommatch::fdnb::outputFir (flat);
    double off = std::abs (delta[0] - 1.0);
    for (std::size_t i = 1; i < delta.size(); ++i)
        off = std::max (off, std::abs (delta[i]));
    REQUIRE (off < 1e-12);   // a flat output stage is a unit impulse

    const auto h = roommatch::fdnb::realtimeOutputFir (p);
    auto y = roommatch::dsp::convolve (roommatch::fdnb::renderImpulse (flat, o, static_cast<int> (length), false), h);
    y.resize (length);
    return y;
}

Params alternatingEq (double sign, double edgeHz)
{
    Params p;
    for (std::size_t i = 0; i < p.eq3Db.size(); ++i)
        p.eq3Db[i] = sign * (i % 2 == 0 ? 12.0 : -12.0);
    p.edgeHz = edgeHz;
    return p;
}
} // namespace

TEST_CASE ("output FIR truncation: the energy past kOutputTaps is below -90 dB")
{
    std::vector<std::pair<std::string, Params>> designs;
    for (const auto& dir : rmtest::engineCases())
        designs.emplace_back (dir.filename().string(), rmtest::paramsFrom (rmtest::readCase (dir)));
    for (const double edge : { 23000.0, 16000.0, 12500.0, 10000.0, 8000.0, 6300.0, 5000.0, 4000.0, 3150.0, 2500.0, 2000.0,
                               1600.0, 1250.0, 1000.0 })
        for (const double sign : { 1.0, -1.0 })
            designs.emplace_back ("alternating " + std::string (sign > 0 ? "+12/-12" : "-12/+12") + " dB, edge "
                                      + std::to_string (static_cast<int> (edge)) + " Hz",
                                  alternatingEq (sign, edge));
    REQUIRE (designs.size() > 28);   // the 28 alternating EQs and at least one golden case

    double worst = -std::numeric_limits<double>::infinity();
    std::size_t longest = 0;
    for (const auto& [name, p] : designs)
    {
        const auto h = roommatch::fdnb::outputFir (p);
        std::vector<double> beyond (h.size() + 1, 0.0);   // energy from tap i on
        for (std::size_t i = h.size(); i-- > 0;)
            beyond[i] = beyond[i + 1] + h[i] * h[i];
        const auto droppedDb = [&] (std::size_t n) { return 10.0 * std::log10 (beyond[n] / beyond[0]); };
        std::size_t need = 128;
        while (droppedDb (need) >= -90.0)
            need += 128;
        worst = std::max (worst, droppedDb (kOutputTaps));
        longest = std::max (longest, need);
        MESSAGE (name << ": energy past " << kOutputTaps << " taps " << droppedDb (kOutputTaps) << " dB; below -90 dB from "
                      << need << " taps");
        CHECK (droppedDb (kOutputTaps) < -90.0);
    }
    MESSAGE ("output FIR: worst dropped energy " << worst << " dB at " << kOutputTaps << " taps; the longest design needs "
                                                 << longest << " taps");
}

TEST_CASE ("P1 processor impulse response at width 0 equals the offline render with the same output FIR")
{
    const auto dirs = rmtest::engineCases();
    REQUIRE (! dirs.empty());
    const auto x = impulse (kIrLength);
    for (const bool guard : { true, false })
        for (const auto& dir : dirs)
        {
            CAPTURE (dir.filename().string());
            CAPTURE (guard);
            const auto p = rmtest::paramsFrom (rmtest::readCase (dir));
            Options o;
            o.shelfGuard = guard;
            const auto y = render (x, p, o);
            CHECK (y.left == y.right);
            const auto err = rmtest::relL2 (y.left, offline (p, o, kIrLength));
            MESSAGE ("P1 " << dir.filename().string() << std::string (guard ? " (shelf guard on)" : " (shelf guard off)")
                           << ": rel L2 " << err);
            CHECK (err <= 1e-5);
        }
}

TEST_CASE ("Round delays off: the Thiran allpasses against the model's fractional-Size reference (C3 tolerances)")
{
    std::size_t seen = 0;
    for (const auto& dir : rmtest::engineCases())
    {
        const auto c = rmtest::readCase (dir);
        if (c.at ("round_delays").get<bool>())
            continue;
        ++seen;
        CAPTURE (dir.filename().string());
        const auto p = rmtest::paramsFrom (c);
        const auto ref = rmtest::loadArray (dir, c, "ir");   // circular, 192000 samples
        const auto& tol = c.at ("tolerances");
        for (const bool round : { false, true })
        {
            Options o;
            o.shelfGuard = false;   // the model itself
            o.roundDelays = round;
            const auto y = render (impulse (4 * kIrLength), p, o);
            std::vector<double> folded (kIrLength, 0.0);
            for (std::size_t n = 0; n < y.left.size(); ++n)
                folded[n % kIrLength] += y.left[n];
            const auto gaps = rmtest::edcGapsDb (folded, ref, -60.0);
            const auto t = rmtest::octaveT30 (folded), tRef = rmtest::octaveT30 (ref);
            std::vector<double> rel;
            for (std::size_t b = 0; b < t.size(); ++b)
                rel.push_back (std::abs (t[b] / tRef[b] - 1.0));
            MESSAGE ("C3 " << dir.filename().string() << std::string (round ? " rounded" : " Thiran") << ": octave EDC gaps (dB) "
                           << rmtest::join (gaps) << "; octave T30 rel. diff " << rmtest::join (rel));
            CHECK (*std::max_element (gaps.begin(), gaps.end()) <= tol.at ("octave_edc_db").get<double>());
            CHECK (*std::max_element (rel.begin(), rel.end()) <= tol.at ("octave_t30_rel").get<double>());
        }
    }
    CHECK (seen > 0);
}

TEST_CASE ("R3 processor: host block sizes 1..4096 give identical output")
{
    const auto base = rmtest::paramsFrom (rmtest::readCase (rmtest::engineCases().at (0)));
    auto x = rmtest::toFloat (rmtest::uniformNoise (60000, 41, 0.3));
    std::fill (x.begin() + 15000, x.begin() + 25000, 0.0f);

    // Changes at fixed samples, mid-block for the 128-sample grid: Size and decays glide, the output EQ and the
    // early reflections are new FIRs, width and the extra pre-delay move, then Round delays turns off.
    auto second = base;
    second.size *= 1.1;
    for (auto& t : second.rt60)
        t *= 0.8;
    second.toneDb[3] += 4.0;
    second.eq3Db[10] -= 6.0;
    second.erLevelDb += 3.0;
    second.direct *= 0.5;
    auto third = second;
    third.size = 0.73;
    Options round, thiran;
    thiran.roundDelays = false;
    const std::size_t at2 = 20000 + 37, at3 = 40000 + 99;

    const auto run = [&] (int block, int maxBlock) {
        std::mt19937 rng (static_cast<unsigned> (block + 7));
        std::uniform_int_distribution<int> size (1, 4096);
        Processor proc;
        proc.prepare (maxBlock);
        proc.setParams (base, round, 0.0, 0);
        Stereo y { std::vector<float> (x.size()), std::vector<float> (x.size()) };
        for (std::size_t i = 0; i < x.size();)
        {
            if (i == at2)
                proc.setParams (second, round, 0.6, 300);
            if (i == at3)
                proc.setParams (third, thiran, 0.2, 0);
            auto n = std::min<std::size_t> (x.size() - i, static_cast<std::size_t> (block > 0 ? block : size (rng)));
            for (const auto at : { at2, at3 })   // land on the change points exactly
                if (i < at && i + n > at)
                    n = at - i;
            proc.process (x.data() + i, y.left.data() + i, y.right.data() + i, static_cast<int> (n));
            i += n;
        }
        return y;
    };
    const auto ref = run (128, 4096);
    for (const auto& [block, maxBlock] : std::vector<std::pair<int, int>> { { 1, 4096 }, { 7, 4096 }, { 32, 4096 }, { 64, 4096 },
                                                                            { 129, 4096 }, { 256, 4096 }, { 1000, 4096 },
                                                                            { 4096, 4096 }, { 4096, 100 }, { 0, 4096 } })
    {
        CAPTURE (block);
        CAPTURE (maxBlock);
        const auto y = run (block, maxBlock);
        CHECK (y.left == ref.left);
        CHECK (y.right == ref.right);
    }
}

TEST_CASE ("width: the mid keeps the direct sound and scales the reverb by 1/sqrt(1 + w^2); the side is new")
{
    const auto p = rmtest::paramsFrom (rmtest::readCase (rmtest::engineCases().at (0)));
    Options o;
    const std::size_t n = kIrLength / 2;
    const auto x = impulse (n);
    auto dry = p;   // the direct sound alone: no late reverb, early reflections 120 dB down
    dry.outGains = {};
    dry.erLevelDb = -120.0;
    const auto model = render (x, p, o), direct = render (x, dry, o);
    for (const double w : { 0.5, 1.0 })
    {
        CAPTURE (w);
        const auto y = render (x, p, o, w);
        const auto r = 1.0 / std::sqrt (1.0 + w * w);
        std::vector<double> mid (n), side (n), want (n), late (n);
        for (std::size_t i = 0; i < n; ++i)
        {
            mid[i] = 0.5 * (static_cast<double> (y.left[i]) + y.right[i]);
            side[i] = 0.5 * (static_cast<double> (y.left[i]) - y.right[i]);
            late[i] = static_cast<double> (model.left[i]) - direct.left[i];
            want[i] = direct.left[i] + r * late[i];
        }
        double sm = 0.0, ss = 0.0, ll = 0.0;
        for (std::size_t i = 0; i < n; ++i)
        {
            sm += side[i] * late[i];
            ss += side[i] * side[i];
            ll += late[i] * late[i];
        }
        const auto err = rmtest::relL2 (mid, want);
        const auto rho = sm / std::sqrt (ss * ll);
        MESSAGE ("width " << w << ": mid vs direct + reverb / sqrt(1 + w^2) rel L2 " << err << "; side energy re reverb "
                          << 10.0 * std::log10 (ss / ll) << " dB; side-reverb correlation " << rho);
        CHECK (err <= 1e-5);
        CHECK (ss > 0.0);
    }
}

TEST_CASE ("Direct mode From input: without the model's direct sound, the response loses exactly its direct path")
{
    const auto p = rmtest::paramsFrom (rmtest::readCase (rmtest::engineCases().at (0)));
    Options o;
    const std::size_t n = kIrLength / 2;
    const auto x = impulse (n);
    const auto with = render (x, p, o), without = render (x, p, o, 0.0, 0, 256, false);

    // The direct path: the direct FIR (with its gain) through the output FIR, after the model's pre-delay. The early
    // reflections stay, although their level is set relative to the direct gain.
    const auto path = roommatch::dsp::convolve (roommatch::fdnb::directFir (p), roommatch::fdnb::realtimeOutputFir (p));
    const auto tau = static_cast<std::size_t> (std::nearbyint (p.predelay));
    std::vector<double> lost (n), want (n, 0.0);
    for (std::size_t i = 0; i < n; ++i)
        lost[i] = static_cast<double> (with.left[i]) - without.left[i];
    for (std::size_t i = 0; i + tau < n && i < path.size(); ++i)
        want[i + tau] = path[i];
    const auto err = rmtest::relL2 (lost, want);
    MESSAGE ("From input: (with - without the model's direct sound) vs the direct path, rel L2 " << err);
    CHECK (err <= 1e-5);
    CHECK (without.left == without.right);
}

TEST_CASE ("a Direct step through the controls moves only the direct sound: early reflections and late reverb stay")
{
    // Without the model's direct sound the output is the early reflections and the late reverb alone, so a run that
    // steps Direct by -30 dB (the controls compensate the early level) must equal a run that stays. Scaling the early
    // reflections by the gliding direct gain made them swell by up to 29 dB here.
    const auto p = rmtest::paramsFrom (rmtest::readCase (rmtest::engineCases().at (0)));
    roommatch::fdnb::Controls c;
    c.directDb = -30.0;
    const auto q = roommatch::fdnb::applyControls (p, c);
    const Options o;
    const std::size_t n = 188 * 256;
    const auto x = rmtest::toFloat (rmtest::uniformNoise (n, 71, 0.5));
    Processor stays, steps;
    stays.prepare (256);
    steps.prepare (256);
    stays.setParams (p, o, 0.0, 0, false);
    steps.setParams (p, o, 0.0, 0, false);
    std::vector<float> a (n), b (n), right (n);
    for (std::size_t i = 0; i < n; i += 256)
    {
        if (i == 10 * 256)
            steps.setParams (q, o, 0.0, 0, false);
        stays.process (x.data() + i, a.data() + i, right.data() + i, 256);
        steps.process (x.data() + i, b.data() + i, right.data() + i, 256);
    }
    const auto err = rmtest::relL2 (b, a);
    MESSAGE ("Direct -30 dB through the controls, model's direct sound off: rel L2 against no step " << err);
    CHECK (err <= 1e-5);
}

TEST_CASE ("the extra pre-delay delays the early reflections and the late reverb, not the direct sound")
{
    const auto p = rmtest::paramsFrom (rmtest::readCase (rmtest::engineCases().at (0)));
    const Options o;
    const std::size_t n = kIrLength / 2, shift = 2400;   // 50 ms
    const auto x = impulse (n);
    auto dry = p;   // the direct sound alone: no late reverb, early reflections 120 dB down
    dry.outGains = {};
    dry.erLevelDb = -120.0;
    const auto full = render (x, p, o), direct = render (x, dry, o), delayed = render (x, p, o, 0.0, static_cast<int> (shift));
    std::vector<double> want (n);
    for (std::size_t i = 0; i < n; ++i)
        want[i] = direct.left[i] + (i >= shift ? static_cast<double> (full.left[i - shift]) - direct.left[i - shift] : 0.0);
    const auto err = rmtest::relL2 (delayed.left, want);
    MESSAGE ("extra pre-delay of " << shift << " samples: rel L2 against the direct sound + the rest shifted " << err);
    CHECK (err <= 1e-5);
}
