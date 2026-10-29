// The ISO 3382 analysis against rirdb's analyser (plan test D): values to 1e-4 relative, every validity flag and
// decay mode equal, decay curves to 1e-6 dB.
#include <doctest.h>

#include <string>

#include "analysis/Iso.hpp"
#include "analysis_golden.hpp"

using namespace roommatch::analysis;

namespace
{
constexpr double kValueTol = 1e-4;   // relative (plan D)
constexpr double kCurveTolDb = 1e-6;

std::string modeName (DecayMode m)
{
    return m == DecayMode::lundeby ? "lundeby" : (m == DecayMode::schroederNoFloor ? "schroeder_nofloor" : "failed");
}

struct Named
{
    const char* name;
    Measure IsoBand::*measure;
};
constexpr Named kMeasures[] { { "edt", &IsoBand::edt }, { "t20", &IsoBand::t20 }, { "t30", &IsoBand::t30 },
                              { "ldt", &IsoBand::ldt }, { "c50", &IsoBand::c50 }, { "c80", &IsoBand::c80 },
                              { "d50", &IsoBand::d50 }, { "ts", &IsoBand::ts } };
} // namespace

TEST_CASE ("ISO analysis matches rirdb's analyser (plan test D)")
{
    golden::Worst values, curves;
    int flags = 0, flagsEqual = 0;
    for (const auto& c : golden::cases())
    {
        CAPTURE (c.name);
        const auto& want = c.json.at ("iso");
        const auto r = analyseIso (c.input);
        REQUIRE (r.analysed);
        CHECK (r.start == want.at ("start").get<std::size_t>());
        CHECK (r.length == want.at ("length").get<std::size_t>());
        values.relative (r.noisePower, golden::number (want.at ("noise_power")), c.name + " noise power");
        values.relative (r.drrDb, golden::number (want.at ("drr_db")), c.name + " DRR");
        values.relative (r.directPeakMs, golden::number (want.at ("direct_peak_ms")), c.name + " direct peak");
        for (const auto& m : kMeasures)   // rirdb forms single numbers for all but LDT
            if (want.contains (std::string (m.name) + "_mid"))
                values.relative (r.mid (m.measure), golden::number (want.at (std::string (m.name) + "_mid")), c.name + " " + m.name + " mid");

        const auto bandsDb = c.array ("edc_bands_db");
        const auto stride = bandsDb.size() / kIsoBands;
        for (std::size_t b = 0; b < kIsoBands; ++b)
        {
            const auto& wb = want.at ("bands")[b];
            const auto& got = r.bands[b];
            const auto where = c.name + " " + wb.at ("label").get<std::string>();
            CAPTURE (where);
            CHECK (modeName (got.mode) == wb.at ("mode").get<std::string>());
            values.relative (got.intersectionS, golden::number (wb.at ("intersection_s")), where + " intersection");
            values.relative (got.noisePower, golden::number (wb.at ("noise_power")), where + " noise");
            values.relative (got.decayRangeDb, golden::number (wb.at ("decay_range_db")), where + " decay range");
            values.relative (got.tBest, golden::number (wb.at ("tbest")), where + " t_best");
            for (const auto& m : kMeasures)
            {
                const auto& v = got.*m.measure;
                values.relative (v.value, golden::number (wb.at (m.name)), where + " " + m.name);
                ++flags;
                flagsEqual += v.valid == wb.at (std::string ("valid_") + m.name).get<bool>() ? 1 : 0;
                CHECK_MESSAGE (v.valid == wb.at (std::string ("valid_") + m.name).get<bool>(), m.name << " validity");
            }
            values.relative (got.curve.t30Fit.intercept, golden::number (wb.at ("t30_fit_intercept_db")), where + " T30 line");
            values.relative (got.curve.t30Fit.slope, golden::number (wb.at ("t30_fit_slope_db_s")), where + " T30 line");

            // the decay curve: every 10 ms against the band's stored curve
            for (std::size_t k = 0; k < stride; ++k)
            {
                const auto i = k * (480 / kCurveStep);
                const auto have = i < got.curve.db.size() ? got.curve.db[i] : kNan;
                curves.absolute (have, bandsDb[b * stride + k], where + " decay curve at " + std::to_string (k * 10) + " ms");
            }
        }

        // the broadband curve every 1 ms (the energy decay graph of a measured room)
        const auto bb = c.array ("curve_bb_db");
        REQUIRE (bb.size() == r.bands[kBroadband].curve.db.size());
        for (std::size_t k = 0; k < bb.size(); ++k)
            curves.absolute (r.bands[kBroadband].curve.db[k], bb[k], c.name + " broadband curve at " + std::to_string (k) + " ms");
    }
    MESSAGE ("D: worst relative error " << values.error << " (" << values.where << "); validity flags equal " << flagsEqual
                                        << "/" << flags << "; worst decay-curve error " << curves.error << " dB ("
                                        << curves.where << ")");
    CHECK (values.error <= kValueTol);
    CHECK (flagsEqual == flags);
    CHECK (curves.error <= kCurveTolDb);
}
