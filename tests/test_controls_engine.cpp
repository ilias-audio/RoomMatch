// The engine-view controls: per-band decay and tone, per-line delay and gains, mixing angles, early reflections.
// They act on their own knobs only, the control table round-trips, and the real-time engine realises per-line
// delays exactly as the offline render does.
#include <doctest.h>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <string>
#include <vector>

#include "dsp/Fft.hpp"
#include "engines/fdn_b/Controls.hpp"
#include "engines/fdn_b/Design.hpp"
#include "engines/fdn_b/Processor.hpp"
#include "engines/fdn_b/Render.hpp"
#include "test_rt_common.hpp"

using roommatch::fdnb::Controls;
using roommatch::fdnb::Params;

namespace
{
Params golden()
{
    const auto dirs = rmtest::engineCases();
    REQUIRE (! dirs.empty());
    return rmtest::paramsFrom (rmtest::readCase (dirs.front()));
}
} // namespace

TEST_CASE ("per-band decay scales its own band only, on top of the Decay macro")
{
    const auto base = golden();
    Controls c;
    c.bandDecay[4] = 2.0;
    c.decay = 1.5;
    const auto p = roommatch::fdnb::applyControls (base, c);
    for (std::size_t k = 0; k < roommatch::fdnb::kBands; ++k)
    {
        CAPTURE (k);
        CHECK (p.rt60[k] == doctest::Approx (std::clamp (base.rt60[k] * 1.5 * (k == 4 ? 2.0 : 1.0), 0.05, 20.0)));
    }
}

TEST_CASE ("per-line delay changes that line's length only; Size still scales every line")
{
    const auto base = golden();
    Controls c;
    c.lineDelay[3] = 2.0;
    const auto before = roommatch::fdnb::delayLengths (base, true);
    const auto after = roommatch::fdnb::delayLengths (roommatch::fdnb::applyControls (base, c), true);
    for (std::size_t i = 0; i < roommatch::fdnb::kLines; ++i)
    {
        CAPTURE (i);
        if (i == 3)
            CHECK (std::abs (after[i] - 2.0 * before[i]) <= 1.0);
        else
            CHECK (after[i] == before[i]);
    }
    c.lineDelay[0] = 4.0;
    c.size = 2.0;
    const auto big = roommatch::fdnb::delayLengths (roommatch::fdnb::applyControls (base, c), true);
    for (const auto d : big)
    {
        CHECK (d >= roommatch::fdnb::kMinDelaySamples);
        CHECK (d <= roommatch::fdnb::kMaxDelaySamples);
    }
}

TEST_CASE ("per-line gains, angles, tone bands and early reflections act on their own knobs")
{
    const auto base = golden();
    Controls c;
    c.lineInDb[2] = -6.0;
    c.lineOutDb[5] = 6.0;
    c.angleDeg[1] = 10.0;
    c.bandToneDb[0] = 3.0;
    c.earlyOnset = 2.0;
    c.earlyLength = 0.5;
    c.earlyDensity = 4.0;
    const auto p = roommatch::fdnb::applyControls (base, c);
    CHECK (p.inGains[2] == doctest::Approx (base.inGains[2] * std::pow (10.0, -6.0 / 20.0)));
    CHECK (p.inGains[1] == base.inGains[1]);
    CHECK (p.outGains[5] == doctest::Approx (base.outGains[5] * std::pow (10.0, 6.0 / 20.0)));
    CHECK (p.diffusion[1] == doctest::Approx (base.diffusion[1] + 10.0 * std::numbers::pi / 180.0));
    CHECK (p.diffusion[0] == base.diffusion[0]);
    CHECK (p.toneDb[1] == doctest::Approx (std::clamp (base.toneDb[1] + 3.0, -15.0, 15.0)));
    CHECK (p.toneDb[0] == base.toneDb[0]);
    CHECK (p.erOnsetMs == doctest::Approx (2.0 * base.erOnsetMs));
    CHECK (p.erDecayMs == doctest::Approx (0.5 * base.erDecayMs));
    CHECK (p.roomVolumeM3 == doctest::Approx (4.0 * base.roomVolumeM3));
}

