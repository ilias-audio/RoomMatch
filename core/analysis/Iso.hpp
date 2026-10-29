#pragma once

#include <array>
#include <cstddef>
#include <span>
#include <vector>

#include "analysis/Numeric.hpp"

// The ISO 3382 analysis of one impulse response at 48 kHz, an exact port of rirdb's analyser
// (rirdb/analysis/{preprocess,decay,energy,pipeline}.py with configs/analyzer_v1.yaml) over pyrato 1.1.0 and
// pyfar 0.8.1. Runs on a worker thread: it allocates, and a 4 s response takes tens of milliseconds.
// Its thresholds are absolute (digital silence below 1e-9), so give it responses at the training energy
// (the model bundle's iso_scale times a unit-energy response).
namespace roommatch::analysis
{
inline constexpr std::size_t kOctaves = 8;            // 63 Hz .. 8 kHz
inline constexpr std::size_t kBroadband = kOctaves;   // band index of the 44.5 Hz - 11.3 kHz band-pass
inline constexpr std::size_t kIsoBands = kOctaves + 1;
inline constexpr std::size_t kCurveStep = 48;         // decay curves are kept every 1 ms

enum class DecayMode
{
    failed,             // a noise floor is present but Lundeby's method found no intersection
    lundeby,            // noise-compensated decay, truncated at the intersection
    schroederNoFloor    // the response ends before any noise floor: the plain Schroeder integral
};

struct Measure
{
    double value = kNan;
    bool valid = false;
};

struct DecayCurve
{
    std::vector<double> db;           // 10 log10 of the normalised energy decay every kCurveStep samples, NaN after
                                      // the intersection
    Line t30Fit { kNan, kNan };       // the T30 regression, dB = intercept + slope * t (s); NaN when it did not run
};

struct IsoBand
{
    double centreHz = 0.0;            // nominal octave centre; 0 for the broadband band
    DecayMode mode = DecayMode::failed;
    double intersectionS = kNan;      // after the onset; the file end in schroederNoFloor mode
    double noisePower = kNan;         // the final noise estimate (mean square)
    double decayRangeDb = kNan;       // smoothed peak over the noise; +inf for a decay into digital silence
    Measure edt, t20, t30, ldt;       // valid when the decay range allows it (20, 35, 45, 45 dB)
    double tBest = kNan;              // T30 if valid, else T20 if valid
    Measure c50, c80, d50, ts;        // valid together: decay range >= 20 dB and intersection > 80 ms
    DecayCurve curve;
};

struct IsoResult
{
    bool analysed = false;            // false for silence, or under 50 ms from the onset
    std::size_t start = 0;            // input index of the analysed onset (after trimming digital silence)
    std::size_t length = 0;           // samples analysed (at most 15 s)
    double noisePower = kNan;         // mean square of the last 10 % of the trimmed input
    std::array<IsoBand, kIsoBands> bands {};
    double drrDb = kNan;              // full band, direct sound +-8 ms around its peak
    double directPeakMs = kNan;

    /** The ISO single number: the mean of the 500 Hz and 1 kHz values, NaN unless both are valid. */
    double mid (Measure IsoBand::*measure) const;
};

IsoResult analyseIso (std::span<const double> x);

/** The analyser's preprocessing alone (non-finite samples to zero, digital silence trimmed, cropped at the
    ISO 3382 onset, at most 15 s); empty where analyseIso would not analyse. */
std::vector<double> isoPrepare (std::span<const double> x);

/** The analyser's broadband band-pass (4th-order Butterworth, 44.5 Hz - 11.3 kHz, causal). */
std::vector<double> broadbandFilter (std::span<const double> x);

/** A normalised energy decay as the graphs draw it: dB every kCurveStep samples, and the T30 regression (pyrato's:
    the samples nearest -5 and -35 dB, least squares between them) when it reaches -35 dB, and does so before 95 %
    of its length if it has no noise floor (`noFloor`), as the analyser asks. */
DecayCurve decayCurve (std::span<const double> edc, bool noFloor);
} // namespace roommatch::analysis
