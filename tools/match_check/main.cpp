// match_check [--examples <dir>] <file>...
// Matches each file as the plugin does when the Match as switch agrees with the detector, and prints one line per
// file. With --examples, each impulse response's match is also written as <dir>/<stem>.json and <stem>.f32, in the
// layout of assets/examples (name, file and credit are left for the caller to set).
#include <cstdio>
#include <fstream>

#include <juce_audio_utils/juce_audio_utils.h>

#include "Match.h"
#include "Matcher.h"

using roommatch::conditioning::Kind;

namespace
{
const char* kindName (Kind k)
{
    return k == Kind::impulseResponse ? "impulse response" : k == Kind::recording ? "reverberant speech" : "silent";
}

double mid (const roommatch::fdnb::Params& p) { return 0.5 * (p.rt60[3] + p.rt60[4]); }   // 500 Hz and 1 kHz
} // namespace

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI juce;
    juce::File examples;
    int first = 1;
    if (argc > 2 && juce::String (argv[1]) == "--examples")
    {
        examples = juce::File::getCurrentWorkingDirectory().getChildFile (argv[2]);
        examples.createDirectory();
        first = 3;
    }
    if (first >= argc)
    {
        std::fprintf (stderr, "usage: match_check [--examples <dir>] <file>...\n");
        return 2;
    }

    roommatch::plugin::Matcher matcher ([] (const roommatch::plugin::Matcher::Outcome&) {});
    int failures = 0;
    for (int i = first; i < argc; ++i)
    {
        const auto file = juce::File::getCurrentWorkingDirectory().getChildFile (argv[i]);
        const auto o = matcher.matchNow (file);
        if (! o.match)
        {
            std::printf ("%-44s FAILED (%s): %s\n", file.getFileName().toRawUTF8(), kindName (o.guess), o.error.toRawUTF8());
            ++failures;
            continue;
        }
        const auto& m = *o.match;
        std::printf ("%-44s %-18s network %.2f s", file.getFileName().toRawUTF8(), kindName (o.guess), mid (m.network));
        if (m.fineTuned)
            std::printf ("  fine-tuned %.2f s", mid (*m.fineTuned));
        if (! m.impulseResponse)
            std::printf ("  %d window%s", static_cast<int> (m.cardWindowsSec.size()), m.cardWindowsSec.size() == 1 ? "" : "s");
        std::printf ("  (%.0f ms)\n", m.networkMs + m.fineTuneMs);
        for (const auto& n : m.notices)
            std::printf ("%-44s   notice: %s\n", "", n.toRawUTF8());

        if (examples != juce::File() && m.impulseResponse && m.reference != nullptr)
        {
            const auto stem = file.getFileNameWithoutExtension();
            std::vector<float> f32 (m.reference->begin(), m.reference->end());
            examples.getChildFile (stem + ".f32").replaceWithData (f32.data(), f32.size() * sizeof (float));
            nlohmann::json j { { "schema", 1 },
                               { "name", stem.toStdString() },
                               { "file", file.getFileName().toStdString() },
                               { "source", "impulse_response" },
                               { "credit", "" },
                               { "engine", { { "id", "fdn-b" }, { "major", 1 } } },
                               { "edge_hz", m.network.edgeHz },
                               { "reference", { { "file", (stem + ".f32").toStdString() }, { "fs", 48000 },
                                                { "about", "onset-cropped 4 s, unit energy" } } },
                               { "network", roommatch::plugin::paramsToJson (m.network) } };
            if (m.fineTuned)
                j["fine_tuned"] = roommatch::plugin::paramsToJson (*m.fineTuned);
            for (const auto& n : m.notices)
                j["notices"].push_back (n.toStdString());
            std::ofstream (examples.getChildFile (stem + ".json").getFullPathName().toStdString()) << j.dump (1);
        }
    }
    return failures == 0 ? 0 : 1;
}
