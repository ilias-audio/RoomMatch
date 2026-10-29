// Engine parity against the float64 reference of the model's reverb (plan tests C1, C2, C3).
// Golden data: tests/golden/engine/<case>/ (FDN2FDN scripts/plugin/make_golden.py).
#include <doctest.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <numbers>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "dsp/Fft.hpp"
#include "engines/fdn_b/Design.hpp"
#include "engines/fdn_b/Render.hpp"

namespace fs = std::filesystem;
using roommatch::fdnb::Options;
using roommatch::fdnb::Params;
using Json = nlohmann::json;

namespace
{
template <typename T>
std::vector<double> readArray (const fs::path& file)
{
    std::ifstream in (file, std::ios::binary);
    REQUIRE_MESSAGE (in.good(), "missing " << file);
    std::vector<T> raw;
    T v;
    while (in.read (reinterpret_cast<char*> (&v), sizeof (T)))
        raw.push_back (v);
    return { raw.begin(), raw.end() };
}

std::vector<double> loadArray (const fs::path& dir, const Json& index, const std::string& key)
{
    const auto& a = index.at (key);
    const auto file = dir / a.at ("file").get<std::string>();
    return a.at ("dtype") == "float32" ? readArray<float> (file) : readArray<double> (file);
}

template <std::size_t N>
void fill (std::array<double, N>& dst, const Json& src)
{
    REQUIRE (src.size() == N);
    for (std::size_t i = 0; i < N; ++i)
        dst[i] = src[i].get<double>();
}

Params paramsFrom (const Json& c)
{
    const auto& j = c.at ("params");
    Params p;
    fill (p.inGains, j.at ("in_gains"));
    fill (p.outGains, j.at ("out_gains"));
    fill (p.rt60, j.at ("rt60"));
    fill (p.toneDb, j.at ("tone_db"));
    fill (p.diffusion, j.at ("diffusion"));
    fill (p.directEqDb, j.at ("direct_eq_db"));
    fill (p.eq3Db, j.at ("eq3_db"));
    p.direct = j.at ("direct");
    p.size = j.at ("size");
    p.predelay = j.at ("predelay");
    p.directDamping = j.at ("direct_damping");
    p.erOnsetMs = j.at ("er_onset_ms");
    p.erLevelDb = j.at ("er_level_db");
    p.erDecayMs = j.at ("er_decay_ms");
    p.roomVolumeM3 = j.at ("room_volume_m3");
    p.erDamping = j.at ("er_damping");
    p.edgeHz = c.at ("edge_hz");
    return p;
}

double maxAbsDiff (const std::vector<double>& a, const std::vector<double>& b, std::size_t n)
{
    double worst = 0.0;
    for (std::size_t i = 0; i < n; ++i)
        worst = std::max (worst, std::abs (a[i] - b[i]));
    return worst;
}

double relL2 (const std::vector<double>& a, const std::vector<double>& b)
{
    double num = 0.0, den = 0.0;
    for (std::size_t i = 0; i < b.size(); ++i)
    {
        num += (a[i] - b[i]) * (a[i] - b[i]);
        den += b[i] * b[i];
    }
    return std::sqrt (num / den);
}

/** Schroeder curve of one octave band (zero-phase 4th-order Butterworth magnitude on a 2n FFT), dB re its start. */
std::vector<double> octaveEdcDb (const std::vector<double>& x, double fc)
{
    const auto n = x.size();
    auto spec = roommatch::dsp::rfft (x, 2 * n);
    for (std::size_t k = 0; k < spec.size(); ++k)
    {
        const auto f = std::max (static_cast<double> (k) * 48000.0 / static_cast<double> (2 * n), 1e-3);
        const auto lo = fc / std::numbers::sqrt2, hi = fc * std::numbers::sqrt2;
        spec[k] *= 1.0 / std::sqrt (1.0 + std::pow (lo / f, 8)) / std::sqrt (1.0 + std::pow (f / hi, 8));
    }
    auto y = roommatch::dsp::irfft (spec, 2 * n);
    std::vector<double> edc (n);
    double acc = 0.0;
    for (std::size_t i = n; i-- > 0;)
    {
        acc += y[i] * y[i];
        edc[i] = acc;
    }
    const auto total = edc[0];
    for (auto& v : edc)
        v = 10.0 * std::log10 (v / total + 1e-30);
    return edc;
}

constexpr double kOctaves[] { 63.0, 125.0, 250.0, 500.0, 1000.0, 2000.0, 4000.0, 8000.0 };

/** Per octave: the largest energy-decay difference while the reference is above `floorDb`. */
std::vector<double> edcGapsDb (const std::vector<double>& a, const std::vector<double>& ref, double floorDb)
{
    std::vector<double> gaps;
    for (const double fc : kOctaves)
    {
        const auto ea = octaveEdcDb (a, fc), er = octaveEdcDb (ref, fc);
        double worst = 0.0;
        for (std::size_t i = 0; i < er.size(); ++i)
            if (er[i] > floorDb)
                worst = std::max (worst, std::abs (ea[i] - er[i]));
        gaps.push_back (worst);
    }
    return gaps;
}

/** Per octave: T30 from a least-squares fit of the energy decay between -5 and -35 dB (seconds). */
std::vector<double> octaveT30 (const std::vector<double>& x)
{
    std::vector<double> t30;
    for (const double fc : kOctaves)
    {
        const auto edc = octaveEdcDb (x, fc);
        double n = 0, st = 0, sy = 0, stt = 0, sty = 0;
        for (std::size_t i = 0; i < edc.size(); ++i)
            if (edc[i] <= -5.0 && edc[i] >= -35.0)
            {
                const auto t = static_cast<double> (i) / 48000.0;
                n += 1; st += t; sy += edc[i]; stt += t * t; sty += t * edc[i];
            }
        const auto slope = (n * sty - st * sy) / (n * stt - st * st);
        t30.push_back (-60.0 / slope);
    }
    return t30;
}

std::string join (const std::vector<double>& v)
{
    std::string s;
    for (const auto x : v)
        s += (s.empty() ? "" : " ") + std::to_string (x).substr (0, 6);
    return s;
}

std::vector<fs::path> caseDirs()
{
    std::vector<fs::path> dirs;
    const fs::path root = fs::path (RM_GOLDEN_DIR) / "engine";
    if (fs::exists (root))
        for (const auto& e : fs::directory_iterator (root))
            if (e.is_directory() && fs::exists (e.path() / "case.json"))
                dirs.push_back (e.path());
    std::sort (dirs.begin(), dirs.end());
    return dirs;
}
} // namespace

