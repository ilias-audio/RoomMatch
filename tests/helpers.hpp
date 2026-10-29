// Shared by the tests: golden-data loading and octave decay measurements (zero-phase octave filters on a 2n
// FFT, Schroeder integration, least squares), as in FDN2FDN scripts/plugin/make_golden.py.
#pragma once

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
#include "engines/fdn_b/Params.hpp"

namespace testing
{
namespace fs = std::filesystem;
using Json = nlohmann::json;

inline constexpr double kOctaves[] { 63.0, 125.0, 250.0, 500.0, 1000.0, 2000.0, 4000.0, 8000.0 };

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

inline std::vector<double> loadArray (const fs::path& dir, const Json& index, const std::string& key)
{
    const auto& a = index.at (key);
    const auto file = dir / a.at ("file").get<std::string>();
    return a.at ("dtype") == "float32" ? readArray<float> (file) : readArray<double> (file);
}

inline Json loadJson (const fs::path& file)
{
    Json j;
    std::ifstream (file) >> j;
    return j;
}

template <std::size_t N>
void fill (std::array<double, N>& dst, const Json& src)
{
    REQUIRE (src.size() == N);
    for (std::size_t i = 0; i < N; ++i)
        dst[i] = src[i].get<double>();
}

/** A golden case's parameters (case.json "params" + "edge_hz"). */
inline roommatch::fdnb::Params paramsFrom (const Json& c)
{
    const auto& j = c.at ("params");
    roommatch::fdnb::Params p;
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

inline fs::path goldenDir (const std::string& group) { return fs::path (RM_GOLDEN_DIR) / group; }

inline double relL2 (const std::vector<double>& a, const std::vector<double>& b)
{
    double num = 0.0, den = 0.0;
    for (std::size_t i = 0; i < b.size(); ++i)
    {
        num += (a[i] - b[i]) * (a[i] - b[i]);
        den += b[i] * b[i];
    }
    return std::sqrt (num / den);
}

inline double maxAbsDiff (const std::vector<double>& a, const std::vector<double>& b, std::size_t n)
{
    double worst = 0.0;
    for (std::size_t i = 0; i < n; ++i)
    {
        const auto d = std::abs (a[i] - b[i]);
        worst = d > worst || std::isnan (d) ? d : worst;   // a NaN must not pass as a small difference
    }
    return worst;
}

/** Schroeder curve of one octave band, dB re its start. */
inline std::vector<double> octaveEdcDb (const std::vector<double>& x, double fc)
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
        edc[i] = (acc += y[i] * y[i]);
    const auto total = edc[0];
    for (auto& v : edc)
        v = 10.0 * std::log10 (v / total + 1e-30);
    return edc;
}

/** Per octave: the largest energy-decay difference while the reference is above `floorDb`. */
inline std::vector<double> edcGapsDb (const std::vector<double>& a, const std::vector<double>& ref, double floorDb)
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
inline std::vector<double> octaveT30 (const std::vector<double>& x)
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
        t30.push_back (-60.0 / ((n * sty - st * sy) / (n * stt - st * st)));
    }
    return t30;
}

inline std::string join (const std::vector<double>& v)
{
    std::string s;
    for (const auto x : v)
        s += (s.empty() ? "" : " ") + std::to_string (x).substr (0, 6);
    return s;
}
} // namespace testing
