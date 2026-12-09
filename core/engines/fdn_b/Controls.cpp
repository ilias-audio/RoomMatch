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

double dbToGain (double db) { return std::pow (10.0, db / 20.0); }

constexpr double lowCutOff = 20.0, highCutOff = 20000.0;   // the cuts' open ends, where they are off

using S = ControlScale;

// Host order. The first 16 are the first version's controls (version 1); the rest came with the engine view.
constexpr ControlSpec specs[] {
    { "predelay", "Pre-delay", 0.0, 250.0, 0.0, S::square, false, 1 },
    { "decay", "Decay", 0.25, 4.0, 1.0, S::log, true, 1 },
    { "bassDecay", "Bass decay", 0.5, 2.0, 1.0, S::log, true, 1 },
    { "trebleDecay", "Treble decay", 0.25, 2.0, 1.0, S::log, true, 1 },
    { "size", "Size", 0.5, 2.0, 1.0, S::log, true, 1 },
    { "diffusion", "Diffusion", -100.0, 100.0, 0.0, S::linear, true, 1 },
    { "width", "Width", 0.0, 100.0, 0.0, S::linear, false, 1 },
    { "direct", "Direct", -30.0, 12.0, 0.0, S::linear, true, 1 },
    { "early", "Early", -30.0, 12.0, 0.0, S::linear, true, 1 },
    { "late", "Late", -30.0, 12.0, 0.0, S::linear, true, 1 },
    { "low", "Low", -12.0, 12.0, 0.0, S::linear, true, 1 },
    { "high", "High", -12.0, 12.0, 0.0, S::linear, true, 1 },
    { "lowCut", "Low cut", lowCutOff, 1000.0, lowCutOff, S::log, false, 1 },
    { "highCut", "High cut", 1000.0, highCutOff, highCutOff, S::log, false, 1 },
    { "mix", "Mix", 0.0, 100.0, 100.0, S::linear, false, 1 },
    { "output", "Output", -24.0, 12.0, 0.0, S::linear, false, 1 },

    { "decayBand0", "Decay 63 Hz", 0.25, 4.0, 1.0, S::log, true, 2 },
    { "decayBand1", "Decay 125 Hz", 0.25, 4.0, 1.0, S::log, true, 2 },
    { "decayBand2", "Decay 250 Hz", 0.25, 4.0, 1.0, S::log, true, 2 },
    { "decayBand3", "Decay 500 Hz", 0.25, 4.0, 1.0, S::log, true, 2 },
    { "decayBand4", "Decay 1 kHz", 0.25, 4.0, 1.0, S::log, true, 2 },
    { "decayBand5", "Decay 2 kHz", 0.25, 4.0, 1.0, S::log, true, 2 },
    { "decayBand6", "Decay 4 kHz", 0.25, 4.0, 1.0, S::log, true, 2 },
    { "decayBand7", "Decay 8 kHz", 0.25, 4.0, 1.0, S::log, true, 2 },
    { "decayBand8", "Decay 16 kHz", 0.25, 4.0, 1.0, S::log, true, 2 },

    { "toneBand0", "Tone 63 Hz", -12.0, 12.0, 0.0, S::linear, true, 2 },
    { "toneBand1", "Tone 125 Hz", -12.0, 12.0, 0.0, S::linear, true, 2 },
    { "toneBand2", "Tone 250 Hz", -12.0, 12.0, 0.0, S::linear, true, 2 },
    { "toneBand3", "Tone 500 Hz", -12.0, 12.0, 0.0, S::linear, true, 2 },
    { "toneBand4", "Tone 1 kHz", -12.0, 12.0, 0.0, S::linear, true, 2 },
    { "toneBand5", "Tone 2 kHz", -12.0, 12.0, 0.0, S::linear, true, 2 },
    { "toneBand6", "Tone 4 kHz", -12.0, 12.0, 0.0, S::linear, true, 2 },
    { "toneBand7", "Tone 8 kHz", -12.0, 12.0, 0.0, S::linear, true, 2 },
    { "toneBand8", "Tone 16 kHz", -12.0, 12.0, 0.0, S::linear, true, 2 },

    { "lineDelay0", "Delay line 1", 0.25, 4.0, 1.0, S::log, true, 2 },
    { "lineDelay1", "Delay line 2", 0.25, 4.0, 1.0, S::log, true, 2 },
    { "lineDelay2", "Delay line 3", 0.25, 4.0, 1.0, S::log, true, 2 },
    { "lineDelay3", "Delay line 4", 0.25, 4.0, 1.0, S::log, true, 2 },
    { "lineDelay4", "Delay line 5", 0.25, 4.0, 1.0, S::log, true, 2 },
    { "lineDelay5", "Delay line 6", 0.25, 4.0, 1.0, S::log, true, 2 },
    { "lineDelay6", "Delay line 7", 0.25, 4.0, 1.0, S::log, true, 2 },
    { "lineDelay7", "Delay line 8", 0.25, 4.0, 1.0, S::log, true, 2 },

    { "lineIn0", "Line 1 input", -24.0, 12.0, 0.0, S::linear, true, 2 },
    { "lineIn1", "Line 2 input", -24.0, 12.0, 0.0, S::linear, true, 2 },
    { "lineIn2", "Line 3 input", -24.0, 12.0, 0.0, S::linear, true, 2 },
    { "lineIn3", "Line 4 input", -24.0, 12.0, 0.0, S::linear, true, 2 },
    { "lineIn4", "Line 5 input", -24.0, 12.0, 0.0, S::linear, true, 2 },
    { "lineIn5", "Line 6 input", -24.0, 12.0, 0.0, S::linear, true, 2 },
    { "lineIn6", "Line 7 input", -24.0, 12.0, 0.0, S::linear, true, 2 },
    { "lineIn7", "Line 8 input", -24.0, 12.0, 0.0, S::linear, true, 2 },

    { "lineOut0", "Line 1 output", -24.0, 12.0, 0.0, S::linear, true, 2 },
    { "lineOut1", "Line 2 output", -24.0, 12.0, 0.0, S::linear, true, 2 },
    { "lineOut2", "Line 3 output", -24.0, 12.0, 0.0, S::linear, true, 2 },
    { "lineOut3", "Line 4 output", -24.0, 12.0, 0.0, S::linear, true, 2 },
    { "lineOut4", "Line 5 output", -24.0, 12.0, 0.0, S::linear, true, 2 },
    { "lineOut5", "Line 6 output", -24.0, 12.0, 0.0, S::linear, true, 2 },
    { "lineOut6", "Line 7 output", -24.0, 12.0, 0.0, S::linear, true, 2 },
    { "lineOut7", "Line 8 output", -24.0, 12.0, 0.0, S::linear, true, 2 },

    { "angle0", "Mixing angle 1", -45.0, 45.0, 0.0, S::linear, true, 2 },
    { "angle1", "Mixing angle 2", -45.0, 45.0, 0.0, S::linear, true, 2 },
    { "angle2", "Mixing angle 3", -45.0, 45.0, 0.0, S::linear, true, 2 },

    { "earlyOnset", "Early onset", 0.25, 4.0, 1.0, S::log, true, 2 },
    { "earlyLength", "Early length", 0.25, 4.0, 1.0, S::log, true, 2 },
    { "earlyDensity", "Early density", 0.1, 10.0, 1.0, S::log, true, 2 },
};

