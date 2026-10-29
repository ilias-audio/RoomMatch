// Golden data of the analysis tests: tests/golden/analysis/<case>/ (FDN2FDN scripts/plugin/make_golden_analysis.py).
#pragma once

#include <doctest.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <limits>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace golden
{
namespace fs = std::filesystem;
using Json = nlohmann::json;

inline Json readJson (const fs::path& file)
{
    std::ifstream in (file);
    REQUIRE_MESSAGE (in.good(), "missing " << file);
    Json j;
    in >> j;
    return j;
}

template <typename T>
std::vector<double> readArray (const fs::path& file)
{
    std::ifstream in (file, std::ios::binary);
    REQUIRE_MESSAGE (in.good(), "missing " << file);
    std::vector<double> out;
    T v;
    while (in.read (reinterpret_cast<char*> (&v), sizeof (T)))
        out.push_back (static_cast<double> (v));
    return out;
}

/** A number written by the golden script: JSON has no NaN or infinity, so those are strings. */
inline double number (const Json& v)
{
    if (v.is_number())
        return v.get<double>();
    const auto s = v.get<std::string>();
    return s == "nan" ? std::numeric_limits<double>::quiet_NaN()
                      : (s == "inf" ? std::numeric_limits<double>::infinity() : -std::numeric_limits<double>::infinity());
}

inline std::vector<double> numbers (const Json& a)
{
    std::vector<double> out;
    for (const auto& v : a)
        out.push_back (number (v));
    return out;
}

struct Case
{
    std::string name;
    fs::path dir;
    Json json;
    std::vector<double> input;   // the analysed response

    std::vector<double> array (const std::string& key) const
    {
        const auto& a = json.at ("arrays").at (key);
        const auto file = dir / a.at ("file").get<std::string>();
        return a.at ("dtype") == "float32" ? readArray<float> (file) : readArray<double> (file);
    }
};

inline Case load (const fs::path& dir)
{
    Case c { dir.filename().string(), dir, readJson (dir / "case.json"), {} };
    const auto& in = c.json.at ("input");
    const auto length = in.at ("length").get<std::size_t>();
    if (in.contains ("engine_case"))
    {
        // a render: the engine golden IR at the training energy
        const auto ir = readArray<float> (fs::path (RM_GOLDEN_DIR) / "engine" / in.at ("engine_case").get<std::string>() / "ir.f32");
        const auto scale = in.at ("scale").get<double>();
        for (const auto v : ir)
            c.input.push_back (v * scale);
    }
    else
        c.input = c.array ("input");
    REQUIRE (c.input.size() <= length);
    c.input.resize (length, 0.0);   // measured rooms are stored up to their last non-zero sample
    return c;
}

inline std::vector<Case> cases()
{
    std::vector<fs::path> dirs;
    const auto root = fs::path (RM_GOLDEN_DIR) / "analysis";
    if (fs::exists (root))
        for (const auto& e : fs::directory_iterator (root))
            if (e.is_directory() && fs::exists (e.path() / "case.json"))
                dirs.push_back (e.path());
    std::sort (dirs.begin(), dirs.end());
    std::vector<Case> out;
    for (const auto& d : dirs)
        out.push_back (load (d));
    REQUIRE_MESSAGE (! out.empty(), "no golden data in " << root);
    return out;
}

inline const Case& find (const std::vector<Case>& all, const std::string& name)
{
    const auto it = std::find_if (all.begin(), all.end(), [&] (const Case& c) { return c.name == name; });
    REQUIRE_MESSAGE (it != all.end(), "no golden case " << name);
    return *it;
}

/** Both NaN, or the same infinity, or both finite. */
inline bool sameKind (double a, double b)
{
    if (std::isnan (a) || std::isnan (b))
        return std::isnan (a) && std::isnan (b);
    if (std::isinf (a) || std::isinf (b))
        return a == b;
    return true;
}

/** The largest error seen and where, for the report. Errors of mismatched NaN / infinity count as infinite. */
struct Worst
{
    double error = 0.0;
    std::string where;

    void relative (double got, double want, const std::string& w)
    {
        add (! sameKind (got, want) ? std::numeric_limits<double>::infinity()
                                    : (std::isfinite (want) ? std::abs (got - want) / std::max (std::abs (want), 1e-12) : 0.0),
             w);
    }

    void absolute (double got, double want, const std::string& w)
    {
        add (! sameKind (got, want) ? std::numeric_limits<double>::infinity() : (std::isfinite (want) ? std::abs (got - want) : 0.0), w);
    }

    void add (double e, const std::string& w)
    {
        if (e > error)
        {
            error = e;
            where = w;
        }
    }
};
} // namespace golden
