// The C++ fine-tune against its Python reference (FDN2FDN scripts/plugin/finetune_ref.py in plugin mode: float64
// renders, delays rounded, no shelf guard): every pass with the ISO values injected (plan test E1), then end to end
// with the C++ ISO analysis (E2).
#include "helpers.hpp"

#include <chrono>
#include <limits>

#include "engines/fdn_b/FineTune.hpp"

using namespace testing;
using roommatch::fdnb::FineTuneBounds;
using roommatch::fdnb::FineTuneMeasurement;
using roommatch::fdnb::Options;
using roommatch::fdnb::Params;

namespace
{
constexpr auto inf = std::numeric_limits<double>::infinity();

double number (const Json& v) { return v.is_null() ? std::nan ("") : v.get<double>(); }

template <std::size_t N>
std::array<double, N> numbers (const Json& a)
{
    REQUIRE (a.size() == N);
    std::array<double, N> out {};
    for (std::size_t i = 0; i < N; ++i)
        out[i] = number (a[i]);
    return out;
}

FineTuneBounds boundsFrom (const Json& b)
{
    FineTuneBounds r;
    r.rt60Min = b.at ("rt60_s")[0];
    r.rt60Max = b.at ("rt60_s")[1];
    r.outLogMin = b.at ("out_log")[0];
    r.outLogMax = b.at ("out_log")[1];
    r.eqDb = b.at ("eq_db");
    r.toneDb = b.at ("tone_db");
    r.ratioMin = b.at ("ratio")[0];
    r.ratioMax = b.at ("ratio")[1];
    r.colourGain = b.at ("colour_gain");
    return r;
}

std::vector<fs::path> cases()
{
    std::vector<fs::path> dirs;
    for (const auto& e : fs::directory_iterator (goldenDir ("finetune")))
        if (fs::exists (e.path() / "case.json"))
            dirs.push_back (e.path());
    std::sort (dirs.begin(), dirs.end());
    return dirs;
}

Options pluginMode()   // the reference renders as the model does, without the plugin's shelf guard
{
    Options o;
    o.roundDelays = true;
    o.shelfGuard = false;
    return o;
}

/** Largest difference over the entries, relative or absolute; the same NaN pattern is required (a NaN on one side
    only is an infinite error). */
template <typename A, typename B>
double worst (const A& got, const B& want, bool relative)
{
    REQUIRE (std::size (got) == std::size (want));
    auto e = 0.0;
    for (std::size_t i = 0; i < std::size (got); ++i)
    {
        const auto g = static_cast<double> (got[i]), w = static_cast<double> (want[i]);
        if (std::isnan (g) || std::isnan (w))
        {
            e = std::isnan (g) && std::isnan (w) ? e : inf;
            continue;
        }
        e = std::max (e, relative ? std::abs (g / w - 1.0) : std::abs (g - w));
    }
    return e;
}

struct Errors
{
    double rt60 = 0.0, gains = 0.0, db = 0.0, outLog = 0.0;
};

Errors compareKnobs (const Params& got, double gotOutLog, const Json& want)
{
    const auto w = paramsFrom (want);
    Errors e;
    e.rt60 = worst (got.rt60, w.rt60, true);
    e.gains = worst (got.outGains, w.outGains, true);
    e.db = std::max ({ worst (got.eq3Db, w.eq3Db, false), worst (got.directEqDb, w.directEqDb, false),
                       worst (got.toneDb, w.toneDb, false) });
    e.outLog = std::abs (gotOutLog - want.at ("out_log").get<double>());
    return e;
}
} // namespace

