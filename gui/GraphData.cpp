#include "GraphData.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>

#include "analysis/Graphs.hpp"
#include "analysis/Iso.hpp"
#include "engines/fdn_b/Design.hpp"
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

/** The first 200 ms sample by sample, re the response's peak. */
std::vector<float> waveHead (const std::vector<double>& x)
{
    double peak = 1e-30;
    for (const auto v : x)
        peak = std::max (peak, std::abs (v));
    const auto n = std::min<std::size_t> (x.size(), static_cast<std::size_t> (0.2 * fdnb::kFs));
    std::vector<float> out (n);
    for (std::size_t i = 0; i < n; ++i)
        out[i] = static_cast<float> (x[i] / peak);
    return out;
}

/** 1 ms RMS in dB re the loudest millisecond, floored at -120 dB. */
std::vector<float> envelope1ms (const std::vector<double>& x)
{
    constexpr std::size_t hop = 48;
    std::vector<double> e (x.size() / hop, 0.0);
    double top = 1e-30;
    for (std::size_t f = 0; f < e.size(); ++f)
    {
        for (std::size_t i = 0; i < hop; ++i)
            e[f] += x[f * hop + i] * x[f * hop + i];
        top = std::max (top, e[f]);
    }
    std::vector<float> out (e.size());
    for (std::size_t f = 0; f < e.size(); ++f)
        out[f] = static_cast<float> (std::max (-120.0, 10.0 * std::log10 (e[f] / top + 1e-30)));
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
    std::vector<float> wave, envelopeDb;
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
    a->wave = waveHead (reference);
    a->envelopeDb = envelope1ms (reference);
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

    m.irWave = waveHead (match);
    m.irEnvelopeDb = envelope1ms (match);
    m.irReferenceWave = ref != nullptr ? ref->wave : std::vector<float> {};
    m.irReferenceEnvelopeDb = ref != nullptr ? ref->envelopeDb : std::vector<float> {};
    if (! m.irReferenceWave.empty() && ! m.irWave.empty())
    {
        // The reference is cut at its onset while the reverb's direct sound comes after the model's pre-delay, so
        // the measured room is drawn shifted to start with the reverb's direct sound (a display shift only).
        const auto loudest = [] (const std::vector<float>& x) {
            return static_cast<std::size_t> (std::distance (x.begin(), std::max_element (x.begin(), x.end(), [] (float a, float b) {
                return std::abs (a) < std::abs (b);
            })));
        };
        const auto from = loudest (m.irReferenceWave), to = loudest (m.irWave);
        if (to > from)
        {
            const auto shift = to - from;
            auto& w = m.irReferenceWave;
            w.insert (w.begin(), shift, 0.0f);
            w.resize (w.size() - shift);
            auto& e = m.irReferenceEnvelopeDb;
            const auto frames = std::min (e.size(), (shift + 24) / 48);   // 1 ms frames at 48 kHz
            e.insert (e.begin(), frames, -120.0f);
            e.resize (e.size() - frames);
        }
    }

    m.spectrumFrequencyHz = floats (spectrum.centresHz);
    m.spectrumMatchDb = floats (spectrum.db);
    m.spectrumReferenceDb = ref != nullptr ? floats (ref->spectrum.db) : std::vector<float> (spectrum.db.size(), nan);

    const auto s = analysis::numbers (iso);
    const auto r = ref != nullptr ? ref->numbers : analysis::Numbers {};
    m.numbers = { { "T30", fmt (s.t30MidS, 2, " s"), fmt (r.t30MidS, 2, ""),
                    "Reverberation time at 500 Hz and 1 kHz: how long the sound takes to fall by 60 dB." },
                  { "EDT", fmt (s.edtMidS, 2, " s"), fmt (r.edtMidS, 2, ""),
                    "Early decay time: the same, read from the first 10 dB of the decay, which the ear follows most." },
                  { "C50", fmt (s.c50Db, 1, " dB"), fmt (r.c50Db, 1, ""),
                    "Clarity for speech: energy in the first 50 ms against the rest. Higher is clearer." },
                  { "C80", fmt (s.c80Db, 1, " dB"), fmt (r.c80Db, 1, ""),
                    "Clarity for music: energy in the first 80 ms against the rest." },
                  { "D50", fmt (100.0 * s.d50, 0, "%"), fmt (100.0 * r.d50, 0, "%"),
                    "Definition: the share of all the energy that arrives in the first 50 ms." },
                  { "DRR", fmt (s.drrDb, 1, " dB"), fmt (r.drrDb, 1, ""),
                    "Direct-to-reverberant ratio: the direct sound against everything after it. Lower sounds further away." },
                  { "Ts", fmt (1000.0 * s.tsS, 0, " ms"), fmt (1000.0 * r.tsS, 0, ""),
                    "Centre time: the centre of gravity of the energy in time. Later sounds more reverberant." } };
}

