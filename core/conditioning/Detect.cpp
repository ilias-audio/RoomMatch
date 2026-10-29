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
constexpr double maxRiseDb = 14.5;
} // namespace

Detection detect (const std::vector<double>& x48)
{
    Detection d;
    const auto silent = std::all_of (x48.begin(), x48.end(), [] (double v) { return v == 0.0; });
    const auto levels = silent ? std::vector<double> {} : frameLevels (x48, speechOnset (x48), envelopeFrame);
    if (! levels.empty())
    {
        const auto peak = static_cast<std::size_t> (std::max_element (levels.begin(), levels.end()) - levels.begin());
        auto lowest = levels[peak];
        for (auto j = peak; j < levels.size(); ++j)
        {
            lowest = std::min (lowest, levels[j]);
            d.riseDb = std::max (d.riseDb, levels[j] - lowest);
        }
        d.peakSeconds = static_cast<double> (peak * envelopeFrame) / kFs;
    }
    d.kind = d.peakSeconds <= peakWithinSeconds && d.riseDb <= maxRiseDb ? Kind::impulseResponse : Kind::recording;
    return d;
}
} // namespace roommatch::conditioning
