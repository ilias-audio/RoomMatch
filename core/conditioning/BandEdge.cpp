#include "conditioning/BandEdge.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>

#include "conditioning/Input.hpp"
#include "dsp/Fft.hpp"

namespace roommatch::conditioning
{
namespace
{
constexpr double nan = std::numeric_limits<double>::quiet_NaN();

/** scipy.signal.welch(x, 48000, nperseg) with its defaults; the window as scipy builds it. */
std::vector<double> welchPsd (const std::vector<double>& x, std::size_t nperseg)
{
    constexpr double fs = kFs;
    const auto noverlap = nperseg / 2;
    const auto hop = nperseg - noverlap;
    const auto segments = (x.size() - noverlap) / hop;

    std::vector<double> w (nperseg);
    const auto step = 2.0 * std::numbers::pi / static_cast<double> (nperseg);
    double squares = 0.0;
    for (std::size_t k = 0; k < nperseg; ++k)
    {
        w[k] = 0.5 + 0.5 * std::cos (static_cast<double> (k) * step - std::numbers::pi);
        squares += w[k] * w[k];
    }
    const auto scale = 1.0 / std::sqrt (squares / (1.0 / fs));   // density: |X|^2 / (fs sum w^2)

    std::vector<double> psd (nperseg / 2 + 1, 0.0), seg (nperseg);
    for (std::size_t p = 0; p < segments; ++p)
    {
        const auto* s = x.data() + p * hop;
        double mean = 0.0;
        for (std::size_t k = 0; k < nperseg; ++k)
            mean += s[k];
        mean /= static_cast<double> (nperseg);
        for (std::size_t k = 0; k < nperseg; ++k)
            seg[k] = (s[k] - mean) * (w[k] * scale);
        const auto spec = dsp::rfft (seg, nperseg);
        for (std::size_t k = 0; k < psd.size(); ++k)
            psd[k] += std::norm (spec[k]);
    }
    for (std::size_t k = 0; k < psd.size(); ++k)
    {
        psd[k] /= static_cast<double> (segments);
        if (k > 0 && (nperseg % 2 == 1 || k < nperseg / 2))   // one-sided: every bin but DC and Nyquist twice
            psd[k] *= 2.0;
    }
    return psd;
}
} // namespace

BandLevels sixthOctaveLevels (const std::vector<double>& x)
{
    constexpr double fs = kFs;
    const auto halfTone = std::pow (2.0, 1.0 / 12.0);
    BandLevels out;
    for (int k = 0; k < 60; ++k)
    {
        const auto c = 1000.0 * std::pow (2.0, static_cast<double> (k) / 6.0);
        if (c * halfTone < 0.98 * std::min (fs / 2.0, 24000.0))
            out.centresHz.push_back (c);
    }

    const auto nperseg = std::min<std::size_t> (x.size(), 4096);   // 2^int(log2(fs / 10))
    const auto psd = nperseg > 0 ? welchPsd (x, nperseg) : std::vector<double> {};
    const auto binHz = 1.0 / (static_cast<double> (nperseg) * (1.0 / fs));   // numpy's rfftfreq
    const auto down = std::pow (2.0, -1.0 / 12.0);
    for (const auto c : out.centresHz)
    {
        double sum = 0.0;
        int count = 0;
        for (std::size_t k = 0; k < psd.size(); ++k)
        {
            const auto f = static_cast<double> (k) * binHz;
            if (f >= c * down && f < c * halfTone)
            {
                sum += psd[k];
                ++count;
            }
        }
        out.levelsDb.push_back (count > 0 ? 10.0 * std::log10 (sum / count + 1e-30) : nan);
    }
    return out;
}

double bandEdgeHz (const std::vector<double>& window48, int nativeRate)
{
    auto n = window48.size();
    while (n > 0 && window48[n - 1] == 0.0)
        --n;
    if (n == 0)
        n = window48.size();
    const auto bands = sixthOctaveLevels ({ window48.begin(), window48.begin() + static_cast<std::ptrdiff_t> (n) });
    const auto& c = bands.centresHz;
    const auto& lev = bands.levelsDb;

    // The first band >= 2 kHz at least 30 dB above every band from two higher (NaN anywhere: no cliff).
    auto edge = nan;
    for (std::size_t i = 0; i + 2 < c.size() && std::isnan (edge); ++i)
    {
        if (c[i] < 2000.0)
            continue;
        auto above = -std::numeric_limits<double>::infinity();
        for (std::size_t j = i + 2; j < lev.size(); ++j)
            above = std::isnan (lev[j]) ? nan : std::max (above, lev[j]);
        if (lev[i] - above >= 30.0)
            edge = c[i] * std::pow (2.0, 1.0 / 12.0);
    }

    if (nativeRate > 0 && nativeRate < 44100)
    {
        const auto cap = 0.95 * nativeRate / 2.0;
        edge = std::isfinite (edge) ? std::min (edge, cap) : cap;
    }
    return ! std::isfinite (edge) || edge >= 20000.0 ? 23000.0 : edge;
}
} // namespace roommatch::conditioning
