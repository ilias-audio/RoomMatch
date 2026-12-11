#include "GraphData.hpp"

#include <algorithm>
#include <array>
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

std::vector<float> floats (const std::vector<double>& x, double offset = 0.0)
{
    std::vector<float> out (x.size());
    std::transform (x.begin(), x.end(), out.begin(), [offset] (double v) { return static_cast<float> (v + offset); });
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

/** The response after its direct sound: from 2.5 ms after the onset (the first sample within 20 dB of the peak), as
    in the research code's colour windows. The tone EQ acts on this part only (not on the direct sound). */
std::vector<double> afterDirect (const std::vector<double>& x)
{
    double peak = 0.0;
    for (const auto v : x)
        peak = std::max (peak, std::abs (v));
    std::size_t onset = 0;
    while (onset < x.size() && std::abs (x[onset]) < 0.1 * peak)
        ++onset;
    const auto from = std::min (x.size(), onset + static_cast<std::size_t> (0.0025 * fdnb::kFs));
    return { x.begin() + static_cast<std::ptrdiff_t> (from), x.end() };
}

/** A spectrum's level over each tone EQ octave (62.5 Hz x 2^k, k = 0..8, half an octave either side): the mean
    power of its points there, in dB; NaN where it has no finite point. */
std::array<double, 9> octaveLevels (const analysis::BandLevels& s)
{
    std::array<double, 9> out {};
    for (std::size_t k = 0; k < out.size(); ++k)
    {
        const auto centre = 62.5 * std::pow (2.0, static_cast<double> (k));
        double power = 0.0;
        int count = 0;
        for (std::size_t i = 0; i < s.centresHz.size() && i < s.db.size(); ++i)
            if (s.centresHz[i] >= centre / std::numbers::sqrt2 && s.centresHz[i] < centre * std::numbers::sqrt2 && std::isfinite (s.db[i]))
            {
                power += std::pow (10.0, s.db[i] / 10.0);
                ++count;
            }
        out[k] = count > 0 && power > 0.0 ? 10.0 * std::log10 (power / count) : std::numeric_limits<double>::quiet_NaN();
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

/** A band's decay curve as the band view draws it: floats, cut after its last finite point and below -80 dB (the
    view shows 0 to -70 dB, and a noise-free render's integral falls far below that at its end). */
std::vector<float> bandCurve (const analysis::DecayCurve& c)
{
    std::size_t end = 0;
    for (std::size_t i = 0; i < c.db.size(); ++i)
    {
        if (std::isfinite (c.db[i]) && c.db[i] < -80.0)
            break;
        if (std::isfinite (c.db[i]))
            end = i + 1;
    }
    return floats (std::vector<double> (c.db.begin(), c.db.begin() + static_cast<std::ptrdiff_t> (end)));
}

/** The mean of the finite values (0 if none). */
double meanOf (const std::array<double, 9>& v)
{
    double sum = 0.0;
    int count = 0;
    for (const auto x : v)
        if (std::isfinite (x))
        {
            sum += x;
            ++count;
        }
    return count > 0 ? sum / count : 0.0;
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
    a->relief = analysis::energyDecayRelief (reference, reference.size(), analysis::octaveIntersections (a->iso));
    a->spectrum = analysis::powerResponse (afterDirect (reference));
    a->numbers = analysis::numbers (a->iso);
    a->wave = waveHead (reference);
    a->envelopeDb = envelope1ms (reference);
    return a;
}

void fillGraphs (ViewModel& m, const ReferenceAnalysis* ref, const std::vector<double>& match, double isoScale,
                 const fdnb::Params& rendered)
{
    const auto iso = analysis::analyseIso (scaled (match, isoScale));
    const auto relief = analysis::energyDecayRelief (match, ref != nullptr ? ref->length : match.size());
    const auto spectrum = analysis::powerResponse (afterDirect (match));
    const auto curve = analysis::schroederCurve (scaled (match, isoScale));

    // Decay per octave, 63 Hz .. 8 kHz: T30, else T20, where the analysis finds them valid; and the decay curves and
    // T30 regressions those values come from.
    for (std::size_t k = 0; k < analysis::kOctaves; ++k)
    {
        m.decayReference[k] = ref != nullptr ? static_cast<float> (ref->iso.bands[k].tBest) : nan;
        m.decayMeasured[k] = static_cast<float> (iso.bands[k].tBest);

        auto& b = m.bandDecay[k];
        b = {};
        const auto& mine = iso.bands[k];
        b.matchDb = bandCurve (mine.curve);
        b.matchIntercept = static_cast<float> (mine.curve.t30Fit.intercept);
        b.matchSlope = static_cast<float> (mine.curve.t30Fit.slope);
        b.matchIsT30 = mine.t30.valid;
        if (ref != nullptr)
        {
            const auto& theirs = ref->iso.bands[k];
            b.referenceDb = bandCurve (theirs.curve);
            b.referenceIntercept = static_cast<float> (theirs.curve.t30Fit.intercept);
            b.referenceSlope = static_cast<float> (theirs.curve.t30Fit.slope);
            b.referenceIsT30 = theirs.t30.valid;
            if (theirs.mode == analysis::DecayMode::lundeby && std::isfinite (theirs.intersectionS))
                b.referenceFloorSec = static_cast<float> (theirs.intersectionS);
        }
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

    // The spectra of the reflections and tail (what the tone EQ colours), each re its own mean level over the tone
    // EQ's nine octaves (not at the single 1 kHz bin, where a narrow peak or dip would shift the whole curve), so the
    // two compare in shape and the tone EQ's octaves read straight off the gap. The overall level is not the tone
    // EQ's job (Early and Late set it).
    const auto reverbOctaves = octaveLevels (spectrum);
    const auto reverbMean = meanOf (reverbOctaves);
    m.spectrumFrequencyHz = floats (spectrum.centresHz);
    m.spectrumMatchDb = floats (spectrum.db, -reverbMean);
    m.spectrumReferenceDb.assign (spectrum.db.size(), nan);
    m.toneVsReferenceDb = ViewModel::nans<9>();
    m.toneForReferenceDb = ViewModel::nans<9>();
    if (ref != nullptr && ref->spectrum.db.size() == spectrum.db.size())
    {
        const auto referenceOctaves = octaveLevels (ref->spectrum);
        const auto referenceMean = meanOf (referenceOctaves);
        m.spectrumReferenceDb = floats (ref->spectrum.db, -referenceMean);
        // Each octave: how much louder the reverb is than the reference, and the setting that would remove it.
        for (std::size_t k = 0; k < reverbOctaves.size(); ++k)
        {
            const auto difference = (reverbOctaves[k] - reverbMean) - (referenceOctaves[k] - referenceMean);
            if (! std::isfinite (difference))
                continue;
            m.toneVsReferenceDb[k] = static_cast<float> (difference);
            m.toneForReferenceDb[k] = static_cast<float> (rendered.toneDb[k + 1] - difference);
        }
    }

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

void fillParams (ViewModel& m, const fdnb::Controls& c, const fdnb::Params& p, const fdnb::Params& atMatch)
{
    const auto specs = fdnb::controlSpecs();
    const auto deg = juce::String::fromUTF8 ("\xc2\xb0");
    const auto times = juce::String::fromUTF8 ("\xc3\x97");
    const auto cubic = juce::String::fromUTF8 (" m\xc2\xb3");
    const auto seconds = [] (double s) { return s < 1.0 ? juce::String (juce::roundToInt (1000.0 * s)) + " ms" : juce::String (s, 2) + " s"; };
    const auto milliseconds = [] (double samples) { return juce::String (1000.0 * samples / fdnb::kFs, 1) + " ms"; };
    const auto signedDb = [] (double x) {
        return std::abs (x) < 0.05 ? juce::String ("0.0 dB") : (x > 0.0 ? "+" : "") + juce::String (x, 1) + " dB";
    };
    const auto gainDb = [] (double g) { return 20.0 * std::log10 (std::max (std::abs (g), 1e-9)); };
    const auto factor = [&] (double v) { return times + juce::String (v, 2); };
    const auto degrees = [&] (double radians) { return juce::String (juce::roundToInt (radians * 180.0 / std::numbers::pi)) + deg; };
    const auto mean = [] (const std::array<double, fdnb::kBands>& v, std::size_t from, std::size_t to) {
        double sum = 0.0;
        for (auto k = from; k <= to; ++k)
            sum += v[k];
        return sum / static_cast<double> (to - from + 1);
    };
    // How evenly the matrix splits each pair of lines, over the three 2 x 2 blocks: |sin 2 theta| is 0 at 0 and 90
    // degrees (kept apart, or swapped) and 1 at 45 (an equal split).
    const auto mixing = [] (const std::array<double, 3>& angles) {
        double sum = 0.0;
        for (const auto a : angles)
            sum += std::abs (std::sin (2.0 * a));
        return 100.0 * sum / 3.0;
    };
    const auto signedGain = [] (double g) {
        return juce::String (g < 0.0 ? "-" : "+") + juce::String (std::abs (g), std::abs (g) < 0.095 ? 3 : 2);
    };
    const auto gainNote = [&] (double g) {
        return signedGain (g) + " (" + signedDb (gainDb (g)) + (g < 0.0 ? ", polarity inverted)" : ")");
    };
    static const char* const bandNames[] = { "63 Hz", "125 Hz", "250 Hz", "500 Hz", "1 kHz", "2 kHz", "4 kHz", "8 kHz", "16 kHz" };
    static const char* const anglePairs[] = { "lines 1-4 with lines 5-8 (1 and 5, 2 and 6, 3 and 7, 4 and 8)",
                                              "lines two apart (1 and 3, 2 and 4, 5 and 7, 6 and 8)",
                                              "neighbouring lines (1 and 2, 3 and 4, 5 and 6, 7 and 8)" };
    const auto delays = fdnb::delayLengths (p, true);
    const auto delaysAtMatch = fdnb::delayLengths (atMatch, true);

    // The three levels, each as the energy that part gives at the output for a click at 0 dB (after its own filters,
    // the tone EQ and the output EQ), from the last render, moved by how far its gain has moved since.
    const auto& parts = m.partLevels;
    double gainSq = 0.0;
    for (const auto g : p.outGains)
        gainSq += g * g;
    const auto levelsKnown = parts.direct > 0.0 && parts.early > 0.0 && parts.late > 0.0 && parts.lateGainSq > 0.0
                             && gainSq > 0.0 && std::abs (parts.directGain) > 0.0;
    const auto directDb = levelsKnown ? 10.0 * std::log10 (parts.direct) + gainDb (p.direct) - gainDb (parts.directGain) : 0.0;
    const auto earlyDb = levelsKnown ? 10.0 * std::log10 (parts.early) + (p.erLevelDb + gainDb (p.direct))
                                           - (parts.earlyLevelDb + gainDb (parts.directGain))
                                     : 0.0;
    const auto lateDb = levelsKnown ? 10.0 * std::log10 (parts.late * gainSq / parts.lateGainSq) : 0.0;

    m.editedFromMatch = false;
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
        out.active = true;
        out.text = formatControl (id, out.value);

        const auto untouched = std::abs (out.value - out.neutral) <= 1e-5f * (out.hi - out.lo);
        if (s.fromMatch && ! untouched)
            m.editedFromMatch = true;
        const auto change = ! s.fromMatch ? juce::String()
                            : untouched   ? juce::String (" Knob untouched.")
                                          : " Knob: " + formatControl (id, out.value) + " on the match.";
        const auto k = static_cast<std::size_t> (std::max (0, id.getTrailingIntValue()));

        if (id == "predelay")
            out.tooltip = "Pre-delay: an extra gap between the direct sound and the reverb (early reflections and tail), on top "
                          "of the room's own timing. Your addition, not from the match: Reset to match leaves it.";
        else if (id == "decay")
        {
            out.text = seconds (0.5 * (p.rt60[3] + p.rt60[4]));
            out.tooltip = "Decay: the reverberation time (T60) at 500 Hz and 1 kHz, how long the tail takes to fall by 60 dB. "
                          "The knob scales all nine octave decay times together (" + times + "0.25 to " + times + "4); each "
                          "delay line's loss filter is then set to lose 60 dB in that time (Jot's rule). Matched: "
                          + seconds (0.5 * (atMatch.rt60[3] + atMatch.rt60[4])) + "." + change;
        }
        else if (id == "bassDecay")
        {
            out.text = seconds (mean (p.rt60, 0, 1));
            out.tooltip = "Bass decay: the decay time at 63 and 125 Hz (their mean is shown). The knob scales those two octaves, "
                          "and 250 Hz half as much on a log scale, " + times + "0.5 to " + times + "2. Matched: "
                          + seconds (mean (atMatch.rt60, 0, 1)) + "." + change;
        }
        else if (id == "trebleDecay")
        {
            out.text = seconds (mean (p.rt60, 6, 8));
            out.tooltip = "Treble decay: the decay time at 4, 8 and 16 kHz (their mean is shown). The knob scales those three "
                          "octaves, and 2 kHz half as much on a log scale, " + times + "0.25 to " + times + "2. Matched: "
                          + seconds (mean (atMatch.rt60, 6, 8)) + "." + change;
        }
        else if (id == "size")
        {
            out.text = factor (p.size);
            const auto [shortest, longest] = std::minmax_element (delays.begin(), delays.end());
            out.tooltip = "Size: the engine's size factor, how big the room is. It multiplies every delay line's length (now "
                          + milliseconds (*shortest) + " to " + milliseconds (*longest) + "), the early reflections' onset "
                          "and length, and the room volume (by size cubed). Matched: " + factor (atMatch.size) + "." + change;
        }
        else if (id == "diffusion")
        {
            out.text = juce::String (juce::roundToInt (mixing (p.diffusion))) + " %";
            out.tooltip = "Diffusion: how evenly the mixing matrix spreads each delay line into the others, over its three "
                          "angles: 0 % when they sit at 0" + deg + " or 90" + deg + " (pairs of lines kept apart, or swapped), "
                          "100 % when all are at 45" + deg + " (equal splits: the Hadamard matrix). The knob turns all three "
                          "angles toward 45" + deg + " (right) or toward 0" + deg + " or 90" + deg + " (left). Matched: "
                          + juce::String (juce::roundToInt (mixing (atMatch.diffusion))) + " %." + change;
        }
        else if (id == "width")
            out.tooltip = "Width: the reverb's stereo spread. At 0 % it is the model exactly, the same on both sides (the model "
                          "is mono). Turning it up adds a side signal made from decorrelated early reflections and tail, "
                          "keeping the total power; the direct sound stays in the centre. Not from the match.";
        else if (id == "direct")
        {
            if (levelsKnown)
                out.text = signedDb (directDb);
            out.active = c.directMatched;
            out.tooltip = "Direct: the level of the direct sound, the part that travels straight from the source: its energy "
                          "at the output for a click at 0 dB, after its matched damping and EQ and the output EQ. The knob "
                          "is the direct path's gain (matched: " + signedDb (gainDb (atMatch.direct)) + "); the early "
                          "reflections keep their level when it moves." + change
                          + (c.directMatched ? juce::String()
                                             : juce::String (" It does nothing now: in From input mode your dry signal "
                                                             "replaces the matched direct sound."));
        }
        else if (id == "early")
        {
            if (levelsKnown)
                out.text = signedDb (earlyDb);
            out.tooltip = "Early: the level of the early reflections, the first echoes from nearby surfaces: their energy at "
                          "the output for a click at 0 dB, after the tone and output EQ. They are shaped velvet noise: Onset, "
                          "Length and Volume on the Engine page set when they start, how long they last and how fast they "
                          "thicken. The network sets their energy " + signedDb (atMatch.erLevelDb) + " relative to the direct "
                          "path's gain." + change;
        }
        else if (id == "late")
        {
            if (levelsKnown)
                out.text = signedDb (lateDb);
            out.tooltip = "Late: the level of the late reverb, the delay network's tail: its energy at the output for a click "
                          "at 0 dB, after the tone and output EQ. The knob scales the eight output gains together. A longer "
                          "decay raises it too, since the tail then lasts longer." + change;
        }
        else if (id == "low")
        {
            out.text = signedDb (p.toneDb[1]);
            out.tooltip = "Low: the tone EQ's 63 Hz band (shown). The knob lifts or cuts the bottom of the reverb, early "
                          "reflections and tail but not the direct sound: the low shelf (44 Hz) and the 63 Hz band fully, "
                          "125 Hz by 75 %, 250 Hz by 40 % and 500 Hz by 10 %, so it acts as a gentle low shelf. Matched: "
                          + signedDb (atMatch.toneDb[1]) + "." + change;
        }
        else if (id == "high")
        {
            out.text = signedDb (p.toneDb[9]);
            out.tooltip = "High: the tone EQ's 16 kHz band (shown). The knob lifts or cuts the top of the reverb, early "
                          "reflections and tail but not the direct sound: the high shelf (22.6 kHz) and the 16 kHz band fully, "
                          "8 kHz by 75 %, 4 kHz by 40 % and 2 kHz by 10 %, so it acts as a gentle high shelf. Matched: "
                          + signedDb (atMatch.toneDb[9]) + "." + change;
        }
        else if (id == "lowCut")
            out.tooltip = "Low cut: a high-pass filter (Butterworth, 12 dB per octave) on the reverb's output, the matched direct "
                          "sound included but not your dry input. Off at 20 Hz. Your addition, outside the model: Reset to "
                          "match leaves it.";
        else if (id == "highCut")
            out.tooltip = "High cut: a low-pass filter (Butterworth, 12 dB per octave) on the reverb's output, the matched direct "
                          "sound included but not your dry input. Off at 20 kHz. Your addition, outside the model: Reset to "
                          "match leaves it.";
        else if (id == "mix")
        {
            out.active = ! c.directMatched;
            out.tooltip = juce::String ("Mix: the reverb against your dry input, in From input mode only. ")
                          + (c.directMatched ? "It does nothing now: in Matched mode the matched room is the whole output, "
                                               "and Direct, Early and Late set the balance."
                                             : "0 % is your dry signal alone, 100 % adds the full reverb to it.");
        }
        else if (id == "output")
            out.tooltip = "Output: the plugin's output level, after everything else.";
        else if (id.startsWith ("decayBand"))
        {
            out.text = seconds (p.rt60[k]);
            out.tooltip = juce::String ("Decay at ") + bandNames[k] + ": how long that octave takes to fall by 60 dB. Matched: "
                          + seconds (atMatch.rt60[k]) + "." + change;
        }
        else if (id.startsWith ("toneBand"))
        {
            out.text = signedDb (p.toneDb[k + 1]);
            out.tooltip = juce::String ("Tone at ") + bandNames[k] + ": the tone EQ's peak filter for that octave, on the early "
                          "reflections and tail (not the direct sound). Matched: " + signedDb (atMatch.toneDb[k + 1]) + "." + change;
        }
        else if (id.startsWith ("lineDelay"))
        {
            out.text = milliseconds (delays[k]);
            out.tooltip = "Delay line " + juce::String (k + 1) + ": " + milliseconds (delays[k]) + " ("
                          + juce::String (juce::roundToInt (delays[k])) + " samples), its base length times Size times its "
                          "own factor. Each trip round it loses a set amount per octave (the coloured cells), which sets the "
                          "decay. Matched: " + milliseconds (delaysAtMatch[k]) + "." + change;
        }
        else if (id.startsWith ("lineIn"))
        {
            out.text = signedGain (p.inGains[k]);
            out.tooltip = "Input gain of line " + juce::String (k + 1) + " (b" + juce::String (k + 1) + "): how much of the input "
                          "feeds this delay line, as the network set it: " + gainNote (p.inGains[k]) + ". The network's eight "
                          "inputs are normalised (their squares sum to 1). Matched: " + signedGain (atMatch.inGains[k]) + "." + change;
        }
        else if (id.startsWith ("lineOut"))
        {
            out.text = signedGain (p.outGains[k]);
            out.tooltip = "Output gain of line " + juce::String (k + 1) + " (c" + juce::String (k + 1) + "): how much of this "
                          "delay line reaches the output: " + gainNote (p.outGains[k]) + ". Together the eight set the late "
                          "level. Matched: " + signedGain (atMatch.outGains[k]) + "." + change;
        }
        else if (id.startsWith ("angle"))
        {
            out.text = degrees (p.diffusion[k]);
            out.tooltip = "Mixing angle " + juce::String (k + 1) + ": one of three 2" + times + "2 blocks whose Kronecker product "
                          "is the 8" + times + "8 mixing matrix. It mixes " + anglePairs[k] + ". Each block is [cos, sin; sin, "
                          "-cos] of the angle: 0" + deg + " keeps a pair apart, 45" + deg + " splits each line equally between "
                          "the two, 90" + deg + " swaps them. The product is always orthogonal, so the matrix loses no energy "
                          "and the loss filters alone set the decay; all three at 45" + deg + " give the Hadamard matrix, every "
                          "line feeding every other equally. Matched: " + degrees (atMatch.diffusion[k]) + "." + change;
        }
        else if (id == "earlyOnset")
        {
            out.text = juce::String (p.erOnsetMs, 1) + " ms";
            out.tooltip = "Onset: when the early reflections start, after the direct sound. Size scales it too. Matched: "
                          + juce::String (atMatch.erOnsetMs, 1) + " ms." + change;
        }
        else if (id == "earlyLength")
        {
            out.text = juce::String (juce::roundToInt (p.erDecayMs)) + " ms";
            out.tooltip = "Length: how long the early reflections take to fade by 60 dB. Size scales it too. Matched: "
                          + juce::String (juce::roundToInt (atMatch.erDecayMs)) + " ms." + change;
        }
        else if (id == "earlyDensity")
        {
            out.text = juce::String (juce::roundToInt (p.roomVolumeM3)) + cubic;
            out.tooltip = "Volume: how fast the early reflections thicken, given as the volume of a room whose echoes thicken "
                          "at that rate (echoes per second grow as time squared over the volume). A smaller room thickens "
                          "faster. Size scales it by size cubed. Matched: " + juce::String (juce::roundToInt (atMatch.roomVolumeM3))
                          + cubic + "." + change;
        }
    }
}
} // namespace roommatch::ui
