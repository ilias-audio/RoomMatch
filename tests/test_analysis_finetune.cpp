// The fine-tune's measurements against real_rir_eval / amortised_module, and the cost of a full analysis.
#include <doctest.h>

#include <chrono>
#include <string>

#include "analysis/FineTune.hpp"
#include "analysis/Graphs.hpp"
#include "analysis_golden.hpp"

using namespace roommatch::analysis;

TEST_CASE ("Schroeder T30 matches amortised_module.schroeder_t30")
{
    golden::Worst f64, f32;
    for (const auto& c : golden::cases())
    {
        const auto& sj = c.json.at ("schroeder_t30");
        const auto bands = sj.at ("bands_hz").get<std::vector<double>>();
        const auto t30 = schroederT30 (c.input, bands);
        const auto want64 = golden::numbers (sj.at ("f64")), want32 = golden::numbers (sj.at ("f32_research"));
        for (std::size_t b = 0; b < bands.size(); ++b)
        {
            const auto where = c.name + " " + std::to_string (bands[b]) + " Hz";
            f64.relative (t30[b], want64[b], where);
            f32.relative (t30[b], want32[b], where);
        }
    }
    MESSAGE ("Schroeder T30: worst relative error " << f64.error << " against the float64 transcription (" << f64.where
                                                    << "), " << f32.error << " against the float32 original (" << f32.where << ")");
    CHECK (f64.error <= 1e-6);
    // The research function computes in float32; the float64 transcription differs from it by up to 2.2e-7.
    CHECK (f32.error <= 1e-6);
}

TEST_CASE ("late tone correction matches real_rir_eval.late_tone_correction")
{
    const auto all = golden::cases();
    const auto pairs = golden::readJson (golden::fs::path (RM_GOLDEN_DIR) / "analysis" / "pairs.json");
    golden::Worst err;
    for (const auto& p : pairs.at ("pairs"))
    {
        const auto& target = golden::find (all, p.at ("target").get<std::string>());
        const auto& render = golden::find (all, p.at ("render").get<std::string>());
        const auto where = target.name + " / " + render.name;
        const auto c = lateToneCorrection (target.input, render.input, golden::number (p.at ("t_end_s")), p.at ("edge_hz").get<double>());
        err.absolute (c.levelDb, golden::number (p.at ("level_db")), where + " level");
        const auto bands = golden::numbers (p.at ("band_db"));
        REQUIRE (bands.size() == c.bandDb.size());
        for (std::size_t k = 0; k < bands.size(); ++k)
            err.absolute (c.bandDb[k], bands[k], where + " knot " + std::to_string (k));
    }
    MESSAGE ("late tone correction: worst error " << err.error << " dB (" << err.where << ")");
    CHECK (err.error <= 1e-6);
}

TEST_CASE ("analysis cost of a 4 s impulse response")
{
    using Clock = std::chrono::steady_clock;
    const auto ms = [] (Clock::time_point a, Clock::time_point b) { return std::chrono::duration<double, std::milli> (b - a).count(); };
    const auto all = golden::cases();
    const auto& room = golden::find (all, "r12");       // St Paul's: 4 s, the longest decay
    const auto& render = golden::find (all, "net_ir_r05");

    double iso = 1e9, graphs = 1e9, renderGraphs = 1e9, fineTune = 1e9;
    for (int run = 0; run < 3; ++run)   // the best of three runs
    {
        const auto t0 = Clock::now();
        const auto r = analyseIso (room.input);
        const auto t1 = Clock::now();
        const auto mask = octaveIntersections (r);
        const auto relief = energyDecayRelief (room.input, room.input.size(), mask);
        const auto power = powerResponse (room.input);
        const auto colour = colourWindows (room.input, kReferencePeakSearch, lateWindowEnd (room.input, r));
        const auto env = earlyEnvelope (room.input);
        const auto t2 = Clock::now();
        const auto ri = analyseIso (render.input);
        const auto rr = energyDecayRelief (render.input, room.input.size());
        const auto rp = powerResponse (render.input);
        const auto rc = colourWindows (render.input, kRenderPeakSearch, lateWindowEnd (room.input, r));
        const auto re = earlyEnvelope (render.input);
        const auto curve = schroederCurve (render.input);
        const auto t3 = Clock::now();
        const double bandsHz[] { 125.0, 250.0, 500.0, 1000.0, 2000.0, 4000.0, 8000.0 };
        const auto t30 = schroederT30 (render.input, bandsHz);
        const auto tone = lateToneCorrection (room.input, render.input, r.bands[kBroadband].intersectionS, 23000.0);
        const auto t4 = Clock::now();
        CHECK (relief.frames > 0);
        CHECK (rr.frames > 0);
        CHECK (! power.db.empty());
        CHECK (! rp.db.empty());
        CHECK (! colour.late.db.empty());
        CHECK (! rc.late.db.empty());
        CHECK (env[0] >= 0.0);
        CHECK (re[0] >= 0.0);
        CHECK (ri.analysed);
        CHECK (! curve.db.empty());
        CHECK (t30.size() == 7);
        CHECK (std::isfinite (tone.levelDb));
        iso = std::min (iso, ms (t0, t1));
        graphs = std::min (graphs, ms (t1, t2));
        renderGraphs = std::min (renderGraphs, ms (t2, t3));
        fineTune = std::min (fineTune, ms (t3, t4));
    }
    MESSAGE ("4 s reference (St Paul's): ISO analysis " << iso << " ms + graph data " << graphs << " ms = " << iso + graphs
                                                        << " ms; 4 s render, ISO and graph data " << renderGraphs
                                                        << " ms; one fine-tune measurement (Schroeder T30, 7 bands, and the "
                                                           "tone correction) "
                                                        << fineTune << " ms");
}
