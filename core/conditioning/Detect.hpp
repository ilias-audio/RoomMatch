#pragma once

#include <vector>

namespace roommatch::conditioning
{
enum class Kind
{
    impulseResponse,
    recording,
    silent          // nothing after the onset: the caller refuses the file
};

/** detect_v2's guess and the two measurements it rests on. */
struct Detection
{
    Kind kind = Kind::recording;
    double peakSeconds = 0.0;  // when the 10 ms envelope's loudest frame starts, after the speech onset
    double riseDb = 0.0;       // the most the envelope climbs back above its running minimum after that
};

/** detect_v2, on a file at 48 kHz: an impulse response peaks within 0.6 s of its onset and then only decays,
    so its 10 ms envelope, floored 40 dB below that peak, never climbs more than 13.5 dB above its running
    minimum; speech keeps starting new syllables. The floor keeps background noise, file-end artefacts and runs
    of exact zeros far down a tail from counting. Rule and thresholds were chosen on validation IRs and DAPS /
    dEchorate recordings and checked once on held-out ones, 99.3 % right (FDN2FDN scripts/plugin/
    tune_detector.py). A guess: the user can override it. */
Detection detect (const std::vector<double>& x48);
} // namespace roommatch::conditioning
