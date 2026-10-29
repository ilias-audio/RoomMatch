#include "conditioning/SpeechWindows.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>

#include "conditioning/Input.hpp"

namespace roommatch::conditioning
{
namespace
{
constexpr std::size_t window = kWindow;
constexpr std::size_t frame = 2400;                       // 50 ms
constexpr std::size_t grid = 48000;                       // candidates every 1 s
constexpr std::size_t framesPerWindow = window / frame;   // 80
constexpr std::size_t framesPerStep = grid / frame;       // 20
constexpr double activeDb = 30.0;
constexpr int minActiveFrames = 40;                       // a score of 0.5
constexpr std::size_t maxWindows = 8;

/** numpy.percentile(v, q), default (linear) method, with its interpolation's rounding. */
double percentile (std::vector<double> v, double q)
{
    std::sort (v.begin(), v.end());
    const auto last = static_cast<double> (v.size() - 1);
    const auto at = last * (q / 100.0);
    if (at >= last)
        return v.back();
    const auto i = static_cast<std::size_t> (std::floor (at));
    const auto t = at - static_cast<double> (i);
    const auto a = v[i], b = v[i + 1], d = b - a;
    return t >= 0.5 ? b - d * (1.0 - t) : a + d * t;
}

double seconds (int frames) { return static_cast<double> (frames * static_cast<int> (frame)) / kFs; }
} // namespace

std::size_t speechOnset (const std::vector<double>& x48)
{
    double peak = 0.0;
    for (const auto v : x48)
        peak = std::max (peak, std::abs (v));
    const auto above = std::find_if (x48.begin(), x48.end(), [&] (double v) { return std::abs (v) > 0.01 * peak; });
    const auto first = above == x48.end() ? std::size_t { 0 } : static_cast<std::size_t> (above - x48.begin());
    return first > 240 ? first - 240 : 0;
}

std::vector<double> frameLevels (const std::vector<double>& x48, std::size_t start, std::size_t length)
{
    const auto n = start < x48.size() ? (x48.size() - start) / length : 0;
    std::vector<double> levels (n);
    for (std::size_t j = 0; j < n; ++j)
    {
        const auto* f = x48.data() + start + j * length;
        double sum = 0.0;
        for (std::size_t k = 0; k < length; ++k)
            sum += f[k] * f[k];
        levels[j] = 10.0 * std::log10 (sum / static_cast<double> (length) + 1e-20);
    }
    return levels;
}

SpeechWindows pickSpeechWindows (const std::vector<double>& x48)
{
    SpeechWindows out;
    if (std::all_of (x48.begin(), x48.end(), [] (double v) { return v == 0.0; }))
        return out;

    out.onset = speechOnset (x48);
    const auto levels = frameLevels (x48, out.onset, frame);
    std::vector<int> active (levels.size(), 0);
    if (! levels.empty())
    {
        out.thresholdDb = percentile (levels, 95.0) - activeDb;
        for (std::size_t j = 0; j < levels.size(); ++j)
            active[j] = levels[j] >= out.thresholdDb ? 1 : 0;
    }

    if (levels.size() < framesPerWindow)
    {
        const auto count = std::accumulate (active.begin(), active.end(), 0);
        out.starts = { out.onset };
        out.activeFrames = { count };
        out.candidates = { count };
        out.activeSeconds = seconds (count);
        return out;
    }

    const auto count = (levels.size() - framesPerWindow) / framesPerStep + 1;
    for (std::size_t k = 0; k < count; ++k)
    {
        const auto first = active.begin() + static_cast<std::ptrdiff_t> (k * framesPerStep);
        out.candidates.push_back (std::accumulate (first, first + framesPerWindow, 0));
    }

    std::vector<std::size_t> order (count);
    std::iota (order.begin(), order.end(), 0);
    std::stable_sort (order.begin(), order.end(), [&] (auto a, auto b) { return out.candidates[a] > out.candidates[b]; });

    std::vector<std::size_t> picks;
    for (const auto k : order)
    {
        if (picks.size() == maxWindows || out.candidates[k] < minActiveFrames)
            break;
        if (std::all_of (picks.begin(), picks.end(), [&] (auto j) { return (k > j ? k - j : j - k) * grid >= window; }))
            picks.push_back (k);
    }
    if (picks.empty())
        picks.push_back (order.front());
    std::sort (picks.begin(), picks.end());

    int total = 0;
    for (const auto k : picks)
    {
        out.starts.push_back (out.onset + k * grid);
        out.activeFrames.push_back (out.candidates[k]);
        total += out.candidates[k];
    }
    out.activeSeconds = seconds (total);
    return out;
}

std::vector<float> windowAudio (const std::vector<double>& x48, const SpeechWindows& w)
{
    std::vector<float> out (w.starts.size() * window, 0.0f);
    for (std::size_t i = 0; i < w.starts.size(); ++i)
        for (std::size_t n = 0; n < window && w.starts[i] + n < x48.size(); ++n)
            out[i * window + n] = static_cast<float> (x48[w.starts[i] + n]);
    return out;
}
} // namespace roommatch::conditioning
