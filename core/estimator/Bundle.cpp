#include "estimator/Bundle.hpp"

#include <algorithm>
#include <fstream>
#include <stdexcept>

#include <nlohmann/json.hpp>

#include "conditioning/Input.hpp"

namespace roommatch::estimator
{
namespace
{
using Json = nlohmann::json;
using fdnb::Params;
using Values = std::vector<double>;

// The engine this build runs; RM_FDNB_TABLES_SHA256 comes from core/engines/fdn_b/tables/tables.json.
constexpr const char* engineId = "fdn-b";
constexpr int engineMajor = 1;

template <std::size_t N>
void put (std::array<double, N>& dst, const Values& v)
{
    std::copy_n (v.begin(), N, dst.begin());
}

/** fdn-b 1's parameter ids, their sizes and their fields: every parameter but the band edge comes from
    the network. */
struct Binding
{
    const char* id;
    std::size_t size;
    void (*set) (Params&, const Values&);
};

const Binding bindings[] {
    { "in_gains", fdnb::kLines, [] (Params& p, const Values& v) { put (p.inGains, v); } },
    { "out_gains", fdnb::kLines, [] (Params& p, const Values& v) { put (p.outGains, v); } },
    { "rt60", fdnb::kBands, [] (Params& p, const Values& v) { put (p.rt60, v); } },
    { "tone_db", fdnb::kSections, [] (Params& p, const Values& v) { put (p.toneDb, v); } },
    { "direct", 1, [] (Params& p, const Values& v) { p.direct = v[0]; } },
    { "size", 1, [] (Params& p, const Values& v) { p.size = v[0]; } },
    { "diffusion", 3, [] (Params& p, const Values& v) { put (p.diffusion, v); } },
    { "predelay", 1, [] (Params& p, const Values& v) { p.predelay = v[0]; } },
    { "direct_damping", 1, [] (Params& p, const Values& v) { p.directDamping = v[0]; } },
    { "direct_eq_db", fdnb::kThird, [] (Params& p, const Values& v) { put (p.directEqDb, v); } },
    { "er_onset_ms", 1, [] (Params& p, const Values& v) { p.erOnsetMs = v[0]; } },
    { "er_level_db", 1, [] (Params& p, const Values& v) { p.erLevelDb = v[0]; } },
    { "er_decay_ms", 1, [] (Params& p, const Values& v) { p.erDecayMs = v[0]; } },
    { "room_volume_m3", 1, [] (Params& p, const Values& v) { p.roomVolumeM3 = v[0]; } },
    { "er_damping", 1, [] (Params& p, const Values& v) { p.erDamping = v[0]; } },
    { "eq3_db", fdnb::kThird, [] (Params& p, const Values& v) { put (p.eq3Db, v); } },
};

Json readJson (const std::filesystem::path& file)
{
    std::ifstream in (file);
    if (! in)
        throw std::runtime_error ("cannot read " + file.string());
    try
    {
        return Json::parse (in);
    }
    catch (const Json::exception& e)
    {
        throw std::runtime_error (file.string() + ": " + e.what());
    }
}

std::vector<float> readFloats (const std::filesystem::path& file, std::size_t count)
{
    std::ifstream in (file, std::ios::binary);
    std::vector<float> v (count);
    in.read (reinterpret_cast<char*> (v.data()), static_cast<std::streamsize> (count * sizeof (float)));
    if (! in || in.peek() != std::ifstream::traits_type::eof())
        throw std::runtime_error (file.string() + ": expected " + std::to_string (count) + " float32 samples");
    return v;
}

void flatten (const Json& j, Values& out)
{
    if (j.is_array())
        for (const auto& e : j)
            flatten (e, out);
    else
        out.push_back (j.get<double>());
}
} // namespace

Bundle Bundle::load (const std::filesystem::path& dir)
{
    const auto fail = [&] (const std::string& why) { return std::runtime_error ("model bundle " + dir.string() + ": " + why); };
    const auto m = readJson (dir / "manifest.json");
    try
    {
        const auto& engine = m.at ("engine");
        if (engine.at ("id") != engineId || engine.at ("major") != engineMajor)
            throw fail ("made for engine " + engine.at ("id").get<std::string>() + " "
                        + std::to_string (engine.at ("major").get<int>()) + "; this build runs " + engineId + " "
                        + std::to_string (engineMajor));
        if (engine.at ("tables_sha256") != RM_FDNB_TABLES_SHA256)
            throw fail (std::string ("made for other ") + engineId + " tables (tables_sha256 differs from this build's)");

        Bundle b;
        b.dir = dir;
        b.id = m.at ("bundle").at ("id");
        b.name = m.at ("bundle").at ("name");
        b.licence = m.at ("bundle").at ("licence");

        const auto& graph = m.at ("graph");
        b.graph = dir / graph.at ("file").get<std::string>();
        if (! std::filesystem::exists (b.graph))
            throw fail ("no graph " + b.graph.filename().string());

        const auto& audio = graph.at ("inputs").at ("audio");
        if (audio.at ("fs") != conditioning::kFs || audio.at ("shape").at (1) != conditioning::kWindow)
            throw fail ("the graph wants windows this plugin does not make (it makes 4 s at 48 kHz)");
        b.kMax = audio.at ("k_max");
        const auto& modes = graph.at ("inputs").at ("mode").at ("values");
        b.modeImpulseResponse = modes.at ("impulse_response");
        b.modeRecording = modes.at ("recording");

        const auto& outputs = graph.at ("outputs");
        for (const auto& bind : bindings)
        {
            if (! outputs.contains (bind.id))
                throw fail (std::string ("the graph does not output ") + bind.id);
            std::size_t size = 1;
            for (const auto& d : outputs.at (bind.id).at ("shape"))
                size *= d.get<std::size_t>();
            if (size != bind.size)
                throw fail (std::string ("the graph's ") + bind.id + " has " + std::to_string (size) + " values, "
                            + engineId + " takes " + std::to_string (bind.size));
        }
        b.embeddingSize = graph.at ("aux").at ("embedding").at ("shape").at (1);

        const auto& ir = m.at ("modes").at ("impulse_response");
        const auto& rec = m.at ("modes").at ("recording");
        if (ir.at ("conditioning") != "ir_onset_v1" || ir.at ("band_edge") != "cliff_edge_v1"
            || rec.at ("conditioning") != "speech_windows_v1" || rec.at ("band_edge") != "none")
            throw fail ("the graph needs conditioning rules this build does not have");

        b.calibrationGain = m.at ("calibration").at ("gain");
        b.isoScale = m.at ("calibration").at ("iso_scale");
        b.golden = dir / m.at ("golden").get<std::string>();
        return b;
    }
    catch (const Json::exception& e)
    {
        throw fail (std::string ("malformed manifest (") + e.what() + ")");
    }
}

Golden Bundle::loadGolden() const
{
    const auto j = readJson (golden);
    try
    {
        Golden g;
        for (const auto& [name, t] : j.at ("tolerances").items())
            g.tolerances[name] = { t.at (0) == "rel", t.at (1).get<double>() };
        g.embeddingCosineMin = j.at ("embedding_cosine_min");
        for (const auto& c : j.at ("cases"))
        {
            GoldenCase gc;
            gc.name = c.at ("name");
            gc.mode = c.at ("mode");
            gc.audio = readFloats (golden.parent_path() / c.at ("audio").get<std::string>(),
                                   c.at ("K").get<std::size_t>() * conditioning::kWindow);
            for (const auto& [name, v] : c.at ("expected").items())
                flatten (v, gc.expected[name]);
            g.cases.push_back (std::move (gc));
        }
        return g;
    }
    catch (const Json::exception& e)
    {
        throw std::runtime_error (golden.string() + ": " + e.what());
    }
}

fdnb::Params knobsFromOutputs (const Outputs& outputs)
{
    Params p;
    for (const auto& bind : bindings)
    {
        const auto& v = outputs.at (bind.id);
        if (v.size() != bind.size)
            throw std::runtime_error (std::string ("output ") + bind.id + " has the wrong size");
        bind.set (p, v);
    }
    return p;
}
} // namespace roommatch::estimator
