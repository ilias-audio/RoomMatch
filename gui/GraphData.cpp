#include "GraphData.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

#include "analysis/Graphs.hpp"
#include "analysis/Iso.hpp"
#include "engines/fdn_b/Params.hpp"

namespace roommatch::ui
{
namespace
{
constexpr auto nan = std::numeric_limits<float>::quiet_NaN();

std::vector<double> scaled (const std::vector<double>& x, double factor)
{
    auto y = x;
    for (auto& v : y)
        v *= factor;
    return y;
}

juce::String fmt (double v, int digits, const char* unit)
{
    if (! std::isfinite (v))
        return "n/a";
    return (digits == 0 ? juce::String (juce::roundToInt (v)) : juce::String (v, digits)) + unit;
}

std::vector<float> floats (const std::vector<double>& x)
{
    std::vector<float> out (x.size());
    std::transform (x.begin(), x.end(), out.begin(), [] (double v) { return static_cast<float> (v); });
    return out;
}

/** The relief as the chart reads it: frame-major floats (the analysis keeps it bin-major). */
std::vector<float> frameMajor (const analysis::Relief& r)
{
    std::vector<float> out (r.frames * r.bins);
    for (std::size_t b = 0; b < r.bins; ++b)
        for (std::size_t f = 0; f < r.frames; ++f)
            out[f * r.bins + b] = static_cast<float> (r.db[b * r.frames + f]);
    return out;
}
} // namespace

struct ReferenceAnalysis
{
    double isoScale = 1.0;
    std::size_t length = 0;
    analysis::IsoResult iso;
    analysis::Relief relief;            // masked after each octave's noise-floor intersection
    analysis::BandLevels spectrum;
    analysis::Numbers numbers;
    std::vector<float> envelopeDb;      // the card: 10 ms RMS, dB re the loudest frame
};

std::shared_ptr<const ReferenceAnalysis> analyseReference (const std::vector<double>& reference, double isoScale)
{
    auto a = std::make_shared<ReferenceAnalysis>();
    a->isoScale = isoScale;
    a->length = reference.size();
    a->iso = analysis::analyseIso (scaled (reference, isoScale));
    const auto intersections = analysis::octaveIntersections (a->iso);
    a->relief = analysis::energyDecayRelief (reference, reference.size(), intersections);
    a->spectrum = analysis::powerResponse (reference);
    a->numbers = analysis::numbers (a->iso);

    const auto frame = static_cast<std::size_t> (0.01 * fdnb::kFs);
    std::vector<double> rms;
    auto peak = 1e-30;
    for (std::size_t i = 0; i + frame <= reference.size(); i += frame)
    {
        auto e = 0.0;
        for (auto j = i; j < i + frame; ++j)
            e += reference[j] * reference[j];
        rms.push_back (std::sqrt (e / static_cast<double> (frame)));
        peak = std::max (peak, rms.back());
    }
    for (const auto v : rms)
        a->envelopeDb.push_back (static_cast<float> (20.0 * std::log10 (v / peak + 1e-12)));
    return a;
}

void fillGraphs (ViewModel& m, const ReferenceAnalysis& ref, const std::vector<double>& match)
{
    const auto iso = analysis::analyseIso (scaled (match, ref.isoScale));
    const auto relief = analysis::energyDecayRelief (match, ref.length);
    const auto spectrum = analysis::powerResponse (match);
    const auto curve = analysis::schroederCurve (scaled (match, ref.isoScale));

    // Decay per octave, 63 Hz .. 8 kHz: T30, else T20, where the analysis finds them valid.
    for (std::size_t k = 0; k < analysis::kOctaves; ++k)
    {
        m.decayReference[k] = static_cast<float> (ref.iso.bands[k].tBest);
        m.decayMeasured[k] = static_cast<float> (iso.bands[k].tBest);
    }

    // Broadband energy decay from each response's onset: the reference's noise-compensated curve (it ends at the
    // noise floor), the reverb's plain Schroeder curve.
    const auto& bb = ref.iso.bands[analysis::kBroadband];
    const auto& refCurve = bb.curve.db;
    const auto points = std::max (refCurve.size(), curve.db.size());
    m.edcTimeSec.resize (points);
    m.edcReferenceDb.resize (points);
    m.edcMatchDb.resize (points);
    for (std::size_t i = 0; i < points; ++i)
    {
        m.edcTimeSec[i] = static_cast<float> (static_cast<double> (i * analysis::kCurveStep) / fdnb::kFs);
        m.edcReferenceDb[i] = i < refCurve.size() ? static_cast<float> (refCurve[i]) : nan;
        m.edcMatchDb[i] = i < curve.db.size() ? static_cast<float> (curve.db[i]) : nan;
    }
    m.noiseFloorSec = bb.mode == analysis::DecayMode::lundeby && std::isfinite (bb.intersectionS)
                          ? static_cast<float> (bb.intersectionS)
                          : -1.0f;

    // Energy decay relief: the same frames and bins for both.
    m.reliefFrames = static_cast<int> (ref.relief.frames);
    m.reliefBins = static_cast<int> (ref.relief.bins);
    m.reliefSeconds = static_cast<float> (static_cast<double> (ref.relief.frames * analysis::kReliefHop) / fdnb::kFs);
    m.reliefFrequencyHz.resize (ref.relief.bins);
    for (std::size_t b = 0; b < ref.relief.bins; ++b)
        m.reliefFrequencyHz[b] = static_cast<float> (ref.relief.hz (b));
    m.reliefReferenceDb = frameMajor (ref.relief);
    m.reliefMatchDb = frameMajor (relief);

    m.spectrumFrequencyHz = floats (ref.spectrum.centresHz);
    m.spectrumReferenceDb = floats (ref.spectrum.db);
    m.spectrumMatchDb = floats (spectrum.db);

    const auto s = analysis::numbers (iso);
    const auto& r = ref.numbers;
    m.numbers = { { "T30", fmt (s.t30MidS, 2, " s"), fmt (r.t30MidS, 2, ""), "Decay time, mid frequencies" },
                  { "EDT", fmt (s.edtMidS, 2, " s"), fmt (r.edtMidS, 2, ""), "Early decay time" },
                  { "C50", fmt (s.c50Db, 1, " dB"), fmt (r.c50Db, 1, ""), "Clarity for speech" },
                  { "C80", fmt (s.c80Db, 1, " dB"), fmt (r.c80Db, 1, ""), "Clarity for music" },
                  { "D50", fmt (100.0 * s.d50, 0, "%"), fmt (100.0 * r.d50, 0, "%"), "Definition" },
                  { "DRR", fmt (s.drrDb, 1, " dB"), fmt (r.drrDb, 1, ""), "Direct-to-reverberant ratio" },
                  { "Ts", fmt (1000.0 * s.tsS, 0, " ms"), fmt (1000.0 * r.tsS, 0, ""), "Centre time" } };

    m.cardEnvelopeDb = ref.envelopeDb;
    m.cardSeconds = static_cast<float> (static_cast<double> (ref.length) / fdnb::kFs);
}
} // namespace roommatch::ui
