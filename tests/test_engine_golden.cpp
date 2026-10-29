// Engine parity against the float64 reference of the model's reverb (plan tests C1, C2, C3).
// Golden data: tests/golden/engine/<case>/ (FDN2FDN scripts/plugin/make_golden.py).
#include "helpers.hpp"

#include "engines/fdn_b/Design.hpp"
#include "engines/fdn_b/Render.hpp"

using namespace testing;
using roommatch::fdnb::Options;

namespace
{
std::vector<fs::path> caseDirs()
{
    std::vector<fs::path> dirs;
    const auto root = goldenDir ("engine");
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
    REQUIRE_MESSAGE (! dirs.empty(), "no golden data in " << goldenDir ("engine"));

    Options pure;              // the model itself: no shelf guard
    pure.shelfGuard = false;

    for (const auto& dir : dirs)
    {
        const auto c = loadJson (dir / "case.json");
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
