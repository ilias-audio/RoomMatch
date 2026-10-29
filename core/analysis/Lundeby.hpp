#pragma once

#include <optional>
#include <span>
#include <vector>

// Lundeby's noise-floor method as pyrato 1.1.0 implements it (edc.intersection_time_lundeby and
// edc.energy_decay_curve_lundeby, no time shift), for one band of an impulse response at 48 kHz.
namespace roommatch::analysis
{
struct LundebyFit
{
    double intersectionS = 0.0;   // where the late decay line meets the noise floor
    double lateRtS = 0.0;         // T60 of the last regression
    double noisePower = 0.0;      // the last noise estimate (mean square)
};

/** `energy` is the squared band signal, `windowS` the first smoothing block (pyrato's 800 / f + 10 ms, or 30 ms
    broadband) and `noisePower` the first noise estimate. Empty where pyrato fails, by an exception or by its
    "low SNR" warning. */
std::optional<LundebyFit> lundeby (std::span<const double> energy, double windowS, double noisePower);

/** The noise-compensated energy decay: the Schroeder integral up to the sample nearest the intersection plus
    noise * T_late * fs / (6 ln 10), normalised to its start; NaN from the intersection on. */
std::vector<double> lundebyDecay (std::span<const double> energy, const LundebyFit&);
} // namespace roommatch::analysis
