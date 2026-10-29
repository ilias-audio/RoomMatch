// The graph data against its Python definitions (FDN2FDN make_golden_analysis.py): every value to 1e-6 dB where
// finite, NaN and infinities in the same places.
#include <doctest.h>

#include <string>

#include "analysis/Graphs.hpp"
#include "analysis_golden.hpp"

using namespace roommatch::analysis;

namespace
{
constexpr double kTolDb = 1e-6;
constexpr double kTolRel = 1e-6;   // frequencies, seconds, slopes and plain ratios

/** A render's reference room (the IR its parameters were predicted from); any other response is its own. */
const golden::Case& referenceOf (const std::vector<golden::Case>& all, const golden::Case& c)
{
    return c.json.contains ("reference") ? golden::find (all, c.json.at ("reference").get<std::string>()) : c;
}
} // namespace

TEST_CASE ("energy decay relief, power response, colour windows, envelope, curves and numbers match their Python references")
{
    const auto all = golden::cases();
    golden::Worst db, rel;
    for (const auto& c : all)
    {
        CAPTURE (c.name);
        const auto iso = analyseIso (c.input);
        const auto& ref = referenceOf (all, c);
        const auto refIso = &ref == &c ? iso : analyseIso (ref.input);

        // Energy decay relief: a reference masked at its octave intersections, a render as it is.
        const auto& rj = c.json.at ("relief");
        const auto mask = octaveIntersections (iso);
        const auto relief = energyDecayRelief (c.input, rj.at ("length").get<std::size_t>(),
                                               rj.at ("masked").get<bool>() ? std::span<const double> (mask) : std::span<const double> {});
        CHECK (relief.firstBin == rj.at ("first_bin").get<std::size_t>());
        CHECK (relief.bins == rj.at ("bins").get<std::size_t>());
        CHECK (relief.frames == rj.at ("frames").get<std::size_t>());
        const auto sub = c.array ("relief_db_sub");
        const auto bStep = rj.at ("sub_bin_step").get<std::size_t>(), fStep = rj.at ("sub_frame_step").get<std::size_t>();
        const auto subFrames = (relief.frames + fStep - 1) / fStep;
        std::size_t i = 0;
        for (std::size_t b = 0; b < relief.bins; b += bStep)
            for (std::size_t f = 0; f < relief.frames; f += fStep, ++i)
                db.absolute (relief.db[b * relief.frames + f], sub.at (i),
                             c.name + " relief at " + std::to_string (relief.hz (b)) + " Hz, frame " + std::to_string (f));
        CHECK (i == sub.size());
        CHECK (subFrames * ((relief.bins + bStep - 1) / bStep) == sub.size());

        // 1/24-octave power response
        const auto pr = powerResponse (c.input);
        const auto hz = c.array ("power_hz"), pdb = c.array ("power_db");
        REQUIRE (pr.centresHz.size() == hz.size());
        for (std::size_t k = 0; k < hz.size(); ++k)
        {
            rel.relative (pr.centresHz[k], hz[k], c.name + " power response centre");
            db.absolute (pr.db[k], pdb[k], c.name + " power response at " + std::to_string (hz[k]) + " Hz");
        }

        // colour windows, measured from the response's own peak, ending at the reference's late end
        const auto& cj = c.json.at ("colour");
        const auto lateEnd = lateWindowEnd (ref.input, refIso);
        CHECK (lateEnd == cj.at ("late_end").get<std::size_t>());
        const auto colour = colourWindows (c.input, cj.at ("peak_search").get<std::size_t>(), lateEnd);
        const std::pair<const char*, const BandLevels*> windows[] { { "direct", &colour.direct }, { "early", &colour.early },
                                                                    { "late", &colour.late } };
        for (const auto& [name, w] : windows)
        {
            const auto centres = golden::numbers (cj.at (name).at ("centres_hz")), levels = golden::numbers (cj.at (name).at ("db"));
            REQUIRE (w->centresHz.size() == centres.size());
            REQUIRE (w->db.size() == levels.size());
            for (std::size_t k = 0; k < centres.size(); ++k)
            {
                rel.relative (w->centresHz[k], centres[k], c.name + " colour centre");
                db.absolute (w->db[k], levels[k], c.name + " colour " + name + " at " + std::to_string (centres[k]) + " Hz");
            }
        }

        // the first 100 ms, in dB re the reference room's loudest frame
        const auto& ej = c.json.at ("envelope");
        const auto power = earlyEnvelope (c.input);
        const auto refPower = earlyEnvelope (ref.input);
        const auto loudest = *std::max_element (refPower.begin(), refPower.end());
        rel.relative (loudest, golden::number (ej.at ("ref_power")), c.name + " envelope reference");
        const auto want = golden::numbers (ej.at ("power")), wantDb = golden::numbers (ej.at ("db"));
        const auto got = envelopeDb (power, loudest);
        for (std::size_t k = 0; k < kEnvelopeFrames; ++k)
        {
            rel.relative (power[k], want[k], c.name + " envelope power");
            db.absolute (got[k], wantDb[k], c.name + " envelope at " + std::to_string (k) + " ms");
        }

        // a render's energy decay: the plain Schroeder curve of the broadband band, with its T30 line
        if (c.json.contains ("schroeder_fit"))
        {
            const auto curve = schroederCurve (c.input);
            const auto want = c.array ("schroeder_bb_db");
            REQUIRE (curve.db.size() == want.size());
            for (std::size_t k = 0; k < want.size(); ++k)
                db.absolute (curve.db[k], want[k], c.name + " Schroeder curve at " + std::to_string (k) + " ms");
            db.absolute (curve.t30Fit.intercept, golden::number (c.json.at ("schroeder_fit").at ("intercept_db")), c.name + " T30 line");
            rel.relative (curve.t30Fit.slope, golden::number (c.json.at ("schroeder_fit").at ("slope_db_s")), c.name + " T30 line");
        }

        // the numbers row
        const auto& nj = c.json.at ("numbers");
        const auto n = numbers (iso);
        rel.relative (n.t30MidS, golden::number (nj.at ("t30_mid_s")), c.name + " T30 mid");
        rel.relative (n.edtMidS, golden::number (nj.at ("edt_mid_s")), c.name + " EDT mid");
        db.absolute (n.c50Db, golden::number (nj.at ("c50_db")), c.name + " C50");
        db.absolute (n.c80Db, golden::number (nj.at ("c80_db")), c.name + " C80");
        rel.relative (n.d50, golden::number (nj.at ("d50")), c.name + " D50");
        rel.relative (n.tsS, golden::number (nj.at ("ts_s")), c.name + " Ts");
        db.absolute (n.drrDb, golden::number (nj.at ("drr_db")), c.name + " DRR");
    }
    MESSAGE ("graphs: worst dB error " << db.error << " (" << db.where << "); worst relative error " << rel.error << " ("
                                       << rel.where << ")");
    CHECK (db.error <= kTolDb);
    CHECK (rel.error <= kTolRel);
}
