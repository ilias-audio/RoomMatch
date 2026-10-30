#include "Match.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <stdexcept>

#include "RoomMatchExamples.h"

namespace roommatch::plugin
{
namespace
{
template <std::size_t N>
void fill (std::array<double, N>& dst, const nlohmann::json& src)
{
    if (src.size() != N)
        throw std::invalid_argument ("expected " + std::to_string (N) + " values");
    for (std::size_t i = 0; i < N; ++i)
        dst[i] = src.at (i).get<double>();
}

template <std::size_t N>
nlohmann::json values (const std::array<double, N>& a)
{
    return std::vector<double> (a.begin(), a.end());
}

/** An embedded file, by its name in assets/examples. */
const char* resource (const juce::String& file, int& size)
{
    for (int i = 0; i < RoomMatchExamples::namedResourceListSize; ++i)
        if (file == RoomMatchExamples::originalFilenames[i])
            return RoomMatchExamples::getNamedResource (RoomMatchExamples::namedResourceList[i], size);
    size = 0;
    return nullptr;
}

std::optional<nlohmann::json> exampleJson (int index)
{
    if (! juce::String (RoomMatchExamples::originalFilenames[index]).endsWith (".json"))
        return std::nullopt;
    int size = 0;
    const auto* text = RoomMatchExamples::getNamedResource (RoomMatchExamples::namedResourceList[index], size);
    auto j = nlohmann::json::parse (text, text + size, nullptr, false);
    if (j.is_discarded())
        return std::nullopt;
    return j;
}

juce::String text (const nlohmann::json& j, const char* key)
{
    return juce::String::fromUTF8 (j.at (key).get<std::string>().c_str());
}
} // namespace

fdnb::Params paramsFromJson (const nlohmann::json& j, double edgeHz)
{
    fdnb::Params p;
    fill (p.inGains, j.at ("in_gains"));
    fill (p.outGains, j.at ("out_gains"));
    fill (p.rt60, j.at ("rt60"));
    fill (p.toneDb, j.at ("tone_db"));
    fill (p.diffusion, j.at ("diffusion"));
    fill (p.directEqDb, j.at ("direct_eq_db"));
    fill (p.eq3Db, j.at ("eq3_db"));
    p.direct = j.at ("direct");
    p.size = j.at ("size");
    p.predelay = j.at ("predelay");
    p.directDamping = j.at ("direct_damping");
    p.erOnsetMs = j.at ("er_onset_ms");
    p.erLevelDb = j.at ("er_level_db");
    p.erDecayMs = j.at ("er_decay_ms");
    p.roomVolumeM3 = j.at ("room_volume_m3");
    p.erDamping = j.at ("er_damping");
    p.edgeHz = edgeHz;
    return p;
}

nlohmann::json paramsToJson (const fdnb::Params& p)
{
    return { { "in_gains", values (p.inGains) }, { "out_gains", values (p.outGains) }, { "rt60", values (p.rt60) },
             { "tone_db", values (p.toneDb) }, { "diffusion", values (p.diffusion) },
             { "direct_eq_db", values (p.directEqDb) }, { "eq3_db", values (p.eq3Db) }, { "direct", p.direct },
             { "size", p.size }, { "predelay", p.predelay }, { "direct_damping", p.directDamping },
             { "er_onset_ms", p.erOnsetMs }, { "er_level_db", p.erLevelDb }, { "er_decay_ms", p.erDecayMs },
             { "room_volume_m3", p.roomVolumeM3 }, { "er_damping", p.erDamping } };
}

std::vector<float> envelopeDb (const std::vector<double>& x)
{
    const auto frame = static_cast<std::size_t> (0.01 * fdnb::kFs);
    std::vector<double> rms;
    auto peak = 1e-30;
    for (std::size_t i = 0; i + frame <= x.size(); i += frame)
    {
        auto e = 0.0;
        for (auto j = i; j < i + frame; ++j)
            e += x[j] * x[j];
        rms.push_back (std::sqrt (e / static_cast<double> (frame)));
        peak = std::max (peak, rms.back());
    }
    std::vector<float> out;
    for (const auto v : rms)
        out.push_back (static_cast<float> (20.0 * std::log10 (v / peak + 1e-12)));
    return out;
}

juce::StringArray exampleNames()
{
    juce::StringArray names;
    for (int i = 0; i < RoomMatchExamples::namedResourceListSize; ++i)
        if (const auto j = exampleJson (i); j && j->contains ("name"))
            names.add (text (*j, "name"));
    return names;
}

std::optional<Match> loadExample (const juce::String& name)
{
    for (int i = 0; i < RoomMatchExamples::namedResourceListSize; ++i)
    {
        const auto j = exampleJson (i);
        if (! j || ! j->contains ("name") || text (*j, "name") != name)
            continue;
        try
        {
            Match m;
            m.name = name;
            m.fileName = text (*j, "file");
            m.credit = text (*j, "credit");
            m.impulseResponse = j->at ("source") == "impulse_response";
            const double edge = j->at ("edge_hz");
            m.network = paramsFromJson (j->at ("network"), edge);
            if (j->contains ("fine_tuned"))
                m.fineTuned = paramsFromJson (j->at ("fine_tuned"), edge);

            int size = 0;
            const auto* raw = resource (text (j->at ("reference"), "file"), size);
            if (raw == nullptr)
                return std::nullopt;
            auto reference = std::make_shared<std::vector<double>> (static_cast<std::size_t> (size) / sizeof (float));
            for (std::size_t k = 0; k < reference->size(); ++k)
            {
                float v;     // little-endian float32; copied, since the embedded bytes need not be aligned
                std::memcpy (&v, raw + k * sizeof (float), sizeof (float));
                (*reference)[k] = v;
            }
            m.cardEnvelopeDb = envelopeDb (*reference);
            m.cardSeconds = static_cast<float> (static_cast<double> (reference->size()) / fdnb::kFs);
            m.audio = std::make_shared<const std::vector<float>> (reference->begin(), reference->end());
            m.fileDetails = "48 kHz, mono, " + juce::String (m.cardSeconds, 1) + " s from its onset (built in)";
            m.reference = std::move (reference);
            return m;
        }
        catch (const std::exception&)     // a malformed example: none rather than a crash
        {
            return std::nullopt;
        }
    }
    return std::nullopt;
}
} // namespace roommatch::plugin
