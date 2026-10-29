#pragma once

#include <cstddef>
#include <vector>

#include "conditioning/Input.hpp"

namespace roommatch::conditioning
{
/** pyfar's find_impulse_response_start (threshold 20 dB) on a 48 kHz signal: one sample before the first
    sample, up to the peak, whose energy is within 20 dB of the peak's. -1 when sample 0 already is (the
    research crop then keeps nothing); 0 when the peak is sample 0 or the signal is empty. */
long irOnsetRaw (const std::vector<double>& x48);

/** ir_onset_v1's onset: irOnsetRaw clamped to >= 0. */
std::size_t irOnset (const std::vector<double>& x48);

/** An impulse response conditioned for the network (ir_onset_v1) and for listening and analysis. */
struct PreparedIr
{
    std::size_t onset = 0;          // in the 48 kHz channel
    std::vector<double> window;     // the network's input: 192000 samples from the onset, zero-padded; the
                                    // graph sets its level
    std::vector<double> reference;  // the onset-cropped IR up to 15 s (a 4 s crop would cut a cathedral's
                                    // tail), unit energy over its first 4 s, direct peak positive
    double referenceGain = 1.0;     // reference = cropped IR x referenceGain; negative when the polarity
                                    // was flipped, so A/B crossfades with the reverb never cancel
    double edgeHz = 23000.0;        // cliff_edge_v1 band edge of the window (>= 20 kHz means none)
};

/** ir_onset_v1 and cliff_edge_v1 on a decoded file: the channel, 48 kHz, the onset, the window, the
    reference and the band edge. Allocates: worker threads only. */
PreparedIr prepareIr (const AudioFile&, Channel = Channel::left);
} // namespace roommatch::conditioning
