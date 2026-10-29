#include "conditioning/Input.hpp"

#include <stdexcept>

#include "conditioning/Resample.hpp"

namespace roommatch::conditioning
{
std::vector<double> selectChannel (const AudioFile& file, Channel channel)
{
    if (file.channels.empty())
        throw std::invalid_argument ("selectChannel: the file has no channels");

    const auto& left = file.channels[0];
    if (channel == Channel::left || file.channels.size() == 1)
        return { left.begin(), left.end() };

    const auto& right = file.channels[1];
    if (channel == Channel::right)
        return { right.begin(), right.end() };

    std::vector<double> mid (left.size());
    for (std::size_t i = 0; i < mid.size(); ++i)
        mid[i] = 0.5 * (static_cast<double> (left[i]) + static_cast<double> (right[i]));
    return mid;
}

std::vector<double> monoAt48k (const AudioFile& file, Channel channel)
{
    return resampleTo48k (selectChannel (file, channel), file.sampleRate);
}
} // namespace roommatch::conditioning
