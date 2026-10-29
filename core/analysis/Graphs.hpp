#pragma once

#include <array>
#include <cstddef>
#include <span>
#include <vector>

#include "analysis/Iso.hpp"

// The data behind the plugin's graphs, at 48 kHz, on a worker thread (these allocate). Each follows a Python
// reference; FDN2FDN scripts/plugin/make_golden_analysis.py writes the golden data that pins them.
namespace roommatch::analysis
{
// ------------------------------------------------------------------ energy decay relief

// rirdb sums 2048-point bins into 1/12 octaves, which leaves the bands below about 400 Hz without a bin; the plugin
// draws the relief per bin on a log axis, from a 4096-point FFT (11.7 Hz bins).
inline constexpr std::size_t kReliefFft = 4096;
inline constexpr std::size_t kReliefHop = 480;         // 10 ms
inline constexpr std::size_t kReliefMaxFrames = 400;   // 4 s

struct Relief
{
    std::size_t firstBin = 0;   // bin k is at k * kFs / kReliefFft Hz; the map holds 50 Hz .. 20 kHz
    std::size_t bins = 0;
    std::size_t frames = 0;     // frame j starts at j * 10 ms
    std::vector<double> db;     // [bin * frames + frame]: dB re the map's maximum, NaN where masked

    double hz (std::size_t bin) const { return rfftHz (firstBin + bin, kReliefFft); }
};

/** rirdb's energy decay relief (Hann STFT from t = 0, zero-padded at the end; every bin's power integrated
    backwards over the frames; dB re the global maximum), per bin with a 4096-point FFT. `x` is cut or
    zero-padded to `length` samples (at least kReliefFft): give a reference and a render the same length.
    With `maskAfterS` (8 octave intersection times, 63 Hz .. 8 kHz, see octaveIntersections) a frame starting
    at or after its bin's octave intersection is NaN, so the map stops at the reference's noise floor; a NaN
    time masks nothing. */
Relief energyDecayRelief (std::span<const double> x, std::size_t length, std::span<const double> maskAfterS = {});

/** The noise-floor intersection of each octave of an analysis, in seconds from the start of its input. */
std::array<double, kOctaves> octaveIntersections (const IsoResult&);

// ------------------------------------------------------------------ spectra

struct BandLevels
{
    std::vector<double> centresHz;
    std::vector<double> db;
};

/** rirdb's magnitude_response at 1/24 octave (20 Hz .. 20 kHz, anchored at 1 kHz): the mean power of the whole
    response's FFT bins in each band, dB re the 1 kHz band; NaN for a band with no bin or past Nyquist. */
BandLevels powerResponse (std::span<const double> x);

/** Third-octave levels in the three windows of real_rir_eval's colour_err, measured from the response's own
    peak: direct -0.5 .. 2.5 ms (bands from 500 Hz), early 2.5 .. 50 ms (from 125 Hz), late 50 ms to `lateEnd`
    (from 79 Hz). Hann window; each window's overall level is removed (dB re the window's total). colour_err's
    difference for a target and a prediction is the prediction's levels minus the target's. A window under 32
    samples has NaN levels. */
struct Colour
{
    BandLevels direct, early, late;
};
inline constexpr std::size_t kReferencePeakSearch = 480;   // colour_err looks for the target's peak in 10 ms
inline constexpr std::size_t kRenderPeakSearch = 960;      // and for the prediction's in 20 ms
Colour colourWindows (std::span<const double> x, std::size_t peakSearch, std::size_t lateEnd);

/** The late window's end for a reference and the renders compared with it (real_rir_eval: the reference's
    broadband intersection, at least 100 ms, at most its last non-zero sample). */
std::size_t lateWindowEnd (std::span<const double> reference, const IsoResult& referenceIso);

// ------------------------------------------------------------------ envelopes and decay

inline constexpr std::size_t kEnvelopeFrames = 100;   // 1 ms frames over the first 100 ms

/** Mean square of each 1 ms frame of the first 100 ms (zero-padded), as real_rir_eval's early_env_err. */
std::array<double, kEnvelopeFrames> earlyEnvelope (std::span<const double> x);

/** Those powers in dB re `refPower` (the reference's loudest frame, for a reference and its renders alike),
    floored 60 dB below it. */
std::array<double, kEnvelopeFrames> envelopeDb (const std::array<double, kEnvelopeFrames>& power, double refPower);

/** The plain Schroeder decay of the analyser's broadband band (after its preprocessing), every kCurveStep
    samples, with the T30 regression: the decay curve of a noise-free render. A measured reference uses its
    noise-compensated curve, IsoResult::bands[kBroadband].curve. */
DecayCurve schroederCurve (std::span<const double> x);

// ------------------------------------------------------------------ numbers row

struct Numbers
{
    double t30MidS = kNan, edtMidS = kNan;   // ISO single numbers: mean of 500 Hz and 1 kHz, NaN unless both valid
    double c50Db = kNan, c80Db = kNan, d50 = kNan, tsS = kNan;
    double drrDb = kNan;
};
Numbers numbers (const IsoResult&);
} // namespace roommatch::analysis
