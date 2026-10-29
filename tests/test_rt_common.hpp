// Helpers shared by the real-time engine tests (tests/test_rt_*.cpp).
#pragma once

#include <doctest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <numbers>
#include <random>
#include <sstream>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "dsp/Biquad.hpp"
#include "dsp/Fft.hpp"
#include "engines/fdn_b/Params.hpp"

namespace rmtest
{
namespace fs = std::filesystem;
using Json = nlohmann::json;

/** ||a - b|| / ||b|| over the first n samples (all of b by default). */
template <typename A, typename B>
double relL2 (const std::vector<A>& a, const std::vector<B>& b, std::size_t from = 0, std::size_t to = 0)
{
    if (to == 0)
        to = b.size();
    double num = 0.0, den = 0.0;
    for (std::size_t i = from; i < to; ++i)
    {
        const auto d = static_cast<double> (a[i]) - static_cast<double> (b[i]);
        num += d * d;
        den += static_cast<double> (b[i]) * static_cast<double> (b[i]);
    }
    return std::sqrt (num / den);
}

inline std::vector<double> uniformNoise (std::size_t n, unsigned seed, double amplitude = 1.0)
{
    std::mt19937 rng (seed);
    std::uniform_real_distribution<double> u (-amplitude, amplitude);
    std::vector<double> x (n);
    for (auto& v : x)
        v = u (rng);
    return x;
}

inline std::vector<float> toFloat (const std::vector<double>& x) { return { x.begin(), x.end() }; }

/** The engine golden cases (FDN2FDN scripts/plugin/make_golden.py): one folder each under tests/golden/engine. */
inline std::vector<fs::path> engineCases()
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

inline Json readCase (const fs::path& dir)
{
    Json c;
    std::ifstream (dir / "case.json") >> c;
    return c;
}

template <std::size_t N>
void fill (std::array<double, N>& dst, const Json& src)
{
    REQUIRE (src.size() == N);
    for (std::size_t i = 0; i < N; ++i)
        dst[i] = src[i].get<double>();
}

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

inline std::vector<double> loadArray (const fs::path& dir, const Json& c, const std::string& key)
{
    const auto& a = c.at ("arrays").at (key);
    const auto file = dir / a.at ("file").get<std::string>();
    return a.at ("dtype") == "float32" ? readArray<float> (file) : readArray<double> (file);
}

/** Schroeder curve of one octave band (zero-phase 4th-order Butterworth magnitude on a 2n FFT), dB re its start:
    the measure of tests/test_engine_golden.cpp, so the C3 tolerances in case.json apply. */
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
    {
        acc += y[i] * y[i];
        edc[i] = acc;
    }
    const auto total = edc[0];
    for (auto& v : edc)
        v = 10.0 * std::log10 (v / total + 1e-30);
    return edc;
}

inline constexpr double kOctaves[] { 63.0, 125.0, 250.0, 500.0, 1000.0, 2000.0, 4000.0, 8000.0 };

/** Per octave: the largest energy-decay difference while the reference is above floorDb. */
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
                n += 1;
                st += t;
                sy += edc[i];
                stt += t * t;
                sty += t * edc[i];
            }
        const auto slope = (n * sty - st * sy) / (n * stt - st * st);
        t30.push_back (-60.0 / slope);
    }
    return t30;
}

inline std::string join (const std::vector<double>& v, int digits = 4)
{
    std::ostringstream s;
    s.precision (digits);
    for (std::size_t i = 0; i < v.size(); ++i)
        s << (i == 0 ? "" : " ") << v[i];
    return s.str();
}

/** Butterworth sections (bilinear, prewarped; RBJ formulas) for measuring the engine's output. */
inline roommatch::dsp::Sos butterworthSection (double hz, double q, bool highPass)
{
    const auto w = 2.0 * std::numbers::pi * hz / 48000.0;
    const auto c = std::cos (w), alpha = std::sin (w) / (2.0 * q);
    const auto a0 = 1.0 + alpha;
    const auto b0 = (highPass ? 1.0 + c : 1.0 - c) / 2.0;
    return { b0 / a0, (highPass ? -2.0 : 2.0) * b0 / a0, b0 / a0, -2.0 * c / a0, (1.0 - alpha) / a0 };
}

/** An even-order Butterworth low- or high-pass as a cascade of sections. */
inline std::vector<roommatch::dsp::Sos> butterworth (double hz, int order, bool highPass)
{
    std::vector<roommatch::dsp::Sos> s;
    for (int k = 0; k < order / 2; ++k)
        s.push_back (butterworthSection (hz, 1.0 / (2.0 * std::sin (std::numbers::pi * (2 * k + 1) / (2.0 * order))), highPass));
    return s;
}

template <typename T>
std::vector<double> filtered (const std::vector<T>& x, const std::vector<roommatch::dsp::Sos>& sections)
{
    std::vector<roommatch::dsp::BiquadState> state (sections.size());
    std::vector<double> y (x.size());
    for (std::size_t n = 0; n < x.size(); ++n)
    {
        auto v = static_cast<double> (x[n]);
        for (std::size_t k = 0; k < sections.size(); ++k)
            v = state[k].tick (sections[k], v);
        y[n] = v;
    }
    return y;
}
} // namespace rmtest
