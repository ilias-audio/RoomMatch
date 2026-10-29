#include "analysis/Lundeby.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

#include "analysis/Numeric.hpp"

#if defined(__clang__)
#pragma clang fp contract(off)   // round like the reference (see Numeric.cpp)
#endif

namespace roommatch::analysis
{
namespace
{
constexpr std::size_t kNone = static_cast<std::size_t> (-1);

// pyrato's constants: blocks per 10 dB of decay, the regression's end above the noise, its dynamic range.
constexpr double kBlocksPer10dB = 5.0;
constexpr double kAboveNoiseDb = 10.0;
constexpr double kRegressionRangeDb = 20.0;

double db (double p) { return 10.0 * std::log10 (p); }

/** np.nanargmax of block means (never NaN): the first largest. */
std::size_t firstMax (const std::vector<double>& m)
{
    return static_cast<std::size_t> (std::max_element (m.begin(), m.end()) - m.begin());
}

struct Blocks
{
    std::vector<double> mean;
    std::vector<double> time;   // block centres
};

/** pyrato dsp._smooth_rir: means of whole blocks (a trailing partial block is dropped), timed at their centres. */
std::optional<Blocks> smooth (std::span<const double> e, double blockS)
{
    const auto length = std::nearbyint (blockS * kFs);
    if (! (length >= 1.0))
        return std::nullopt;   // pyrato divides by a zero block length and raises
    const auto per = static_cast<std::size_t> (length);
    Blocks b;
    for (std::size_t k = 0; k < e.size() / per; ++k)
    {
        b.mean.push_back (mean (e.subspan (k * per, per)));
        b.time.push_back ((0.5 + static_cast<double> (k)) * length / kFs);
    }
    if (b.mean.empty())
        return std::nullopt;   // np.nanargmax of an empty array raises
    return b;
}

Line regress (const Blocks& b, std::size_t from, std::size_t to)
{
    std::vector<double> y;
    for (auto k = from; k < to; ++k)
        y.push_back (db (b.mean[k]));
    return fitLine (std::span (b.time).subspan (from, to - from), y);
}
} // namespace

std::optional<LundebyFit> lundeby (std::span<const double> energy, double windowS, double noisePower)
{
    const auto first = smooth (energy, windowS);
    if (! first)
        return std::nullopt;
    const auto& m = first->mean;

    // Preliminary regression, from the maximum to the last block above the noise + 10 dB. pyrato searches
    // m[start + 1 : -1] and adds `start` to the index in that slice, so its end sits one block early.
    const auto start = firstMax (m);
    const auto noiseDb = db (noisePower);
    auto stop = kNone;
    for (auto k = start + 1; k + 1 < m.size(); ++k)
        if (db (m[k]) > noiseDb + kAboveNoiseDb)
            stop = k - 1;
    if (stop == kNone)
        return std::nullopt;
    const auto range = db (m[stop]) - db (m[start]);
    if (stop == start || range > -5.0)
        return std::nullopt;
    auto line = regress (*first, start, stop);
    if (line.slope == 0.0 || std::isnan (line.slope) || std::isnan (line.intercept))
        return std::nullopt;
    auto crossing = (noiseDb - line.intercept) / line.slope;

    // New block length: 10 dB of the preliminary decay spans kBlocksPer10dB blocks.
    const auto blocksInDecay = range / -10.0 * kBlocksPer10dB;
    const auto perBlock = std::nearbyint ((first->time[stop] - first->time[start]) / blocksInDecay * kFs);
    const auto second = smooth (energy, perBlock / kFs);
    if (! second)
        return std::nullopt;
    const auto& m2 = second->mean;
    const auto peak = firstMax (m2);
    const auto tBlock = perBlock / kFs;

    double noise = kNan;
    for (int loops = 1;; ++loops)
    {
        // Noise: from 10 dB below the crossing or the last 10 %, whichever starts earlier (at least block 1).
        const auto last10 = std::nearbyint (static_cast<double> (m2.size()) * 0.9);
        const auto below = std::nearbyint ((crossing - 10.0 / line.slope) / tBlock);
        const auto from = static_cast<std::size_t> (std::min (last10, std::isnan (below) ? 1.0 : std::max (1.0, below)));
        noise = from < m2.size() ? mean (std::span (m2).subspan (from)) : kNan;
        const auto noiseNowDb = db (noise);

        // Late decay: from the first block below the noise + 30 dB to the first below the noise + 10 dB (again
        // one block early, as pyrato indexes it).
        auto loopStart = kNone, loopStop = kNone;
        for (auto k = peak; k < m2.size() && loopStart == kNone; ++k)
            if (db (m2[k]) < noiseNowDb + kAboveNoiseDb + kRegressionRangeDb)
                loopStart = k;
        if (loopStart == kNone)
            return std::nullopt;
        for (auto k = loopStart + 1; k < m2.size() && loopStop == kNone; ++k)
            if (db (m2[k]) < noiseNowDb + kAboveNoiseDb)
                loopStop = k - 1;
        if (loopStop == kNone)
            return std::nullopt;

        line = regress (*second, loopStart, loopStop);
        if (line.slope >= 0.0)
            return std::nullopt;   // a NaN slope carries on, as in pyrato, and ends as a NaN crossing
        const auto previous = crossing;
        crossing = (noiseNowDb - line.intercept) / line.slope;
        if (std::abs (previous - crossing) < 0.01 || loops > 30)
            break;
    }
    return LundebyFit { crossing, -60.0 / line.slope, noise };
}

std::vector<double> lundebyDecay (std::span<const double> energy, const LundebyFit& fit)
{
    const auto n = energy.size();

    // np.argmin(np.abs(t - intersection)) over t = k / fs: the distance is V-shaped in k, so only the
    // neighbours of the rounded position can win (the lower index on a tie).
    const auto guess = static_cast<long long> (std::clamp (std::floor (fit.intersectionS * kFs), 0.0, static_cast<double> (n)));
    std::size_t idx = 0;
    auto best = std::numeric_limits<double>::infinity();
    for (auto k = guess - 2; k <= guess + 2; ++k)
    {
        if (k < 0 || k >= static_cast<long long> (n))
            continue;
        const auto d = std::abs (static_cast<double> (k) / kFs - fit.intersectionS);
        if (d < best)
        {
            best = d;
            idx = static_cast<std::size_t> (k);
        }
    }

    const auto correction = fit.noisePower * fit.lateRtS * (1.0 / (6.0 * std::log (10.0))) * kFs;
    std::vector<double> edc (n, kNan);
    double acc = 0.0;
    for (auto k = idx; k-- > 0;)
    {
        acc += energy[k];
        edc[k] = acc + correction;
    }

    const auto top = idx > 0 ? edc[0] : kNan;   // np.nanmax: the curve never rises
    for (auto& v : edc)
        v /= top;
    return edc;
}
} // namespace roommatch::analysis
