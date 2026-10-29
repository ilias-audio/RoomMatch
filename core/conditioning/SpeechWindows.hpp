#pragma once

#include <cstddef>
#include <vector>

namespace roommatch::conditioning
{
/** The onset of a recording at 48 kHz: the first |x| above 1 % of its peak, minus 5 ms (clamped to 0), as
    the research evaluation of real recordings. */
std::size_t speechOnset (const std::vector<double>& x48);

/** Mean-square levels (dB, floored at -200) of the whole frames of `frame` samples from `start`. */
std::vector<double> frameLevels (const std::vector<double>& x48, std::size_t start, std::size_t frame);

/** speech_windows_v1: where the network listens in a recording. */
struct SpeechWindows
{
    std::size_t onset = 0;
    std::vector<std::size_t> starts;  // window starts (48 kHz samples), in time order; empty for silence
    std::vector<int> activeFrames;    // per window: its active 50 ms frames (of 80)
    std::vector<int> candidates;      // per candidate window (onset + k s): its active frames
    double thresholdDb = 0.0;         // a frame is active at or above this level
    double activeSeconds = 0.0;       // active time inside the windows: below 3 s the match gets much rougher

    bool shortOfSpeech() const { return activeSeconds < 3.0; }
};

/** speech_windows_v1 on a recording at 48 kHz. From the onset, a 50 ms frame is active when within 30 dB of
    the recording's 95th-percentile frame level (numpy's linear percentile). Candidate 4 s windows start
    every 1 s; a window scores its share of active frames. Windows are picked greedily by score (the
    earlier on ties), never overlapping, while the score is at least 0.5, at most 8; if none reaches 0.5
    the best one is kept. Less than 4 s of audio after the onset gives one window from the onset,
    zero-padded. Silence gives none. (FDN2FDN scripts/plugin/conditioning_ref.py.) */
SpeechWindows pickSpeechWindows (const std::vector<double>& x48);

/** The network's input for those windows: K x 192000 samples, row-major, zero past the recording's end. */
std::vector<float> windowAudio (const std::vector<double>& x48, const SpeechWindows&);
} // namespace roommatch::conditioning
