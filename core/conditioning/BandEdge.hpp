#pragma once

#include <vector>

namespace roommatch::conditioning
{
/** 1/6-octave levels of a 48 kHz signal: centres 1000 * 2^(k/6) while the band's top is below 98 % of
    24 kHz (27 centres, to 20.2 kHz), each the mean of a Welch PSD (periodic Hann 4096 or the signal's
    length if shorter, 50 % overlap, constant detrend, density, mean) over [centre 2^-1/12, centre
    2^1/12), in dB; NaN for a band with no bin. (FDN2FDN bandwidth_audit.band_levels.) */
struct BandLevels
{
    std::vector<double> centresHz;
    std::vector<double> levelsDb;
};
BandLevels sixthOctaveLevels (const std::vector<double>& x48);

/** cliff_edge_v1: the band edge the reverb is held at (Hz), from an IR's 4 s window at 48 kHz.
    The window loses its trailing zeros; then the first band from 2 kHz that sits >= 30 dB above every band
    from two bands higher up is a filter cliff (a resampler or anti-alias filter, a hidden low-pass; air
    absorption and transducer roll-off fall more gently), and the edge is that band's top. A file recorded
    below 44.1 kHz is capped at 0.95 x its Nyquist. Anything >= 20 kHz means no cut: 23000.
    (FDN2FDN build_rir_bank.band_edge.) Allocates: worker threads only. */
double bandEdgeHz (const std::vector<double>& window48, int nativeRate);
} // namespace roommatch::conditioning
