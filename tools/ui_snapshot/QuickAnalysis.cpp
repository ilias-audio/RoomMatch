#include "QuickAnalysis.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <numeric>

#include "dsp/Fft.hpp"

namespace roommatch::snapshot
{
namespace
{
constexpr double fs = 48000.0;

/** Where the decay meets the noise floor: the first 10 ms block after the peak within 10 dB of the noise, taken
    as the median block power over the second half of the IR (robust to a fade-out at the end, unlike the last
    10 %). Noise-free renders never meet it and return the full length. A stand-in for the Lundeby method. */
std::size_t noiseFloorIndex (const std::vector<double>& y)
{
    const auto block = static_cast<std::size_t> (0.01 * fs);
    std::vector<double> power;
    for (std::size_t i = 0; i + block <= y.size(); i += block)
    {
        double e = 0.0;
        for (auto j = i; j < i + block; ++j)
            e += y[j] * y[j];
        power.push_back (e / static_cast<double> (block));
    }
    std::vector<double> late (power.begin() + static_cast<long> (power.size() / 2), power.end());
    std::nth_element (late.begin(), late.begin() + static_cast<long> (late.size() / 2), late.end());
    const auto noise = late[late.size() / 2];
    const auto peak = static_cast<std::size_t> (std::distance (power.begin(), std::max_element (power.begin(), power.end())));
    if (noise <= 0.0 || power[peak] < 1e4 * noise)     // less than 40 dB of decay above the floor: treat as noise-free
        return y.size();
    for (auto b = peak; b < power.size(); ++b)
        if (power[b] < 10.0 * noise)
            return b * block;
    return y.size();
}

/** Schroeder curve in dB re its start, truncated where the decay meets the noise floor (NaN after it). */
std::vector<double> schroederDb (const std::vector<double>& y)
{
    const auto end = noiseFloorIndex (y);
    std::vector<double> edc (y.size(), std::nan (""));
    double acc = 0.0;
    for (std::size_t i = end; i-- > 0;)
        edc[i] = (acc += y[i] * y[i]);
    const auto total = edc[0];
    for (std::size_t i = 0; i < end; ++i)
        edc[i] = 10.0 * std::log10 (edc[i] / total + 1e-30);
    return edc;
}

std::vector<double> octaveBand (const std::vector<double>& x, double fc)
{
    const auto n = x.size();
    auto spec = dsp::rfft (x, 2 * n);
    for (std::size_t k = 0; k < spec.size(); ++k)
    {
        const auto f = std::max (static_cast<double> (k) * fs / static_cast<double> (2 * n), 1e-3);
        spec[k] *= 1.0 / std::sqrt (1.0 + std::pow (fc / std::numbers::sqrt2 / f, 8))
                   / std::sqrt (1.0 + std::pow (f / (fc * std::numbers::sqrt2), 8));
    }
    auto y = dsp::irfft (spec, 2 * n);
    y.resize (n);
    return y;
}

/** Decay time from a least-squares fit of the energy decay between `upper` and `lower` dB. */
double fitDecay (const std::vector<double>& edcDb, double upper, double lower)
{
    double n = 0, st = 0, sy = 0, stt = 0, sty = 0;
    for (std::size_t i = 0; i < edcDb.size(); ++i)
        if (edcDb[i] <= upper && edcDb[i] >= lower)
        {
            const auto t = static_cast<double> (i) / fs;
            n += 1; st += t; sy += edcDb[i]; stt += t * t; sty += t * edcDb[i];
        }
    if (n < 10)
        return std::nan ("");
    return -60.0 / ((n * sty - st * sy) / (n * stt - st * st));
}

std::size_t peakIndex (const std::vector<double>& x)
{
    return static_cast<std::size_t> (std::distance (x.begin(), std::max_element (x.begin(), x.end(), [] (double a, double b) {
        return std::abs (a) < std::abs (b);
    })));
}

double energyBetween (const std::vector<double>& x, std::size_t a, std::size_t b)
{
    double e = 0.0;
    for (auto i = a; i < std::min (b, x.size()); ++i)
        e += x[i] * x[i];
    return e;
}

struct Scalars
{
    double t30Mid, edtMid, c50, c80, d50, drr, ts;
};

Scalars scalars (const std::vector<double>& x)
{
    Scalars s {};
    s.t30Mid = 0.5 * (fitDecay (schroederDb (octaveBand (x, 500.0)), -5, -35) + fitDecay (schroederDb (octaveBand (x, 1000.0)), -5, -35));
    s.edtMid = 0.5 * (fitDecay (schroederDb (octaveBand (x, 500.0)), 0, -10) + fitDecay (schroederDb (octaveBand (x, 1000.0)), 0, -10));
    const auto p = peakIndex (x);
    const auto at = [&] (double ms) { return p + static_cast<std::size_t> (ms * 1e-3 * fs); };
    const auto total = energyBetween (x, p, x.size());
    s.c50 = 10.0 * std::log10 (energyBetween (x, p, at (50)) / energyBetween (x, at (50), x.size()));
    s.c80 = 10.0 * std::log10 (energyBetween (x, p, at (80)) / energyBetween (x, at (80), x.size()));
    s.d50 = energyBetween (x, p, at (50)) / total;
    const auto half = static_cast<std::size_t> (0.008 * fs);
    const auto d = energyBetween (x, p > half ? p - half : 0, p + half + 1);
    s.drr = 10.0 * std::log10 (d / energyBetween (x, p + half + 1, x.size()));
    double num = 0.0;
    for (auto i = p; i < x.size(); ++i)
        num += static_cast<double> (i - p) / fs * x[i] * x[i];
    s.ts = num / total;
    return s;
}

/** Energy decay relief: Hann STFT 4096 / hop 480, backward-integrated per bin, dB re the maximum. */
void relief (const std::vector<double>& x, std::vector<float>& outDb, int& frames, int& bins, std::vector<float>& hz)
{
    constexpr std::size_t nfft = 4096, hop = 480;
    const auto kLo = static_cast<std::size_t> (50.0 * nfft / fs), kHi = static_cast<std::size_t> (20000.0 * nfft / fs);
    bins = static_cast<int> (kHi - kLo + 1);
    frames = static_cast<int> ((x.size() - nfft) / hop + 1);
    hz.clear();
    for (auto k = kLo; k <= kHi; ++k)
        hz.push_back (static_cast<float> (static_cast<double> (k) * fs / nfft));

    std::vector<double> power (static_cast<std::size_t> (frames * bins));
    std::vector<double> frame (nfft);
    for (int f = 0; f < frames; ++f)
    {
        for (std::size_t i = 0; i < nfft; ++i)
            frame[i] = x[static_cast<std::size_t> (f) * hop + i] * (0.5 - 0.5 * std::cos (2.0 * std::numbers::pi * static_cast<double> (i) / nfft));
        const auto spec = dsp::rfft (frame, nfft);
        for (auto k = kLo; k <= kHi; ++k)
            power[static_cast<std::size_t> (f * bins) + (k - kLo)] = std::norm (spec[k]);
    }
    for (int b = 0; b < bins; ++b)
    {
        double acc = 0.0;
        for (int f = frames; f-- > 0;)
            power[static_cast<std::size_t> (f * bins + b)] = (acc += power[static_cast<std::size_t> (f * bins + b)]);
    }
    const auto peak = *std::max_element (power.begin(), power.end());
    outDb.resize (power.size());
    for (std::size_t i = 0; i < power.size(); ++i)
        outDb[i] = static_cast<float> (10.0 * std::log10 (power[i] / peak + 1e-30));
}

/** 1/24-octave power of the whole IR, dB re the band nearest 1 kHz. */
std::vector<float> spectrum (const std::vector<double>& x, const std::vector<float>& centres)
{
    const auto n = x.size();
    const auto spec = dsp::rfft (x, n);
    std::vector<float> out;
    double ref = 1.0;
    for (const auto c : centres)
    {
        const auto lo = c * std::pow (2.0, -1.0 / 48.0), hi = c * std::pow (2.0, 1.0 / 48.0);
        double sum = 0.0;
        int count = 0;
        for (auto k = static_cast<std::size_t> (std::ceil (lo * n / fs)); k < spec.size() && static_cast<double> (k) * fs / n < hi; ++k, ++count)
            sum += std::norm (spec[k]);
        out.push_back (static_cast<float> (count > 0 ? sum / count : std::nan ("")));
    }
    const auto it = std::min_element (centres.begin(), centres.end(), [] (float a, float b) { return std::abs (a - 1000.0f) < std::abs (b - 1000.0f); });
    ref = out[static_cast<std::size_t> (std::distance (centres.begin(), it))];
    for (auto& v : out)
        v = static_cast<float> (10.0 * std::log10 (v / ref));
    return out;
}

juce::String fmt (double v, int digits, const char* unit)
{
    if (! std::isfinite (v))
        return "n/a";
    return (digits == 0 ? juce::String (juce::roundToInt (v)) : juce::String (v, digits)) + unit;
}
} // namespace

void analyse (const std::vector<double>& reference, const std::vector<double>& match, ui::ViewModel& m)
{
    for (int k = 0; k < 8; ++k)
    {
        const auto fc = k == 0 ? 63.0 : 125.0 * std::pow (2.0, k - 1);
        m.decayReference[static_cast<std::size_t> (k)] = static_cast<float> (fitDecay (schroederDb (octaveBand (reference, fc)), -5, -35));
        m.decayMeasured[static_cast<std::size_t> (k)] = static_cast<float> (fitDecay (schroederDb (octaveBand (match, fc)), -5, -35));
    }

    const auto refEdc = schroederDb (reference), matchEdc = schroederDb (match);
    const auto floorAt = noiseFloorIndex (reference);
    m.noiseFloorSec = floorAt < reference.size() ? static_cast<float> (static_cast<double> (floorAt) / fs) : -1.0f;
    m.edcTimeSec.clear();
    m.edcReferenceDb.clear();
    m.edcMatchDb.clear();
    for (std::size_t i = 0; i < reference.size(); i += 240)
    {
        m.edcTimeSec.push_back (static_cast<float> (static_cast<double> (i) / fs));
        m.edcReferenceDb.push_back (static_cast<float> (refEdc[i]));
        m.edcMatchDb.push_back (static_cast<float> (matchEdc[i]));
    }

    relief (reference, m.reliefReferenceDb, m.reliefFrames, m.reliefBins, m.reliefFrequencyHz);
    relief (match, m.reliefMatchDb, m.reliefFrames, m.reliefBins, m.reliefFrequencyHz);
    m.reliefSeconds = static_cast<float> (reference.size() / fs);

    m.spectrumFrequencyHz.clear();
    for (auto f = 20.0f; f <= 20000.0f; f *= std::pow (2.0f, 1.0f / 24.0f))
        m.spectrumFrequencyHz.push_back (f);
    m.spectrumReferenceDb = spectrum (reference, m.spectrumFrequencyHz);
    m.spectrumMatchDb = spectrum (match, m.spectrumFrequencyHz);

    const auto s = scalars (match), r = scalars (reference);
    m.numbers = { { "T30", fmt (s.t30Mid, 2, " s"), fmt (r.t30Mid, 2, ""), "Decay time, mid frequencies" },
                  { "EDT", fmt (s.edtMid, 2, " s"), fmt (r.edtMid, 2, ""), "Early decay time" },
                  { "C50", fmt (s.c50, 1, " dB"), fmt (r.c50, 1, ""), "Clarity for speech" },
                  { "C80", fmt (s.c80, 1, " dB"), fmt (r.c80, 1, ""), "Clarity for music" },
                  { "D50", fmt (100.0 * s.d50, 0, "%"), fmt (100.0 * r.d50, 0, "%"), "Definition" },
                  { "DRR", fmt (s.drr, 1, " dB"), fmt (r.drr, 1, ""), "Direct-to-reverberant ratio" },
                  { "Ts", fmt (1000.0 * s.ts, 0, " ms"), fmt (1000.0 * r.ts, 0, ""), "Centre time" } };

    m.cardEnvelopeDb.clear();
    const auto frame = static_cast<std::size_t> (0.01 * fs);
    double peak = 1e-30;
    std::vector<double> rms;
    for (std::size_t i = 0; i + frame <= reference.size(); i += frame)
    {
        rms.push_back (std::sqrt (energyBetween (reference, i, i + frame) / static_cast<double> (frame)));
        peak = std::max (peak, rms.back());
    }
    for (const auto v : rms)
        m.cardEnvelopeDb.push_back (static_cast<float> (20.0 * std::log10 (v / peak + 1e-12)));
    m.cardSeconds = static_cast<float> (reference.size() / fs);
}
} // namespace roommatch::snapshot
