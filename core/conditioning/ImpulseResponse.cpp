#include "conditioning/ImpulseResponse.hpp"

#include <algorithm>
#include <cmath>

#include "conditioning/BandEdge.hpp"

namespace roommatch::conditioning
{
namespace
{
constexpr std::size_t referenceMax = 15 * static_cast<std::size_t> (kFs);
constexpr std::size_t directSearch = 480;   // the direct sound's peak: the largest |x| in the first 10 ms
} // namespace

long irOnsetRaw (const std::vector<double>& x)
{
    std::size_t peakAt = 0;
    double peak = 0.0;
    for (std::size_t i = 0; i < x.size(); ++i)
        if (x[i] * x[i] > peak)
        {
            peak = x[i] * x[i];
            peakAt = i;
        }
    if (peakAt == 0)
        return 0;

    for (std::size_t i = 0; i <= peakAt; ++i)
        if (x[i] * x[i] / peak >= 0.01)   // pyfar: 10^(-20/10), the energy ratio to the peak
            return static_cast<long> (i) - 1;
    return 0;
}

std::size_t irOnset (const std::vector<double>& x48)
{
    return static_cast<std::size_t> (std::max (irOnsetRaw (x48), 0L));
}

PreparedIr prepareIr (const AudioFile& file, Channel channel)
{
    const auto x = monoAt48k (file, channel);
    PreparedIr ir;
    ir.onset = irOnset (x);

    const auto available = x.size() - ir.onset;
    const auto first = x.begin() + static_cast<std::ptrdiff_t> (ir.onset);
    ir.window.assign (kWindow, 0.0);
    std::copy_n (first, std::min (available, static_cast<std::size_t> (kWindow)), ir.window.begin());
    ir.reference.assign (first, first + static_cast<std::ptrdiff_t> (std::min (available, referenceMax)));

    double energy = 0.0;
    for (std::size_t i = 0; i < ir.reference.size() && i < static_cast<std::size_t> (kWindow); ++i)
        energy += ir.reference[i] * ir.reference[i];
    std::size_t direct = 0;
    for (std::size_t i = 1; i < ir.reference.size() && i < directSearch; ++i)
        if (std::abs (ir.reference[i]) > std::abs (ir.reference[direct]))
            direct = i;
    const auto sign = ! ir.reference.empty() && ir.reference[direct] < 0.0 ? -1.0 : 1.0;
    ir.referenceGain = energy > 0.0 ? sign / std::sqrt (energy) : sign;
    for (auto& v : ir.reference)
        v *= ir.referenceGain;

    ir.edgeHz = bandEdgeHz (ir.window, file.sampleRate);
    return ir;
}
} // namespace roommatch::conditioning
