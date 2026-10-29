#include "engines/fdn_b/Controls.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace roommatch::fdnb
{
namespace
{
// Band weights of the bass and treble decay controls (62.5 Hz .. 16 kHz).
constexpr std::array<double, kBands> bassWeights { 1.0, 1.0, 0.5, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0 };
constexpr std::array<double, kBands> trebleWeights { 0.0, 0.0, 0.0, 0.0, 0.0, 0.5, 1.0, 1.0, 1.0 };
// Tone EQ section weights (low shelf, peaks 62.5 Hz .. 16 kHz, high shelf).
constexpr std::array<double, kSections> lowWeights { 1.0, 1.0, 0.75, 0.4, 0.1, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0 };
constexpr std::array<double, kSections> highWeights { 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.1, 0.4, 0.75, 1.0, 1.0 };

constexpr double quarterPi = std::numbers::pi / 4.0, halfPi = std::numbers::pi / 2.0;

/** The angle moved a fraction |amount| of the way to the nearest full-mixing angle (pi/4 + k pi/2) for
    amount > 0, or to the nearest decoupled angle (k pi/2) for amount < 0. */
double moveAngle (double theta, double amount)
{
    if (amount == 0.0)
        return theta;
    const auto target = amount > 0.0 ? quarterPi + halfPi * std::round ((theta - quarterPi) / halfPi)
                                     : halfPi * std::round (theta / halfPi);
    return theta + std::abs (amount) * (target - theta);
}
} // namespace

// Defaulted here rather than in the header: hosts' warning flags (-Wfloat-equal) would flag it in every includer, and
// the exact comparison is the point (it tells whether anything moved).
bool Controls::operator== (const Controls&) const = default;

Params applyControls (const Params& base, const Controls& c)
{
    auto p = base;

    for (std::size_t k = 0; k < kBands; ++k)
    {
        const auto scale = c.decay * std::pow (c.bassDecay, bassWeights[k]) * std::pow (c.trebleDecay, trebleWeights[k]);
        if (scale != 1.0)
            p.rt60[k] = std::clamp (base.rt60[k] * scale, kMinRt60, kMaxRt60);
    }

    if (c.size != 1.0)
    {
        p.size = std::clamp (base.size * c.size, kMinSize, kMaxSize);
        p.erOnsetMs = base.erOnsetMs * c.size;
        p.erDecayMs = base.erDecayMs * c.size;
        p.roomVolumeM3 = base.roomVolumeM3 * c.size * c.size * c.size;
    }

    for (std::size_t m = 0; m < p.diffusion.size(); ++m)
        p.diffusion[m] = moveAngle (base.diffusion[m], c.diffusion);

    if (c.directDb != 0.0)
    {
        // The early level is set relative to the direct gain squared: take the change back out of it.
        p.direct = base.direct * std::pow (10.0, c.directDb / 20.0);
        p.erLevelDb = base.erLevelDb - c.directDb;
    }
    if (c.earlyDb != 0.0)
        p.erLevelDb += c.earlyDb;
    if (c.lateDb != 0.0)
        for (auto& g : p.outGains)
            g *= std::pow (10.0, c.lateDb / 20.0);

    if (c.lowDb != 0.0 || c.highDb != 0.0)
        for (std::size_t s = 0; s < kSections; ++s)
            p.toneDb[s] = std::clamp (base.toneDb[s] + c.lowDb * lowWeights[s] + c.highDb * highWeights[s], -15.0, 15.0);

    return p;
}
} // namespace roommatch::fdnb
