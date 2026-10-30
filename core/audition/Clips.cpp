#include "audition/Clip.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>

namespace roommatch::audition
{
namespace
{
constexpr double kStep = 0.15;   // a sixteenth note at 100 bpm, in seconds

/** White noise in [-1, 1) from a 32-bit linear congruential generator, so the loop is the same everywhere. */
class Noise
{
public:
    double next() noexcept
    {
        state = state * 1664525u + 1013904223u;
        return static_cast<double> (state >> 8) / 8388608.0 - 1.0;   // the top 24 bits
    }

private:
    std::uint32_t state = 22222u;
};

std::vector<double> samples (double seconds)
{
    return std::vector<double> (static_cast<std::size_t> (std::lround (seconds * kFs)));
}

double at (std::size_t i) { return static_cast<double> (i) / kFs; }

/** A linear fade over the last 10 ms, so a hit cut at its length ends at zero. */
void taper (std::vector<double>& y)
{
    const auto n = std::min<std::size_t> (y.size(), static_cast<std::size_t> (0.01 * kFs));
    for (std::size_t i = 0; i < n; ++i)
        y[y.size() - 1 - i] *= static_cast<double> (i) / static_cast<double> (n);
}

/** A sine falling from 150 to 50 Hz in about 30 ms, decaying over 0.12 s, with 2 ms of noise for the beater. */
std::vector<double> kick (Noise& noise)
{
    auto y = samples (0.45);
    double phase = 0.0;
    for (std::size_t i = 0; i < y.size(); ++i)
    {
        const auto t = at (i);
        const auto beater = t < 0.002 ? 0.3 * noise.next() * (1.0 - t / 0.002) : 0.0;
        y[i] = std::sin (phase) * std::exp (-t / 0.12) + beater;
        phase += 2.0 * std::numbers::pi * (50.0 + 100.0 * std::exp (-t / 0.03)) / kFs;
    }
    taper (y);
    return y;
}

/** Two drum-head modes (185 and 330 Hz) and the wires: noise above about 1.2 kHz (noise minus a one-pole
    low-pass of it), decaying over 70 ms. */
std::vector<double> snare (Noise& noise)
{
    auto y = samples (0.3);
    double low = 0.0;
    for (std::size_t i = 0; i < y.size(); ++i)
    {
        const auto t = at (i);
        const auto head = 0.6 * std::sin (2.0 * std::numbers::pi * 185.0 * t) * std::exp (-t / 0.05)
                          + 0.3 * std::sin (2.0 * std::numbers::pi * 330.0 * t) * std::exp (-t / 0.04);
        const auto n = noise.next();
        low += 0.15 * (n - low);
        y[i] = head + 0.8 * (n - low) * std::exp (-t / 0.07);
    }
    taper (y);
    return y;
}

/** Noise above about 5 kHz, decaying over 12 ms. */
std::vector<double> hat (Noise& noise)
{
    auto y = samples (0.06);
    double low = 0.0;
    for (std::size_t i = 0; i < y.size(); ++i)
    {
        const auto n = noise.next();
        low += 0.5 * (n - low);
        y[i] = (n - low) * std::exp (-at (i) / 0.012);
    }
    taper (y);
    return y;
}

void place (std::vector<double>& x, int step, const std::vector<double>& hit, double gain)
{
    const auto start = static_cast<std::size_t> (std::lround (step * kStep * kFs));
    for (std::size_t i = 0; i < hit.size() && start + i < x.size(); ++i)
        x[start + i] += gain * hit[i];
}

Clip mono (const std::vector<double>& x)
{
    Clip c;
    c.channels.emplace_back (x.size());
    std::transform (x.begin(), x.end(), c.channels[0].begin(), [] (double v) { return static_cast<float> (v); });
    return c;
}
} // namespace

Clip drumLoop()
{
    Noise noise;
    const auto k = kick (noise), s = snare (noise), h = hat (noise);
    auto x = samples (32 * kStep);

    // Bar 1: kick on 1, 3 and the "and" of 3, snare on 2 and 4, hi-hat on the eighths.
    for (const auto step : { 0, 8, 10 })
        place (x, step, k, 1.0);
    for (const auto step : { 4, 12 })
        place (x, step, s, 0.7);
    // Bar 2: kick on 1 and the "and" of 2, snare on 2 and a lone one on 3, then silence for the tail.
    for (const auto step : { 16, 22 })
        place (x, step, k, 1.0);
    for (const auto step : { 20, 24 })
        place (x, step, s, 0.7);
    for (int step = 0; step < 24; step += 2)
        place (x, step, h, step % 4 == 0 ? 0.3 : 0.2);

    auto peak = 0.0;
    for (const auto v : x)
        peak = std::max (peak, std::abs (v));
    for (auto& v : x)
        v *= 0.5 / peak;
    return mono (x);
}

Clip clicks()
{
    auto x = samples (3.0);
    x[0] = 0.5;
    return mono (x);
}

void fadeEnds (Clip& c)
{
    const auto n = std::min (c.length() / 2, static_cast<std::size_t> (0.01 * kFs));
    for (auto& ch : c.channels)
        for (std::size_t i = 0; i < n; ++i)
        {
            const auto g = static_cast<float> (0.5 - 0.5 * std::cos (std::numbers::pi * static_cast<double> (i) / static_cast<double> (n)));
            ch[i] *= g;
            ch[ch.size() - 1 - i] *= g;
        }
}
} // namespace roommatch::audition
