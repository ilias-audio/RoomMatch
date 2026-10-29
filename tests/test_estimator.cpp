// The estimator (plan test A3): the model bundle's golden cases through the C++ conditioning and ONNX Runtime
// (this platform's library from the download cache, loaded at run time), within the bundle's own
// tolerances. Also: a missing runtime is reported and never fatal, and the manifest checks refuse bundles
// made for another engine, other engine tables, or input this conditioning does not make.
#include "helpers.hpp"

#include <functional>

#include "conditioning/ImpulseResponse.hpp"
#include "estimator/Bundle.hpp"
#include "estimator/Estimator.hpp"
#include "estimator/OrtRuntime.hpp"

using namespace testing;
namespace est = roommatch::estimator;
namespace cond = roommatch::conditioning;

namespace
{
const auto bundleDir = fs::path (RM_MODELS_DIR) / "roomnet-2026-10";

/** A copy of the bundle's manifest with one change, next to an empty graph file, in a fresh folder. */
fs::path editedBundle (const std::string& tag, const std::function<void (Json&)>& edit)
{
    const auto d = fs::temp_directory_path() / ("roommatch-bundle-" + tag);
    fs::remove_all (d);
    fs::create_directories (d);
    auto m = loadJson (bundleDir / "manifest.json");
    edit (m);
    std::ofstream (d / "manifest.json") << m.dump (1);
    std::ofstream (d / m.at ("graph").at ("file").get<std::string>()) << "";
    return d;
}
} // namespace

// Before any test loads the runtime: once loaded, it stays for the life of the process.
TEST_CASE ("estimator: a missing runtime library is reported, never fatal")
{
    auto& runtime = est::OrtRuntime::instance();
    if (runtime.available())
    {
        MESSAGE ("skipped: ONNX Runtime is already loaded in this process");
        return;
    }
    CHECK_FALSE (runtime.load (bundleDir / "no-such-library"));
    CHECK_FALSE (runtime.available());
    MESSAGE ("reported: " << runtime.error());
    CHECK (runtime.error().find ("no-such-library") != std::string::npos);

    CHECK_FALSE (runtime.load (fs::path (RM_ORT_LIBRARY).filename()));   // never through the search path
    MESSAGE ("reported: " << runtime.error());
    CHECK (runtime.error().find ("absolute") != std::string::npos);
    CHECK_FALSE (runtime.available());

    est::Estimator estimator (est::Bundle::load (bundleDir));   // no session yet: nothing is loaded
    CHECK_THROWS_WITH_AS (estimator.run (std::vector<float> (cond::kWindow), est::Mode::impulseResponse),
                          doctest::Contains ("unavailable"), std::runtime_error);
}

TEST_CASE ("estimator: the manifest is read, and refused for another engine, tables, input or rule")
{
    const auto b = est::Bundle::load (bundleDir);
    CHECK (b.id == "roomnet-2026-10");
    CHECK (b.kMax == 8);
    CHECK (b.embeddingSize == 256);
    CHECK (b.modeImpulseResponse == 0.0f);
    CHECK (b.modeRecording == 1.0f);
    CHECK (b.calibrationGain == doctest::Approx (7.679964234624838));
    CHECK (fs::exists (b.graph));
    CHECK (b.loadGolden().cases.size() == 2);

    const std::vector<std::pair<std::string, std::function<void (Json&)>>> refusals {
        { "fdn-b 2", [] (Json& m) { m["engine"]["major"] = 2; } },
        { "tables_sha256", [] (Json& m) { m["engine"]["tables_sha256"] = std::string (64, '0'); } },
        { "rt60", [] (Json& m) { m["graph"]["outputs"].erase ("rt60"); } },
        { "9 values", [] (Json& m) { m["graph"]["outputs"]["in_gains"]["shape"] = Json::array ({ 1, 9 }); } },
        { "48 kHz", [] (Json& m) { m["graph"]["inputs"]["audio"]["fs"] = 44100; } },
        { "conditioning rules", [] (Json& m) { m["modes"]["recording"]["conditioning"] = "speech_windows_v2"; } },
    };
    for (std::size_t i = 0; i < refusals.size(); ++i)
    {
        const auto& [reason, edit] = refusals[i];
        CAPTURE (reason);
        const auto d = editedBundle (std::to_string (i), edit);
        CHECK_THROWS_WITH_AS (est::Bundle::load (d), doctest::Contains (reason.c_str()), std::runtime_error);
        fs::remove_all (d);
    }
}

TEST_CASE ("estimator A3: the bundle's golden cases through the C++ conditioning and ONNX Runtime")
{
    auto& runtime = est::OrtRuntime::instance();
    REQUIRE_MESSAGE (runtime.load (RM_ORT_LIBRARY), runtime.error());
    MESSAGE ("ONNX Runtime " << runtime.version() << " from " << RM_ORT_LIBRARY);

    const auto bundle = est::Bundle::load (bundleDir);
    const auto golden = bundle.loadGolden();
    est::Estimator estimator (bundle);
    CHECK_THROWS_AS (estimator.run (std::vector<float> (9 * cond::kWindow), est::Mode::recording), std::invalid_argument);

    for (const auto& c : golden.cases)
    {
        CAPTURE (c.name);
        std::vector<float> windows;
        if (c.mode == bundle.modeImpulseResponse)
        {
            // The impulse response as a 48 kHz file through ir_onset_v1: it is already onset-cropped, so
            // the window must come back unchanged.
            const auto ir = cond::prepareIr ({ cond::kFs, { c.audio } });
            CHECK (ir.onset == 0);
            windows.assign (ir.window.begin(), ir.window.end());
            CHECK (windows == c.audio);
        }
        else
            windows = c.audio;   // windows of reverberant speech, as speech_windows_v1 would hand them over

        const auto mode = c.mode == bundle.modeRecording ? est::Mode::recording : est::Mode::impulseResponse;
        const auto e = estimator.run (windows, mode);
        const auto check = est::compare (e.outputs, c.expected, golden, bundle.embeddingSize);
        std::string worst;
        for (const auto& [name, err] : check.worst)
            worst += " " + name + " " + std::to_string (err);
        MESSAGE ("A3 " << c.name << " (" << windows.size() / cond::kWindow << " windows, " << e.milliseconds
                       << " ms): embedding 1 - cosine " << 1.0 - check.embeddingCosine << ";" << worst);
        for (const auto& f : check.failures)
            MESSAGE ("over tolerance: " << f);
        CHECK (check.passed());

        // The knobs are the outputs, bound by name; the band edge is not the network's.
        CHECK (e.params.rt60[3] == e.outputs.at ("rt60")[3]);
        CHECK (e.params.eq3Db[30] == e.outputs.at ("eq3_db")[30]);
        CHECK (e.params.erDamping == e.outputs.at ("er_damping")[0]);
        CHECK (e.params.edgeHz == 23000.0);
        CHECK_FALSE (e.coreMl);
    }
}
