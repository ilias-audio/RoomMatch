#include "analysis/Iso.hpp"

#include <algorithm>
#include <cmath>
#include <optional>

#include "analysis/Lundeby.hpp"
#include "engines/fdn_b/tables/analysis_filters.inc"

#if defined(__clang__)
#pragma clang fp contract(off)   // round like the reference (see Numeric.cpp)
#endif

namespace roommatch::analysis
{
namespace
{
namespace tables = roommatch::fdnb::tables;

// configs/analyzer_v1.yaml
constexpr double kSilence = 1.0e-9;
constexpr double kNoiseTail = 0.1;
constexpr double kMaxDurationS = 15.0;
constexpr double kOnsetThresholdDb = 20.0;
constexpr double kDirectHalfWindowMs = 8.0;
constexpr double kInf = std::numeric_limits<double>::infinity();

struct Prepared
{
    std::vector<double> x;
    std::size_t start = 0;
    double noisePower = kNan;
};

std::vector<double> squares (std::span<const double> y)
{
    std::vector<double> e (y.size());
    for (std::size_t i = 0; i < y.size(); ++i)
        e[i] = y[i] * y[i];
    return e;
}

std::size_t noiseTail (std::size_t n)
{
    return std::max<std::size_t> (static_cast<std::size_t> (std::nearbyint (kNoiseTail * static_cast<double> (n))), 1);
}

/** rirdb preprocess.prepare for one channel. */
std::optional<Prepared> prepare (std::span<const double> raw)
{
    std::vector<double> x (raw.begin(), raw.end());
    double peak = 0.0;
    for (auto& v : x)
    {
        if (! std::isfinite (v))
            v = 0.0;
        peak = std::max (peak, std::abs (v));
    }
    if (peak == 0.0)
        return std::nullopt;

    // Leading and trailing digital silence go first: the noise estimates read the end of the response.
    auto first = x.size(), last = x.size();
    for (std::size_t i = 0; i < x.size(); ++i)
        if (std::abs (x[i]) > kSilence)
        {
            if (first == x.size())
                first = i;
            last = i + 1;
        }
    if (first == x.size())
        return std::nullopt;
    const std::span<const double> trimmed (x.data() + first, last - first);
    const auto sq = squares (trimmed);
    const auto noise = mean (std::span (sq).last (noiseTail (sq.size())));

    // pyfar's find_impulse_response_start (20 dB): the last sample before the first one within 20 dB of the
    // peak, clamped to 0.
    const auto top = static_cast<std::size_t> (std::max_element (sq.begin(), sq.end()) - sq.begin());
    std::size_t onset = 0;
    const auto threshold = std::pow (10.0, -kOnsetThresholdDb / 10.0);
    for (std::size_t i = 0; top > 0 && i <= top; ++i)
        if (sq[i] / sq[top] >= threshold)
        {
            onset = i > 0 ? i - 1 : 0;
            break;
        }

    const auto keep = std::min (trimmed.size() - onset, static_cast<std::size_t> (kMaxDurationS * kFs));
    if (keep < static_cast<std::size_t> (0.05 * kFs))
        return std::nullopt;
    const auto cropped = trimmed.subspan (onset, keep);
    return Prepared { { cropped.begin(), cropped.end() }, first + onset, noise };
}

/** decay._moving_average: running mean of `window` samples (truncated to an integer) through a cumulative sum.
    Its tail is the cumulative sum's rounding noise once the decay is ~150 dB down, which decides the "still
    decaying" test on noise-free renders, so the sums run in numpy's order. */
std::vector<double> movingAverage (std::span<const double> e, double window)
{
    const auto len = std::max<std::size_t> (static_cast<std::size_t> (window), 1);
    if (len == 1 || e.size() < len)
        return { e.begin(), e.end() };
    std::vector<double> c (e.size() + 1);
    c[0] = 0.0;
    for (std::size_t i = 0; i < e.size(); ++i)
        c[i + 1] = c[i] + e[i];
    std::vector<double> out (e.size() - len + 1);
    for (std::size_t i = 0; i < out.size(); ++i)
        out[i] = (c[i + len] - c[i]) / static_cast<double> (len);
    return out;
}

/** The level slope (dB/s) over the last 20 % of a smoothed envelope (np.polyfit, degree 1); NaN under 4 points. */
double tailSlope (std::span<const double> sm)
{
    const auto tail = sm.subspan (static_cast<std::size_t> (0.8 * static_cast<double> (sm.size())));
    if (tail.size() < 4)
        return kNan;
    std::vector<double> t (tail.size()), y (tail.size());
    for (std::size_t i = 0; i < tail.size(); ++i)
    {
        t[i] = static_cast<double> (i) / kFs;
        y[i] = 10.0 * std::log10 (tail[i] + 1e-300);
    }
    return fitLine (t, y).slope;
}

/** decay._tail_still_decaying: true if the response ends while still reverberating (no noise floor): the tail
    slope is at least half the early rate (0 to -10 dB of the Schroeder curve). */
bool tailStillDecaying (std::span<const double> e, std::span<const double> sm)
{
    if (e.size() < 16)
        return true;
    const auto s = backwardCumsum (e);
    if (s[0] <= 0.0)
        return false;
    std::size_t k10 = 0;
    for (std::size_t k = 0; k < s.size() && k10 == 0; ++k)
        if (10.0 * std::log10 (s[k] / s[0] + 1e-300) <= -10.0)
            k10 = k;
    if (k10 == 0)
        return true;   // never falls by 10 dB: nothing to call a floor
    const auto earlyRate = -10.0 / (static_cast<double> (k10) / kFs);
    if (sm.size() - static_cast<std::size_t> (0.8 * static_cast<double> (sm.size())) < 4)
        return true;
    return tailSlope (sm) <= 0.5 * earlyRate;
}

/** np.nanargmin(np.abs(level - db)). */
std::size_t nearestLevel (std::span<const double> db, double level)
{
    auto best = db.size();
    double bestDistance = 0.0;
    for (std::size_t i = 0; i < db.size(); ++i)
        if (const auto d = std::abs (level - db[i]); ! std::isnan (d) && (best == db.size() || d < bestDistance))
        {
            best = i;
            bestDistance = d;
        }
    return best;
}

/** rirdb's guard (the curve reaches `lower`, before 95 % of its length for a decay without a noise floor),
    then pyrato's reverberation_time_linear_regression over [upper, lower] dB. */
std::optional<Line> regression (std::span<const double> db, double upper, double lower, bool beforeEnd)
{
    const auto lowest = nanArgmin (db);
    if (lowest == db.size() || ! (db[lowest] <= lower))
        return std::nullopt;
    const auto iLower = nearestLevel (db, lower);
    if (beforeEnd && ! (static_cast<double> (iLower) < 0.95 * static_cast<double> (db.size())))
        return std::nullopt;
    const auto iUpper = nearestLevel (db, upper);
    if (iLower < iUpper)
        return Line { kNan, kNan };   // not reached for a monotone decay (pyrato would raise)
    std::vector<double> t (iLower - iUpper);
    for (std::size_t i = 0; i < t.size(); ++i)
        t[i] = static_cast<double> (iUpper + i) / kFs;
    return fitLine (t, db.subspan (iUpper, t.size()));
}

struct Range
{
    Measure IsoBand::*measure;
    double upper, lower;
    double minRangeDb;   // decay range the value needs to count as valid
};
constexpr Range kRanges[] { { &IsoBand::edt, -0.1, -10.1, 20.0 },
                            { &IsoBand::t20, -5.0, -25.0, 35.0 },
                            { &IsoBand::t30, -5.0, -35.0, 45.0 },
                            { &IsoBand::ldt, -25.0, -35.0, 45.0 } };

/** pyrato's clarity, definition and center_time on the normalised decay (energy._energy_ratios). */
void energyRatios (IsoBand& band, std::span<const double> edc)
{
    // pyrato raises for a limit past the last sample; rirdb then leaves the band's remaining ratios unset.
    const auto end = static_cast<double> (edc.size() - 1) / kFs;
    const auto at = [&] (double ms) { return edc[static_cast<std::size_t> (std::nearbyint (ms * 1e-3 * kFs))]; };
    if (0.05 > end)
        return;
    const auto e0 = edc[0], e50 = at (50.0);
    band.c50.value = 10.0 * std::log10 ((e0 - e50) / e50);   // (E(0) - E(te)) / (E(te) - E(inf)), E(inf) = 0
    if (0.08 > end)
        return;
    const auto e80 = at (80.0);
    band.c80.value = 10.0 * std::log10 ((e0 - e80) / e80);
    band.d50.value = (e0 - e50) / e0;

    // scipy's trapezoid over t = k / fs, NaN counted as 0, divided by E(0)
    std::vector<double> terms (edc.size() - 1);
    for (std::size_t i = 0; i + 1 < edc.size(); ++i)
    {
        const auto d = static_cast<double> (i + 1) / kFs - static_cast<double> (i) / kFs;
        const auto y0 = std::isnan (edc[i]) ? 0.0 : edc[i], y1 = std::isnan (edc[i + 1]) ? 0.0 : edc[i + 1];
        terms[i] = d * (y1 + y0) / 2.0;
    }
    band.ts.value = pairwiseSum (terms) / e0;

    const auto valid = band.decayRangeDb >= 20.0 && band.intersectionS > 0.08;
    band.c50.valid = band.c80.valid = band.d50.valid = band.ts.valid = valid;
}

/** decay.analyze_decay and energy.energy_ratios for one band; `centreHz` 0 for the broadband band. */
IsoBand analyseBand (std::span<const double> e, double centreHz, double noiseInit)
{
    IsoBand band;
    band.centreHz = centreHz;
    const auto n = e.size();
    const auto broad = centreHz == 0.0;
    const auto window = broad ? 0.030 : (800.0 / centreHz + 10.0) * 1e-3;            // rirdb's formula
    const auto lundebyWindow = broad ? 0.03 : (800.0 / centreHz + 10.0) / 1000.0;     // pyrato's (rounds differently)
    const auto sm = movingAverage (e, window * kFs);

    auto hasFloor = ! tailStillDecaying (e, sm);
    std::vector<double> edc;
    if (hasFloor)
        if (const auto fit = lundeby (e, lundebyWindow, noiseInit); fit && std::isfinite (fit->intersectionS) && fit->intersectionS > 0.0)
        {
            edc = lundebyDecay (e, *fit);
            band.mode = DecayMode::lundeby;
            band.intersectionS = fit->intersectionS;
            band.noisePower = fit->noisePower;
        }
    // No intersection although the tail decays slower than half the early rate: a decay that slows down
    // (low frequencies in large halls) cut by the file end. A tail still falling faster than 3 dB/s is decay.
    if (band.mode == DecayMode::failed && hasFloor && tailSlope (sm) < -3.0)
        hasFloor = false;
    if (band.mode == DecayMode::failed && ! hasFloor)
    {
        auto s = backwardCumsum (e);
        if (s[0] > 0.0)
        {
            const auto s0 = s[0];
            for (auto& v : s)
                v /= s0;
            edc = std::move (s);
            band.noisePower = mean (e.last (std::max<std::size_t> (n / 20, 1)));
            band.intersectionS = static_cast<double> (n) / kFs;
            band.mode = DecayMode::schroederNoFloor;
        }
    }

    if (std::isfinite (band.noisePower) && band.noisePower > 0.0 && ! sm.empty())
        band.decayRangeDb = 10.0 * std::log10 (*std::max_element (sm.begin(), sm.end()) / band.noisePower);
    else if (band.mode != DecayMode::failed)
        band.decayRangeDb = kInf;   // exact digital silence after the decay
    if (band.mode == DecayMode::failed || ! std::isfinite (edc[0]))
    {
        band.curve.db.assign ((n + kCurveStep - 1) / kCurveStep, kNan);
        return band;
    }

    std::vector<double> db (n);
    for (std::size_t k = 0; k < n; ++k)
        db[k] = 10.0 * std::log10 (edc[k]);
    for (const auto& r : kRanges)
        if (const auto line = regression (db, r.upper, r.lower, band.mode == DecayMode::schroederNoFloor))
        {
            auto& m = band.*r.measure;
            m.value = -60.0 / line->slope;
            m.valid = std::isfinite (m.value) && m.value > 0.0 && band.decayRangeDb >= r.minRangeDb;
            if (r.measure == &IsoBand::t30)
                band.curve.t30Fit = *line;
        }
    band.tBest = band.t30.valid ? band.t30.value : band.t20.valid ? band.t20.value : kNan;
    for (std::size_t k = 0; k < n; k += kCurveStep)
        band.curve.db.push_back (db[k]);

    energyRatios (band, edc);
    return band;
}

/** energy.drr: full band, ACE convention. */
void directToReverberant (IsoResult& r, std::span<const double> x)
{
    const auto& bb = r.bands[kBroadband];
    if (! std::isfinite (bb.intersectionS))
        return;
    const auto e = squares (x);
    const auto n = e.size();
    const auto noise = bb.mode == DecayMode::lundeby ? mean (std::span (e).last (noiseTail (n))) : 0.0;
    const auto half = static_cast<std::size_t> (std::nearbyint (kDirectHalfWindowMs * 1e-3 * kFs));
    const auto search = std::max<std::size_t> (std::min (n, static_cast<std::size_t> (0.010 * kFs)), 1);
    const auto k = static_cast<std::size_t> (std::max_element (e.begin(), e.begin() + static_cast<long> (search)) - e.begin());
    r.directPeakMs = static_cast<double> (k) / kFs * 1e3;
    const auto a = k > half ? k - half : 0, b = std::min (k + half + 1, n);
    const auto cut = static_cast<std::size_t> (std::min (std::nearbyint (bb.intersectionS * kFs), static_cast<double> (n)));
    const auto end = std::min (std::max (cut, b), n);
    const auto direct = pairwiseSum (std::span (e).subspan (a, b - a)) - noise * static_cast<double> (b - a);
    const auto rev = pairwiseSum (std::span (e).subspan (b, end - b)) - noise * static_cast<double> (end - b);
    if (direct > 0.0 && rev > 0.0)
        r.drrDb = 10.0 * std::log10 (direct / rev);
}
} // namespace

double IsoResult::mid (Measure IsoBand::*measure) const
{
    const auto& a = bands[3].*measure;   // 500 Hz
    const auto& b = bands[4].*measure;   // 1 kHz
    return a.valid && b.valid ? (a.value + b.value) / 2.0 : kNan;
}

std::vector<double> isoPrepare (std::span<const double> x)
{
    auto p = prepare (x);
    return p ? std::move (p->x) : std::vector<double> {};
}

std::vector<double> broadbandFilter (std::span<const double> x)
{
    return sosfilt (std::span<const double[6]> (tables::kBroadbandSos, 4), x);
}

Line t30Regression (std::span<const double> edcDb, bool beforeEnd)
{
    return regression (edcDb, -5.0, -35.0, beforeEnd).value_or (Line { kNan, kNan });
}

IsoResult analyseIso (std::span<const double> x)
{
    IsoResult r;
    const auto p = prepare (x);
    if (! p)
        return r;
    r.analysed = true;
    r.start = p->start;
    r.length = p->x.size();
    r.noisePower = p->noisePower;

    const auto tail = noiseTail (p->x.size());
    for (int b = 0; b < kIsoBands; ++b)
    {
        const auto y = b < kOctaves ? sosfilt (std::span<const double[6]> (tables::kOctaveSos[b], 14), p->x)
                                    : broadbandFilter (p->x);
        const auto e = squares (y);
        r.bands[static_cast<std::size_t> (b)] =
            analyseBand (e, b < kOctaves ? tables::kOctaveCentresHz[b] : 0.0, mean (std::span (e).last (tail)));
    }
    directToReverberant (r, p->x);
    return r;
}
} // namespace roommatch::analysis
