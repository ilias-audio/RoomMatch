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
    std::size_t length = 0;
    analysis::IsoResult iso;
    analysis::Relief relief;            // masked after each octave's noise-floor intersection
    analysis::BandLevels spectrum;
    analysis::Numbers numbers;
};

std::shared_ptr<const ReferenceAnalysis> analyseReference (const std::vector<double>& reference, double isoScale)
{
    auto a = std::make_shared<ReferenceAnalysis>();
    a->length = reference.size();
    a->iso = analysis::analyseIso (scaled (reference, isoScale));
    const auto intersections = analysis::octaveIntersections (a->iso);
    a->relief = analysis::energyDecayRelief (reference, reference.size(), intersections);
    a->spectrum = analysis::powerResponse (reference);
    a->numbers = analysis::numbers (a->iso);
    return a;
}

void fillGraphs (ViewModel& m, const ReferenceAnalysis* ref, const std::vector<double>& match, double isoScale)
{
    const auto length = ref != nullptr ? ref->length : match.size();
    const auto iso = analysis::analyseIso (scaled (match, isoScale));
    const auto relief = analysis::energyDecayRelief (match, length);
    const auto spectrum = analysis::powerResponse (match);
    const auto curve = analysis::schroederCurve (scaled (match, isoScale));

    // Decay per octave, 63 Hz .. 8 kHz: T30, else T20, where the analysis finds them valid.
    for (std::size_t k = 0; k < analysis::kOctaves; ++k)
    {
        m.decayReference[k] = ref != nullptr ? static_cast<float> (ref->iso.bands[k].tBest) : nan;
        m.decayMeasured[k] = static_cast<float> (iso.bands[k].tBest);
    }

    // Broadband energy decay from each response's onset: the reference's noise-compensated curve (it ends at the
    // noise floor), the reverb's plain Schroeder curve.
    static const std::vector<double> none;
    const auto& refCurve = ref != nullptr ? ref->iso.bands[analysis::kBroadband].curve.db : none;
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
    m.noiseFloorSec = -1.0f;
    if (ref != nullptr)
        if (const auto& bb = ref->iso.bands[analysis::kBroadband]; bb.mode == analysis::DecayMode::lundeby && std::isfinite (bb.intersectionS))
            m.noiseFloorSec = static_cast<float> (bb.intersectionS);

    // Energy decay relief: the same frames and bins for both.
    m.reliefFrames = static_cast<int> (relief.frames);
    m.reliefBins = static_cast<int> (relief.bins);
    m.reliefSeconds = static_cast<float> (static_cast<double> (relief.frames * analysis::kReliefHop) / fdnb::kFs);
    m.reliefFrequencyHz.resize (relief.bins);
    for (std::size_t b = 0; b < relief.bins; ++b)
        m.reliefFrequencyHz[b] = static_cast<float> (relief.hz (b));
    m.reliefMatchDb = frameMajor (relief);
    m.reliefReferenceDb = ref != nullptr ? frameMajor (ref->relief) : std::vector<float> {};

    m.spectrumFrequencyHz = floats (spectrum.centresHz);
    m.spectrumMatchDb = floats (spectrum.db);
    m.spectrumReferenceDb = ref != nullptr ? floats (ref->spectrum.db) : std::vector<float> (spectrum.db.size(), nan);

    const auto s = analysis::numbers (iso);
    const auto r = ref != nullptr ? ref->numbers : analysis::Numbers {};
    m.numbers = { { "T30", fmt (s.t30MidS, 2, " s"), fmt (r.t30MidS, 2, ""), "Decay time, mid frequencies" },
                  { "EDT", fmt (s.edtMidS, 2, " s"), fmt (r.edtMidS, 2, ""), "Early decay time" },
                  { "C50", fmt (s.c50Db, 1, " dB"), fmt (r.c50Db, 1, ""), "Clarity for speech" },
                  { "C80", fmt (s.c80Db, 1, " dB"), fmt (r.c80Db, 1, ""), "Clarity for music" },
                  { "D50", fmt (100.0 * s.d50, 0, "%"), fmt (100.0 * r.d50, 0, "%"), "Definition" },
                  { "DRR", fmt (s.drrDb, 1, " dB"), fmt (r.drrDb, 1, ""), "Direct-to-reverberant ratio" },
                  { "Ts", fmt (1000.0 * s.tsS, 0, " ms"), fmt (1000.0 * r.tsS, 0, ""), "Centre time" } };
}
} // namespace roommatch::ui
