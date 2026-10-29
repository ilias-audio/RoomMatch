#pragma once

#include <vector>

namespace roommatch::conditioning
{
inline constexpr int kFs = 48000;       // the network hears 48 kHz ...
inline constexpr int kWindow = 192000;  // ... in 4 s windows

/** A decoded file: planar channels at the file's own sample rate. */
struct AudioFile
{
    int sampleRate = kFs;
    std::vector<std::vector<float>> channels;
};

/** The channel menu. Left is channel 0, the research rule for a user file. */
enum class Channel
{
    left,
    right,
    mid
};

/** One channel as doubles: channel 0, channel 1, or their mean. A mono file gives channel 0 for all three. */
std::vector<double> selectChannel (const AudioFile&, Channel);

/** selectChannel, resampled to 48 kHz (resampleTo48k). Allocates: worker threads only. */
std::vector<double> monoAt48k (const AudioFile&, Channel);
} // namespace roommatch::conditioning