TEST_CASE ("E1 fine-tune: every pass against the reference, ISO values injected")
{
    const auto dirs = cases();
    REQUIRE (! dirs.empty());
    for (const auto& dir : dirs)
    {
        CAPTURE (dir.filename().string());
        const auto c = loadJson (dir / "case.json");
        const auto target = loadArray (dir, c.at ("arrays"), "target");
        const auto& tol = c.at ("tolerances");
        const double rel = tol.at ("rt60_rel"), gainRel = tol.at ("gain_rel"), dbAbs = tol.at ("db_abs");

        FineTuneMeasurement m;
        m.t30 = numbers<7> (c.at ("measured").at ("t30_s"));
        m.tEndS = c.at ("measured").at ("t_end_s");
        const auto r = roommatch::fdnb::fineTune (paramsFrom (c.at ("network")), target, m, boundsFrom (c.at ("bounds")),
                                                  pluginMode());

        auto level = 0.0;
        for (const auto g : r.start.outGains)
            level += g * g;
        const auto start = compareKnobs (r.start, 0.5 * std::log (level), c.at ("start"));
        CHECK (start.rt60 <= rel);
        CHECK (start.gains <= gainRel);
        CHECK (start.db <= dbAbs);
        CHECK (start.outLog <= gainRel);

        const auto& passes = c.at ("passes");
        REQUIRE (r.passes.size() == passes.size());
        for (std::size_t i = 0; i < passes.size(); ++i)
        {
            CAPTURE (i);
            const auto& want = passes[i];
            const auto& got = r.passes[i];
            REQUIRE (got.decay == (want.at ("kind") == "decay"));
            double measured = 0.0, steered = 0.0;
            if (got.decay)
            {
                measured = worst (got.renderedT30, numbers<7> (want.at ("schroeder_t30_s")), true);
                steered = worst (got.ratio, numbers<7> (want.at ("ratio")), true);
                CHECK (measured <= rel);
                CHECK (steered <= rel);
            }
            else
            {
                measured = std::abs (got.levelDb - want.at ("level_db").get<double>());
                steered = worst (got.colourDb, numbers<roommatch::fdnb::kThird> (want.at ("colour_db")), false);
                CHECK (measured <= dbAbs);
                CHECK (steered <= dbAbs);
            }
            const auto after = compareKnobs (got.after, got.outLogAfter, want.at ("after"));
            MESSAGE (dir.filename().string() << " pass " << i + 1 << std::string (got.decay ? " (decay)" : " (tone)") << ": measured "
                                             << measured << ", correction " << steered
                                             << "; after it rt60 " << after.rt60 << " rel, gains " << after.gains
                                             << " rel, EQs " << after.db << " dB, log level " << after.outLog);
            CHECK (after.rt60 <= rel);
            CHECK (after.gains <= gainRel);
            CHECK (after.db <= dbAbs);
            CHECK (after.outLog <= gainRel);
        }
    }
}

TEST_CASE ("E2 fine-tune end to end, with the C++ ISO analysis of the target")
{
    for (const auto& dir : cases())
    {
        CAPTURE (dir.filename().string());
        const auto c = loadJson (dir / "case.json");
        const auto target = loadArray (dir, c.at ("arrays"), "target");
        const auto started = std::chrono::steady_clock::now();
        const auto m = roommatch::fdnb::measureTarget (target, c.at ("iso_scale"));
        const auto t30 = worst (m.t30, numbers<7> (c.at ("measured").at ("t30_s")), true);
        const auto tEnd = std::abs (m.tEndS / c.at ("measured").at ("t_end_s").get<double>() - 1.0);
        CHECK (t30 <= 1e-4);   // the ISO port's own tolerance (plan test D)
        CHECK (tEnd <= 1e-4);

        const auto r = roommatch::fdnb::fineTune (paramsFrom (c.at ("network")), target, m, boundsFrom (c.at ("bounds")),
                                                  pluginMode());
        const auto ms = std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - started).count();
        const auto want = paramsFrom (c.at ("passes").back().at ("after"));
        std::vector<double> change;
        for (std::size_t k = 0; k < want.rt60.size(); ++k)
            change.push_back (std::abs (r.knobs.rt60[k] / want.rt60[k] - 1.0));
        std::sort (change.begin(), change.end());
        MESSAGE (dir.filename().string() << ": measured T30 " << t30 << " rel, noise-floor time " << tEnd
                                         << " rel; final decay knobs, median |change| " << change[change.size() / 2]
                                         << ", largest " << change.back() << "; measure + fine-tune " << ms << " ms");
        CHECK (change[change.size() / 2] <= 0.02);   // plan E2
        CHECK (change.back() <= 1e-3);               // tighter in practice: the analysis port is exact to 1e-4
    }
}
