// The engineer's controls (plan test U): identity at match, and controls do what their names say.
#include "helpers.hpp"

#include <cstring>
#include <random>

#include "engines/fdn_b/Controls.hpp"
#include "engines/fdn_b/Render.hpp"

using namespace testing;
using roommatch::fdnb::Controls;
using roommatch::fdnb::Params;

namespace
{
Params randomParams (std::mt19937& rng)
{
    std::uniform_real_distribution<double> u (0.0, 1.0);
    Params p;
    for (auto& v : p.inGains) v = u (rng) - 0.5;
    for (auto& v : p.outGains) v = u (rng) - 0.5;
    for (auto& v : p.rt60) v = 0.1 + 3.9 * u (rng);
    for (auto& v : p.toneDb) v = 24.0 * u (rng) - 12.0;
    for (auto& v : p.diffusion) v = 3.0 * u (rng) - 0.7;
    for (auto& v : p.directEqDb) v = 24.0 * u (rng) - 12.0;
    for (auto& v : p.eq3Db) v = 24.0 * u (rng) - 12.0;
    p.direct = 3.0 * u (rng);
    p.size = 0.67 + 0.82 * u (rng);
    p.predelay = 480.0 * u (rng);
    p.directDamping = 0.9 * u (rng);
    p.erOnsetMs = 1.0 + 9.0 * u (rng);
    p.erLevelDb = 40.0 * u (rng) - 30.0;
    p.erDecayMs = 9.0 + 90.0 * u (rng);
    p.roomVolumeM3 = 10.0 + 4000.0 * u (rng);
    p.erDamping = 0.95 * u (rng);
    p.edgeHz = 1000.0 + 22000.0 * u (rng);
    return p;
}

Params goldenNetworkParams()
{
    return paramsFrom (loadJson (goldenDir ("engine") / "net_ir_r05" / "case.json"));
}

std::vector<double> render (const Params& p)
{
    return roommatch::fdnb::renderImpulse (p, {}, 6 * 48000, false);
}
} // namespace

TEST_CASE ("controls at match leave the matched set unchanged, bit for bit")
{
    std::mt19937 rng (7);
    const Controls atMatch;
    for (int i = 0; i < 1000; ++i)
    {
        const auto base = randomParams (rng);
        const auto out = roommatch::fdnb::applyControls (base, atMatch);
        REQUIRE (std::memcmp (&out, &base, sizeof (Params)) == 0);
    }
}

TEST_CASE ("Decay x2 doubles the measured decay time")
{
    // The late reverb alone (no direct sound, so no early reflections either: their level follows the direct gain).
    // The control scales every decay knob exactly x2; the measured T30 follows the model's realised decay. Its
    // graphic EQ is designed linearised at small cuts (one design pass, as trained), so short decays (large cuts
    // per pass) realise 10-15 % shorter than their knob and long ones within ~3 %: measured 0.51 s for a 0.58 s
    // knob at 2 kHz, 1.13 s for 1.16 s. Measured ratios were 1.89-2.22 over 63 Hz..8 kHz (2026-10-29), hence 12 %.
    auto base = goldenNetworkParams();
    base.direct = 0.0;
    Controls c;
    c.decay = 2.0;
    const auto t0 = octaveT30 (render (base));
    const auto t1 = octaveT30 (render (roommatch::fdnb::applyControls (base, c)));
    std::vector<double> ratio;
    for (std::size_t b = 0; b < t0.size(); ++b)
        ratio.push_back (t1[b] / t0[b]);
    MESSAGE ("T30 before " << join (t0) << " | after " << join (t1) << " | ratio " << join (ratio));
    for (std::size_t b = 0; b < t0.size(); ++b)
    {
        CAPTURE (kOctaves[b]);
        CHECK (t1[b] / t0[b] == doctest::Approx (2.0).epsilon (0.12));
    }
}

TEST_CASE ("Bass and Treble decay act mostly on their own bands")
{
    const auto base = goldenNetworkParams();
    const auto t0 = octaveT30 (render (base));
    const auto shareIn = [&] (const Controls& c, std::initializer_list<std::size_t> own) {
        const auto t1 = octaveT30 (render (roommatch::fdnb::applyControls (base, c)));
        double inside = 0.0, total = 0.0;
        for (std::size_t b = 0; b < t1.size(); ++b)
        {
            const auto change = std::abs (std::log (t1[b] / t0[b]));
            total += change;
            if (std::find (own.begin(), own.end(), b) != own.end())
                inside += change;
        }
        MESSAGE ("share of the change in its own bands: " << inside / total);
        return inside / total;
    };

    Controls bass;
    bass.bassDecay = 2.0;
    CHECK (shareIn (bass, { 0, 1, 2 }) >= 0.8);         // 63, 125, 250 Hz

    Controls treble;
    treble.trebleDecay = 0.5;
    CHECK (shareIn (treble, { 5, 6, 7 }) >= 0.8);       // 2, 4, 8 kHz
}