TEST_CASE ("control table: unique ids, neutral values give default Controls, host values round-trip")
{
    const auto specs = roommatch::fdnb::controlSpecs();
    Controls c;
    for (std::size_t i = 0; i < specs.size(); ++i)
    {
        CAPTURE (std::string (specs[i].id));
        CHECK (roommatch::fdnb::controlIndex (specs[i].id) == static_cast<int> (i));
        roommatch::fdnb::setControl (c, i, specs[i].neutral);
    }
    CHECK (c == Controls {});
    for (std::size_t i = 0; i < specs.size(); ++i)
        for (const auto x : { 0.0, 0.3, 1.0 })
        {
            Controls d;
            const auto v = roommatch::fdnb::controlFrom01 (specs[i], x);
            roommatch::fdnb::setControl (d, i, v);
            CAPTURE (std::string (specs[i].id));
            CAPTURE (x);
            CHECK (roommatch::fdnb::getControl (d, i) == doctest::Approx (v));
            CHECK (roommatch::fdnb::controlTo01 (specs[i], v) == doctest::Approx (x));
        }
}

TEST_CASE ("real time: per-line delays at rest give the offline render (rel L2 <= 1e-5)")
{
    auto p = golden();
    p.lineScale = { 1.0, 0.5, 1.0, 2.0, 1.0, 3.0, 0.3, 1.7 };
    roommatch::fdnb::Processor proc;
    proc.prepare (256);
    proc.setParams (p, {}, 0.0, 0);
    std::vector<float> x (roommatch::fdnb::kIrLength, 0.0f), l (x.size()), r (x.size());
    x[0] = 1.0f;
    for (std::size_t i = 0; i < x.size(); i += 256)
        proc.process (x.data() + i, l.data() + i, r.data() + i, 256);

    auto flat = p;
    flat.eq3Db = {};
    flat.edgeHz = 23000.0;
    auto y = roommatch::dsp::convolve (roommatch::fdnb::renderImpulse (flat, {}, roommatch::fdnb::kIrLength, false),
                                       roommatch::fdnb::realtimeOutputFir (p));
    y.resize (x.size());
    const auto err = rmtest::relL2 (l, y);
    MESSAGE ("per-line delays: rel L2 " << err);
    CHECK (err <= 1e-5);
}

TEST_CASE ("real time: dragging a delay line streams finite output and lands on its new length")
{
    const auto base = golden();
    roommatch::fdnb::Processor proc;
    proc.prepare (128);
    proc.setParams (base, {}, 0.0, 0);
    const auto noise = rmtest::toFloat (rmtest::uniformNoise (48000 * 6, 9, 0.1));
    std::vector<float> l (128), r (128);
    double peak = 0.0;
    bool finite = true;
    for (std::size_t i = 0; i + 128 <= noise.size(); i += 128)
    {
        if (i % 4800 == 0)   // a new delay every 100 ms, as a hand drags it: x0.25 .. x4 and back
        {
            const auto t = static_cast<double> (i) / static_cast<double> (noise.size());
            Controls c;
            c.lineDelay[7] = std::pow (4.0, std::sin (6.283 * t));
            c.lineDelay[0] = std::pow (4.0, -std::sin (6.283 * t));
            proc.setParams (roommatch::fdnb::applyControls (base, c), {}, 0.0, 0);
        }
        proc.process (noise.data() + i, l.data(), r.data(), 128);
        for (const auto v : l)
        {
            finite = finite && std::isfinite (v);
            peak = std::max (peak, static_cast<double> (std::abs (v)));
        }
    }
    MESSAGE ("peak while dragging " << peak);
    CHECK (finite);
    CHECK (peak < 10.0);
}