void fillEngine (ViewModel& m, const fdnb::Params& p, const fdnb::Params& atMatch, double extraPredelayMs)
{
    auto& e = m.engine;
    const auto delays = fdnb::delayLengths (p, true);
    const auto delaysAtMatch = fdnb::delayLengths (atMatch, true);
    const auto matrix = fdnb::kroneckerMatrix (p.diffusion);
    const auto db = [] (double g) { return static_cast<float> (20.0 * std::log10 (std::max (std::abs (g), 1e-6))); };
    double total = 0.0;
    for (std::size_t i = 0; i < fdnb::kLines; ++i)
    {
        e.delayMs[i] = static_cast<float> (1000.0 * delays[i] / fdnb::kFs);
        e.delayMsAtMatch[i] = static_cast<float> (1000.0 * delaysAtMatch[i] / fdnb::kFs);
        e.inGainDb[i] = db (p.inGains[i]);
        e.outGainDb[i] = db (p.outGains[i]);
        for (std::size_t j = 0; j < fdnb::kLines; ++j)
            e.matrix[i][j] = static_cast<float> (matrix[i][j]);
        // Jot's rule: a line of d samples loses 60 dB in rt60 seconds, so 60 d / (rt60 fs) dB per trip.
        for (std::size_t k = 0; k < fdnb::kBands; ++k)
            e.lossDbPerPass[i][k] = static_cast<float> (60.0 * delays[i] / (p.rt60[k] * fdnb::kFs));
        total += delays[i];
    }
    for (std::size_t a = 0; a < 3; ++a)
    {
        e.angleDeg[a] = static_cast<float> (p.diffusion[a] * 180.0 / std::numbers::pi);
        e.angleDegAtMatch[a] = static_cast<float> (atMatch.diffusion[a] * 180.0 / std::numbers::pi);
    }
    for (std::size_t k = 0; k < fdnb::kBands; ++k)
    {
        e.toneDb[k] = static_cast<float> (p.toneDb[k + 1]);
        e.toneDbAtMatch[k] = static_cast<float> (atMatch.toneDb[k + 1]);
    }
    e.directDb = db (p.direct);
    e.predelayMs = static_cast<float> (1000.0 * p.predelay / fdnb::kFs + extraPredelayMs);
    e.earlyOnsetMs = static_cast<float> (p.erOnsetMs);
    e.earlyLengthMs = static_cast<float> (p.erDecayMs);
    e.earlyLevelDb = static_cast<float> (p.erLevelDb);
    e.roomVolumeM3 = static_cast<float> (p.roomVolumeM3);
    e.size = static_cast<float> (p.size);
    e.modesPerHz = static_cast<float> (total / fdnb::kFs);
}

juce::String formatControl (const juce::String& id, double v)
{
    const auto times = juce::String::fromUTF8 ("\xc3\x97");
    const auto signedDb = [] (double x) {
        if (std::abs (x) < 0.05)
            return juce::String ("0.0 dB");
        return (x > 0.0 ? "+" : "") + juce::String (x, 1) + " dB";
    };
    const auto hertz = [] (double x) {
        return x < 1000.0 ? juce::String (juce::roundToInt (x)) + " Hz" : juce::String (x / 1000.0, 1) + " kHz";
    };
    if (id == "predelay")
        return juce::String (juce::roundToInt (v)) + " ms";
    if (id == "decay" || id == "bassDecay" || id == "trebleDecay" || id.startsWith ("decayBand") || id.startsWith ("lineDelay")
        || id == "earlyOnset" || id == "earlyLength" || id == "earlyDensity")
        return times + juce::String (v, 2);
    if (id == "size")
        return juce::String (juce::roundToInt (100.0 * v)) + " %";
    if (id == "diffusion")
    {
        const auto r = juce::roundToInt (v);
        return (r > 0 ? "+" : "") + juce::String (r) + " %";
    }
    if (id == "width" || id == "mix")
        return juce::String (juce::roundToInt (v)) + " %";
    if (id == "lowCut")
        return v <= 20.0 ? "Off" : hertz (v);
    if (id == "highCut")
        return v >= 20000.0 ? "Off" : hertz (v);
    if (id.startsWith ("angle"))
    {
        const auto r = juce::roundToInt (v);
        return (r > 0 ? "+" : "") + juce::String (r) + juce::String::fromUTF8 ("\xc2\xb0");
    }
    return signedDb (v);
}

void fillParams (ViewModel& m, const fdnb::Controls& c, const fdnb::Params& p)
{
    const auto specs = fdnb::controlSpecs();
    const auto seconds = [] (double s) { return s < 1.0 ? juce::String (juce::roundToInt (1000.0 * s)) + " ms" : juce::String (s, 2) + " s"; };
    const auto delays = fdnb::delayLengths (p, true);
    for (std::size_t i = 0; i < specs.size(); ++i)
    {
        const auto& s = specs[i];
        const juce::String id (s.id.data(), s.id.size());
        auto& out = m.params[id];
        out.name = juce::String (s.name.data(), s.name.size());
        out.value = static_cast<float> (fdnb::getControl (c, i));
        out.lo = static_cast<float> (s.lo);
        out.hi = static_cast<float> (s.hi);
        out.neutral = static_cast<float> (s.neutral);
        out.logScale = s.scale == fdnb::ControlScale::log;
        out.fromMatch = s.fromMatch;
        out.text = formatControl (id, out.value);
        if (id == "decay")
            out.text = seconds (0.5 * (p.rt60[3] + p.rt60[4]));
        else if (id.startsWith ("decayBand"))
            out.text = seconds (p.rt60[static_cast<std::size_t> (id.getTrailingIntValue())]);
        else if (id.startsWith ("lineDelay"))
            out.text = juce::String (1000.0 * delays[static_cast<std::size_t> (id.getTrailingIntValue())] / fdnb::kFs, 1) + " ms";
        else if (id.startsWith ("angle"))
            out.text = juce::String (juce::roundToInt (p.diffusion[static_cast<std::size_t> (id.getTrailingIntValue())] * 180.0
                                                       / std::numbers::pi))
                       + juce::String::fromUTF8 ("\xc2\xb0");
        else if (id == "earlyOnset")
            out.text = juce::String (p.erOnsetMs, 1) + " ms";
        else if (id == "earlyLength")
            out.text = juce::String (juce::roundToInt (p.erDecayMs)) + " ms";
        else if (id == "earlyDensity")
            out.text = juce::String (juce::roundToInt (p.roomVolumeM3)) + juce::String::fromUTF8 (" m\xc2\xb3");
    }
}
} // namespace roommatch::ui