enum Slot : std::size_t
{
    predelay, decay, bassDecay, trebleDecay, size, diffusion, width, direct, early, late, low, high, lowCut, highCut,
    mix, output,
    decayBand0,
    toneBand0 = decayBand0 + kBands,
    lineDelay0 = toneBand0 + kBands,
    lineIn0 = lineDelay0 + kLines,
    lineOut0 = lineIn0 + kLines,
    angle0 = lineOut0 + kLines,
    earlyOnset = angle0 + 3,
    earlyLength,
    earlyDensity,
    count
};
static_assert (count == std::size (specs));
} // namespace

// Defaulted here rather than in the header: hosts' warning flags (-Wfloat-equal) would flag it in every includer, and
// the exact comparison is the point (it tells whether anything moved).
bool Controls::operator== (const Controls&) const = default;

Params applyControls (const Params& base, const Controls& c)
{
    auto p = base;

    for (std::size_t k = 0; k < kBands; ++k)
    {
        const auto scale = c.decay * std::pow (c.bassDecay, bassWeights[k]) * std::pow (c.trebleDecay, trebleWeights[k])
                           * c.bandDecay[k];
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
    for (std::size_t i = 0; i < kLines; ++i)
        if (c.lineDelay[i] != 1.0)
            p.lineScale[i] = std::clamp (base.lineScale[i] * c.lineDelay[i], 0.05, 20.0);   // delayLengths keeps the rest

    for (std::size_t m = 0; m < p.diffusion.size(); ++m)
    {
        p.diffusion[m] = moveAngle (base.diffusion[m], c.diffusion);
        if (c.angleDeg[m] != 0.0)
            p.diffusion[m] += c.angleDeg[m] * std::numbers::pi / 180.0;
    }

    if (c.directDb != 0.0)
    {
        // The early level is set relative to the direct gain squared: take the change back out of it.
        p.direct = base.direct * dbToGain (c.directDb);
        p.erLevelDb = base.erLevelDb - c.directDb;
    }
    if (c.earlyDb != 0.0)
        p.erLevelDb += c.earlyDb;
    if (c.earlyOnset != 1.0)
        p.erOnsetMs *= c.earlyOnset;
    if (c.earlyLength != 1.0)
        p.erDecayMs *= c.earlyLength;
    if (c.earlyDensity != 1.0)
        p.roomVolumeM3 *= c.earlyDensity;

    if (c.lateDb != 0.0)
        for (auto& g : p.outGains)
            g *= dbToGain (c.lateDb);
    for (std::size_t i = 0; i < kLines; ++i)
    {
        if (c.lineInDb[i] != 0.0)
            p.inGains[i] *= dbToGain (c.lineInDb[i]);
        if (c.lineOutDb[i] != 0.0)
            p.outGains[i] *= dbToGain (c.lineOutDb[i]);
    }

    const auto bandTone = std::any_of (c.bandToneDb.begin(), c.bandToneDb.end(), [] (double v) { return v != 0.0; });
    if (c.lowDb != 0.0 || c.highDb != 0.0 || bandTone)
        for (std::size_t s = 0; s < kSections; ++s)
        {
            // Sections 1..9 are the octave peaks the per-band tone controls act on; 0 and 10 are the shelves.
            const auto own = s >= 1 && s <= kBands ? c.bandToneDb[s - 1] : 0.0;
            p.toneDb[s] = std::clamp (base.toneDb[s] + c.lowDb * lowWeights[s] + c.highDb * highWeights[s] + own, -15.0, 15.0);
        }

    return p;
}

std::span<const ControlSpec> controlSpecs() noexcept
{
    return specs;
}

int controlIndex (std::string_view id) noexcept
{
    for (std::size_t i = 0; i < std::size (specs); ++i)
        if (specs[i].id == id)
            return static_cast<int> (i);
    return -1;
}

void setControl (Controls& c, std::size_t i, double v) noexcept
{
    switch (i)
    {
        case predelay: c.predelayMs = v; return;
        case decay: c.decay = v; return;
        case bassDecay: c.bassDecay = v; return;
        case trebleDecay: c.trebleDecay = v; return;
        case size: c.size = v; return;
        case diffusion: c.diffusion = v / 100.0; return;
        case width: c.width = v / 100.0; return;
        case direct: c.directDb = v; return;
        case early: c.earlyDb = v; return;
        case late: c.lateDb = v; return;
        case low: c.lowDb = v; return;
        case high: c.highDb = v; return;
        case lowCut: c.lowCutHz = v <= lowCutOff ? 0.0 : v; return;
        case highCut: c.highCutHz = v >= highCutOff ? 0.0 : v; return;
        case mix: c.mix = v / 100.0; return;
        case output: c.outputDb = v; return;
        case earlyOnset: c.earlyOnset = v; return;
        case earlyLength: c.earlyLength = v; return;
        case earlyDensity: c.earlyDensity = v; return;
        default: break;
    }
    if (i >= decayBand0 && i < toneBand0)
        c.bandDecay[i - decayBand0] = v;
    else if (i >= toneBand0 && i < lineDelay0)
        c.bandToneDb[i - toneBand0] = v;
    else if (i >= lineDelay0 && i < lineIn0)
        c.lineDelay[i - lineDelay0] = v;
    else if (i >= lineIn0 && i < lineOut0)
        c.lineInDb[i - lineIn0] = v;
    else if (i >= lineOut0 && i < angle0)
        c.lineOutDb[i - lineOut0] = v;
    else if (i >= angle0 && i < earlyOnset)
        c.angleDeg[i - angle0] = v;
}

double getControl (const Controls& c, std::size_t i) noexcept
{
    switch (i)
    {
        case predelay: return c.predelayMs;
        case decay: return c.decay;
        case bassDecay: return c.bassDecay;
        case trebleDecay: return c.trebleDecay;
        case size: return c.size;
        case diffusion: return c.diffusion * 100.0;
        case width: return c.width * 100.0;
        case direct: return c.directDb;
        case early: return c.earlyDb;
        case late: return c.lateDb;
        case low: return c.lowDb;
        case high: return c.highDb;
        case lowCut: return c.lowCutHz <= 0.0 ? lowCutOff : c.lowCutHz;
        case highCut: return c.highCutHz <= 0.0 ? highCutOff : c.highCutHz;
        case mix: return c.mix * 100.0;
        case output: return c.outputDb;
        case earlyOnset: return c.earlyOnset;
        case earlyLength: return c.earlyLength;
        case earlyDensity: return c.earlyDensity;
        default: break;
    }
    if (i >= decayBand0 && i < toneBand0)
        return c.bandDecay[i - decayBand0];
    if (i >= toneBand0 && i < lineDelay0)
        return c.bandToneDb[i - toneBand0];
    if (i >= lineDelay0 && i < lineIn0)
        return c.lineDelay[i - lineDelay0];
    if (i >= lineIn0 && i < lineOut0)
        return c.lineInDb[i - lineIn0];
    if (i >= lineOut0 && i < angle0)
        return c.lineOutDb[i - lineOut0];
    if (i >= angle0 && i < earlyOnset)
        return c.angleDeg[i - angle0];
    return 0.0;
}

double controlTo01 (const ControlSpec& s, double v) noexcept
{
    v = std::clamp (v, s.lo, s.hi);
    switch (s.scale)
    {
        case ControlScale::log: return std::log (v / s.lo) / std::log (s.hi / s.lo);
        case ControlScale::square: return std::sqrt ((v - s.lo) / (s.hi - s.lo));
        case ControlScale::linear: break;
    }
    return (v - s.lo) / (s.hi - s.lo);
}

double controlFrom01 (const ControlSpec& s, double x) noexcept
{
    x = std::clamp (x, 0.0, 1.0);
    switch (s.scale)
    {
        case ControlScale::log: return s.lo * std::pow (s.hi / s.lo, x);
        case ControlScale::square: return s.lo + (s.hi - s.lo) * x * x;
        case ControlScale::linear: break;
    }
    return s.lo + (s.hi - s.lo) * x;
}
} // namespace roommatch::fdnb
