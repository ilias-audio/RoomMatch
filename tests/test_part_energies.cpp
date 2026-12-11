// The level readouts' energies (fdnb::partEnergies, from spectra) against the same parts rendered in time.
#include "helpers.hpp"

#include "engines/fdn_b/Render.hpp"

using namespace testing;

namespace
{
double energy (const std::vector<double>& x)
{
    double sum = 0.0;
    for (const auto v : x)
        sum += v * v;
    return sum;
}
} // namespace

TEST_CASE ("part energies match the parts rendered on their own")
{
    const auto root = goldenDir ("engine");
    REQUIRE_MESSAGE (fs::exists (root), "no golden data in " << root);
    fs::path dir;
    for (const auto& e : fs::directory_iterator (root))
        if (e.is_directory() && fs::exists (e.path() / "case.json") && (dir.empty() || e.path() < dir))
            dir = e.path();
    REQUIRE (! dir.empty());
    const auto p = paramsFrom (loadJson (dir / "case.json"));
    constexpr int n = roommatch::fdnb::kIrLength;

    roommatch::fdnb::PartEnergies parts;
    roommatch::fdnb::renderImpulse (p, {}, n, false, &parts);
    CHECK (parts.direct > 0.0);
    CHECK (parts.early > 0.0);
    CHECK (parts.late > 0.0);

    // Direct alone: no loop output, no early reflections.
    auto direct = p;
    direct.outGains.fill (0.0);
    direct.erLevelDb = -300.0;
    const auto directOnly = roommatch::fdnb::renderImpulse (direct, {}, n, false);
    CHECK (energy (directOnly) == doctest::Approx (parts.direct).epsilon (0.01));

    // Early alone: the direct sound and early reflections, less the direct sound (the parts add linearly).
    auto withEarly = direct;
    withEarly.erLevelDb = p.erLevelDb;
    auto earlyOnly = roommatch::fdnb::renderImpulse (withEarly, {}, n, false);
    for (std::size_t i = 0; i < earlyOnly.size(); ++i)
        earlyOnly[i] -= directOnly[i];
    CHECK (energy (earlyOnly) == doctest::Approx (parts.early).epsilon (0.01));

    // Late alone: no direct gain silences the direct sound and the early reflections (set against it).
    auto late = p;
    late.direct = 0.0;
    roommatch::fdnb::PartEnergies lateParts;
    const auto lateOnly = roommatch::fdnb::renderImpulse (late, {}, n, false, &lateParts);
    CHECK (energy (lateOnly) == doctest::Approx (parts.late).epsilon (0.02));
    CHECK (lateParts.late == doctest::Approx (parts.late).epsilon (1e-12));
}
