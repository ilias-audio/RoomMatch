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

/** A window's third-octave levels re its own 1 kHz band (the analysis gives them re the window's total), so the
    windows read on the same axis as the whole response's spectrum. NaN throughout if that band is NaN. */
std::vector<float> reOneKilohertz (const analysis::BandLevels& w)
{
    auto at1k = static_cast<double> (nan);
    for (std::size_t i = 0; i < w.centresHz.size(); ++i)
        if (std::abs (w.centresHz[i] - 1000.0) < 1.0)
            at1k = w.db[i];
    std::vector<float> out (w.db.size());
    std::transform (w.db.begin(), w.db.end(), out.begin(), [at1k] (double v) { return static_cast<float> (v - at1k); });
    return out;
}

/** Match minus reference, frame-major like the maps, each frame's differences averaged over 1/6 octave of bins:
    single bins of two measured responses differ by several dB at random (their fine structure), which would hide
    the trend the map is for. NaN wherever either map is masked. */
std::vector<float> reliefDifference (const std::vector<float>& match, const std::vector<float>& reference,
                                     const std::vector<float>& hz, std::size_t frames)
{
    const auto bins = hz.size();
    std::vector<std::size_t> from (bins), to (bins);     // each bin's neighbours: [from, to)
    const auto halfWidth = std::pow (2.0f, 1.0f / 12.0f);
    for (std::size_t b = 0; b < bins; ++b)
    {
        from[b] = static_cast<std::size_t> (std::lower_bound (hz.begin(), hz.end(), hz[b] / halfWidth) - hz.begin());
        to[b] = static_cast<std::size_t> (std::upper_bound (hz.begin(), hz.end(), hz[b] * halfWidth) - hz.begin());
    }
    std::vector<float> out (frames * bins, nan);
    std::vector<double> sum (bins + 1), count (bins + 1);
    for (std::size_t f = 0; f < frames; ++f)
    {
        const auto* m = match.data() + f * bins;
        const auto* r = reference.data() + f * bins;
        for (std::size_t b = 0; b < bins; ++b)
        {
            const auto both = std::isfinite (m[b]) && std::isfinite (r[b]);
            sum[b + 1] = sum[b] + (both ? static_cast<double> (m[b] - r[b]) : 0.0);
            count[b + 1] = count[b] + (both ? 1.0 : 0.0);
        }
        for (std::size_t b = 0; b < bins; ++b)
            if (std::isfinite (m[b]) && std::isfinite (r[b]))
                out[f * bins + b] = static_cast<float> ((sum[to[b]] - sum[from[b]]) / (count[to[b]] - count[from[b]]));
    }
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
    std::array<double, analysis::kEnvelopeFrames> early {};     // mean power of each 1 ms frame
    std::size_t lateEnd = 0;                                     // where the late window stops, for every render too
    analysis::Colour colour;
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
    a->early = analysis::earlyEnvelope (reference);
    a->lateEnd = analysis::lateWindowEnd (reference, a->iso);
    a->colour = analysis::colourWindows (reference, analysis::kReferencePeakSearch, a->lateEnd);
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

    // First 100 ms: both against the reference's loudest frame, so their levels compare (both have unit energy).
    const auto early = analysis::earlyEnvelope (match);
    const auto& loudestOf = ref != nullptr ? ref->early : early;
    const auto loudest = std::max (*std::max_element (loudestOf.begin(), loudestOf.end()), 1e-30);
    const auto earlyDb = [loudest] (const std::array<double, analysis::kEnvelopeFrames>& power) {
        const auto db = analysis::envelopeDb (power, loudest);
        return std::vector<float> (db.begin(), db.end());
    };
    m.earlyMatchDb = earlyDb (early);
    m.earlyReferenceDb = ref != nullptr ? earlyDb (ref->early) : std::vector<float> {};

    // Relief difference: the maps share their frames and bins.
    m.reliefDifferenceDb.clear();
    if (ref != nullptr && m.reliefReferenceDb.size() == m.reliefMatchDb.size())
        m.reliefDifferenceDb = reliefDifference (m.reliefMatchDb, m.reliefReferenceDb, m.reliefFrequencyHz, relief.frames);

    // Direct, early and late windows; without a reference the late window runs to the end of the render.
    const auto colour = analysis::colourWindows (match, analysis::kRenderPeakSearch, ref != nullptr ? ref->lateEnd : match.size());
    const analysis::BandLevels* matchWindows[] { &colour.direct, &colour.early, &colour.late };
    const analysis::BandLevels* refWindows[] { ref != nullptr ? &ref->colour.direct : nullptr, ref != nullptr ? &ref->colour.early : nullptr,
                                               ref != nullptr ? &ref->colour.late : nullptr };
    for (std::size_t w = 0; w < m.spectrumWindows.size(); ++w)
    {
        auto& out = m.spectrumWindows[w];
        out.frequencyHz = floats (matchWindows[w]->centresHz);
        out.matchDb = reOneKilohertz (*matchWindows[w]);
        out.referenceDb = refWindows[w] != nullptr ? reOneKilohertz (*refWindows[w]) : std::vector<float> (out.matchDb.size(), nan);
    }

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
