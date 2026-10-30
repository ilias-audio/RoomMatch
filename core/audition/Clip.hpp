#pragma once

#include <cstddef>
#include <vector>

namespace roommatch::audition
{
inline constexpr double kFs = 48000.0;   // clips are kept at the engine's rate

/** Sound to listen to the reverb with, or the loaded file itself: one or two planar channels at 48 kHz, all of
    the same length. */
struct Clip
{
    std::vector<std::vector<float>> channels;

    std::size_t length() const noexcept { return channels.empty() ? 0 : channels.front().size(); }
};

/** A dry drum loop made here, so it needs no file and no licence: kick, snare and closed hi-hat at 100 bpm over
    two bars (4.8 s), the second bar ending on a lone snare and 0.9 s of silence so the room's tail can be heard.
    Mono, peak 0.5. The same samples on every call. */
Clip drumLoop();

/** One click (a single sample at 0.5) every 3 s, mono: through the Reference monitor it plays the impulse
    response itself, through Match the reverb's. */
Clip clicks();

/** Raised-cosine fades of 10 ms at both ends, so a file looped or stopped never clicks. */
void fadeEnds (Clip&);
} // namespace roommatch::audition
