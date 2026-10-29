#include "conditioning/Detect.hpp"

#include <algorithm>

#include "conditioning/Input.hpp"
#include "conditioning/SpeechWindows.hpp"

namespace roommatch::conditioning
{
namespace
{
constexpr std::size_t envelopeFrame = 480;   // 10 ms
constexpr double peakWithinSeconds = 0.6;
constexpr double maxRiseDb = 13.5;
constexpr double floorBelowPeakDb = 40.0;
} // namespace

Detection detect (const std::vector<double>& x48)
{
    Detection d;
    const auto silent = std::all_of (x48.begin(), x48.end(), [] (double v) { return v == 0.0; });
    const auto levels = silent ? std::vector<double> {} : frameLevels (x48, speechOnset (x48), envelopeFrame);
    if (levels.empty())
    {
        d.kind = Kind::silent;
        return d;
    }
    const auto peak = static_cast<std::size_t> (std::max_element (levels.begin(), levels.end()) - levels.begin());
    const auto floor = levels[peak] - floorBelowPeakDb;
    auto lowest = levels[peak];
    for (auto j = peak; j < levels.size(); ++j)
    {
        const auto level = std::max (levels[j], floor);
        lowest = std::min (lowest, level);
        d.riseDb = std::max (d.riseDb, level - lowest);
    }
    d.peakSeconds = static_cast<double> (peak * envelopeFrame) / kFs;
    d.kind = d.peakSeconds <= peakWithinSeconds && d.riseDb <= maxRiseDb ? Kind::impulseResponse : Kind::recording;
    return d;
}
} // namespace roommatch::conditioning
