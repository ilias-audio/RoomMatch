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
    const auto& render = golden::find (all, "net_ir_r05");

    // A reference as the plugin analyses it once per load (ISO numbers, then the graphs), and a render as the
    // measured layer analyses it, against that reference. The best of three runs.
    struct Cost
    {
        double iso = 1e9, graphs = 1e9, render = 1e9;
    };
    const auto cost = [&] (const golden::Case& room) {
        Cost c;
        for (int run = 0; run < 3; ++run)
        {
            const auto t0 = Clock::now();
            const auto r = analyseIso (room.input);
            const auto t1 = Clock::now();
            const auto lateEnd = lateWindowEnd (room.input, r);
            const auto mask = octaveIntersections (r);
            const auto relief = energyDecayRelief (room.input, room.input.size(), mask);
            const auto power = powerResponse (room.input);
            const auto colour = colourWindows (room.input, kReferencePeakSearch, lateEnd);
            const auto env = earlyEnvelope (room.input);
            const auto t2 = Clock::now();
            const auto ri = analyseIso (render.input);
            const auto rr = energyDecayRelief (render.input, room.input.size());
            const auto rp = powerResponse (render.input);
            const auto rc = colourWindows (render.input, kRenderPeakSearch, lateEnd);
            const auto re = earlyEnvelope (render.input);
            const auto curve = schroederCurve (render.input);
            const auto t3 = Clock::now();
            CHECK ((relief.frames > 0 && rr.frames > 0 && ! power.db.empty() && ! rp.db.empty()));
            CHECK ((! colour.late.db.empty() && ! rc.late.db.empty() && env[0] >= 0.0 && re[0] >= 0.0));
            CHECK ((ri.analysed && ! curve.db.empty()));
            c.iso = std::min (c.iso, ms (t0, t1));
            c.graphs = std::min (c.graphs, ms (t1, t2));
            c.render = std::min (c.render, ms (t2, t3));
        }
        return c;
    };
    for (const auto* name : { "r12", "r05" })   // St Paul's (the longest decay), OK5 (a 0.5 s room)
    {
        const auto c = cost (golden::find (all, name));
        MESSAGE ("4 s reference " << std::string (name) << ": ISO analysis " << c.iso << " ms + graph data " << c.graphs << " ms = "
                                  << c.iso + c.graphs << " ms; a 4 s render against it, ISO and graph data " << c.render << " ms");
    }

    // One measurement of the fine-tune: the decay pass's Schroeder T30, and a tone pass's correction.
    const auto& room = golden::find (all, "r05");
    const auto t0 = Clock::now();
    const double bandsHz[] { 125.0, 250.0, 500.0, 1000.0, 2000.0, 4000.0, 8000.0 };
    const auto t30 = schroederT30 (render.input, bandsHz);
    const auto t1 = Clock::now();
    const auto tone = lateToneCorrection (room.input, render.input, 1.6, 23000.0);
    const auto t2 = Clock::now();
    CHECK (t30.size() == 7);
    CHECK (std::isfinite (tone.levelDb));
    MESSAGE ("fine-tune measurements of a 4 s render: Schroeder T30 (7 bands) " << ms (t0, t1) << " ms, tone correction "
                                                                                << ms (t1, t2) << " ms");
}