TEST_CASE ("engine designs and impulse response match the float64 reference")
{
    const auto dirs = caseDirs();
    REQUIRE_MESSAGE (! dirs.empty(), "no golden data in " << RM_GOLDEN_DIR << "/engine");

    Options pure;              // the model itself: no shelf guard
    pure.shelfGuard = false;

    for (const auto& dir : dirs)
    {
        Json c;
        std::ifstream (dir / "case.json") >> c;
        const auto p = paramsFrom (c);
        const auto& tol = c.at ("tolerances");
        const auto& index = c.at ("arrays");
        const bool exact = c.at ("round_delays").get<bool>();
        CAPTURE (dir.filename().string());

        // C1: designs. The reference used these delays; compare at the same ones.
        const auto delays = c.at ("delays").get<std::vector<double>>();
        if (exact)
        {
            const auto cmdRef = loadArray (dir, index, "atten_cmd_db");
            const auto sosRef = loadArray (dir, index, "atten_sos");
            double cmdErr = 0.0, sosErr = 0.0;
            for (std::size_t i = 0; i < roommatch::fdnb::kLines; ++i)
            {
                const auto cmd = roommatch::fdnb::attenuationCommands (p.rt60, delays[i], pure);
                const auto sos = roommatch::fdnb::geqSections (cmd);
                for (std::size_t s = 0; s < roommatch::fdnb::kSections; ++s)
                {
                    cmdErr = std::max (cmdErr, std::abs (cmd[s] - cmdRef[i * 11 + s]));
                    const auto* r = &sosRef[(i * 11 + s) * 6];
                    const double got[6] { sos[s].b0, sos[s].b1, sos[s].b2, 1.0, sos[s].a1, sos[s].a2 };
                    for (int k = 0; k < 6; ++k)
                        sosErr = std::max (sosErr, std::abs (got[k] - r[k]));
                }
            }
            CHECK (cmdErr <= tol.at ("cmd_abs_db").get<double>());
            CHECK (sosErr <= tol.at ("sos_abs").get<double>());

            const auto toneRef = loadArray (dir, index, "tone_sos");
            const auto tone = roommatch::fdnb::geqSections (p.toneDb);
            double toneErr = 0.0;
            for (std::size_t s = 0; s < roommatch::fdnb::kSections; ++s)
            {
                const double got[6] { tone[s].b0, tone[s].b1, tone[s].b2, 1.0, tone[s].a1, tone[s].a2 };
                for (int k = 0; k < 6; ++k)
                    toneErr = std::max (toneErr, std::abs (got[k] - toneRef[s * 6 + static_cast<std::size_t> (k)]));
            }
            CHECK (toneErr <= tol.at ("sos_abs").get<double>());

            const auto firTol = tol.at ("fir_abs").get<double>();
            const auto directRef = loadArray (dir, index, "direct_fir");
            CHECK (maxAbsDiff (roommatch::fdnb::directFir (p), directRef, directRef.size()) <= firTol);
            const auto earlyRef = loadArray (dir, index, "er_fir");
            CHECK (maxAbsDiff (roommatch::fdnb::earlyFir (p, 0), earlyRef, earlyRef.size()) <= firTol);
            const auto outRef = loadArray (dir, index, "out_fir_head");
            CHECK (maxAbsDiff (roommatch::fdnb::outputFir (p), outRef, outRef.size()) <= firTol);
        }

        // C2 (integer delays): the folded impulse response equals the reference.
        // C3 (fractional Size in the reference): rounded delays change only the decay's fine structure.
        const auto irRef = loadArray (dir, index, "ir");
        const auto ir = roommatch::fdnb::renderImpulse (p, pure, 4 * roommatch::fdnb::kIrLength, true);
        const auto gaps = edcGapsDb (ir, irRef, -60.0);
        const auto gap = *std::max_element (gaps.begin(), gaps.end());
        if (exact)
        {
            const auto r = relL2 (ir, irRef);
            MESSAGE ("C2 " << dir.filename().string() << ": rel L2 " << r << ", octave EDC gaps (dB) " << join (gaps));
            CHECK (r <= tol.at ("ir_rel_l2").get<double>());
            CHECK (gap <= tol.at ("octave_edc_db").get<double>());
        }
        else
        {
            const auto t = octaveT30 (ir), tRef = octaveT30 (irRef);
            std::vector<double> rel;
            for (std::size_t b = 0; b < t.size(); ++b)
                rel.push_back (std::abs (t[b] / tRef[b] - 1.0));
            MESSAGE ("C3 " << dir.filename().string() << " (rounded vs fractional): octave EDC gaps (dB) " << join (gaps)
                           << "; octave T30 rel. diff " << join (rel));
            CHECK (gap <= tol.at ("octave_edc_db").get<double>());
            CHECK (*std::max_element (rel.begin(), rel.end()) <= tol.at ("octave_t30_rel").get<double>());
        }
    }
}
