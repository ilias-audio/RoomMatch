// Renders the interface to PNG without a display:  ui_snapshot <out.png> [scale]
// The data are real: the measured OK5 Mermaid meeting room (the model bundle's golden input) against the
// network's match of it, rendered by the engine.
#include <algorithm>
#include <cmath>
#include <fstream>

#include <juce_gui_basics/juce_gui_basics.h>
#include <nlohmann/json.hpp>

#include "MainView.hpp"
#include "GraphData.hpp"
#include "engines/fdn_b/Render.hpp"

namespace
{
using roommatch::fdnb::Params;

template <std::size_t N>
void fill (std::array<double, N>& dst, const nlohmann::json& src)
{
    for (std::size_t i = 0; i < N; ++i)
        dst[i] = src.at (i).get<double>();
}

Params loadParams (const std::string& caseJson)
{
    nlohmann::json c;
    std::ifstream (caseJson) >> c;
    const auto& j = c.at ("params");
    Params p;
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
    p.edgeHz = c.at ("edge_hz");
    return p;
}

std::vector<double> loadFloats (const std::string& file)
{
    std::ifstream in (file, std::ios::binary);
    std::vector<double> out;
    float v;
    while (in.read (reinterpret_cast<char*> (&v), sizeof v))
        out.push_back (v);
    return out;
}

/** Position of a value on a log-scaled control between lo and hi. */
float logPos (double v, double lo, double hi) { return static_cast<float> (std::log (v / lo) / std::log (hi / lo)); }
} // namespace

int main (int argc, char** argv)
{
    if (argc < 2)
    {
        std::fprintf (stderr, "usage: ui_snapshot <out.png> [scale]\n");
        return 1;
    }
    const auto scale = argc > 2 ? std::atof (argv[2]) : 2.0;
    juce::ScopedJuceInitialiser_GUI juce;

    const std::string root = RM_SOURCE_DIR;
    const auto params = loadParams (root + "/tests/golden/engine/net_ir_r05/case.json");
    auto reference = loadFloats (root + "/models/roomnet-2026-10/golden/ir_r05.f32");
    double energy = 0.0;
    for (const auto v : reference)
        energy += v * v;
    for (auto& v : reference)
        v /= std::sqrt (energy);     // unit energy, as the plugin keeps its references
    nlohmann::json manifest;
    std::ifstream (root + "/models/roomnet-2026-10/manifest.json") >> manifest;
    const double isoScale = manifest.at ("calibration").at ("iso_scale");
    const auto match = roommatch::fdnb::renderImpulse (params, {}, static_cast<int> (reference.size()), false);

    roommatch::ui::ViewModel model;
    model.fileName = "Mermaid meeting room.wav";
    model.source = roommatch::ui::ViewModel::Source::impulseResponse;
    model.transport.monitor = roommatch::ui::ViewModel::Monitor::match;
    model.transport.sourceName = "Drums";
    model.cardNote = "Network only: matched in 9 ms";
    model.fineTuneOn = false;
    model.cardInfo = "48 kHz   4.0 s   mono   full bandwidth";
    double longest = 0.0;
    for (std::size_t k = 0; k < 9; ++k)
    {
        model.decayKnob[k] = model.decayKnobAtMatch[k] = static_cast<float> (params.rt60[k]);
        longest = std::max (longest, params.rt60[k]);
    }
    model.displaySeconds = static_cast<float> (std::clamp (1.25 * longest + 0.2, 1.0, 8.0));
    roommatch::ui::fillGraphs (model, roommatch::ui::analyseReference (reference, isoScale).get(), match, isoScale);
    model.statusLeft = juce::String::fromUTF8 ("Network: CPU, 9 ms   \xc2\xb7   Fine-tune off   \xc2\xb7   Room network, October 2026 (non-commercial)");
    model.statusRight = juce::String::fromUTF8 ("Host 48 kHz   \xc2\xb7   reverb 48 kHz   \xc2\xb7   latency 0 ms   \xc2\xb7   audio load 2 %");

    roommatch::ui::MainView view;
    view.setModel (model);
    view.setBounds (0, 0, roommatch::ui::MainView::defaultWidth, roommatch::ui::MainView::defaultHeight);

    auto& k = view.knobs();
    const auto mid = 0.5 * (params.rt60[3] + params.rt60[4]);
    k.setKnob ("predelay", 0.0f, "0 ms", 0.0f);
    k.setKnob ("decay", 0.5f, juce::String (mid, 2) + " s", 0.5f);
    k.setKnob ("bassDecay", 0.5f, juce::String::fromUTF8 ("\xc3\x97") + "1.00", 0.5f);
    k.setKnob ("trebleDecay", logPos (1.0, 0.25, 2.0), juce::String::fromUTF8 ("\xc3\x97") + "1.00", logPos (1.0, 0.25, 2.0));
    k.setKnob ("size", 0.5f, "100 %", 0.5f);
    k.setKnob ("diffusion", 0.5f, "0 %", 0.5f);
    k.setKnob ("width", 0.0f, "0 %");
    k.setKnob ("direct", 30.0f / 42.0f, "0.0 dB", 30.0f / 42.0f);
    k.setKnob ("early", 30.0f / 42.0f, "0.0 dB", 30.0f / 42.0f);
    k.setKnob ("late", 30.0f / 42.0f, "0.0 dB", 30.0f / 42.0f);
    k.setKnob ("low", 0.5f, "0.0 dB", 0.5f);
    k.setKnob ("high", 0.5f, "0.0 dB", 0.5f);
    k.setKnob ("lowCut", 0.0f, "Off");
    k.setKnob ("highCut", 1.0f, "Off", -1.0f, 1.0f);
    k.setKnob ("mix", 1.0f, "100 %");
    k.setKnob ("output", 24.0f / 36.0f, "0.0 dB");

    const auto image = view.createComponentSnapshot (view.getLocalBounds(), true, static_cast<float> (scale));
    juce::File out (juce::File::getCurrentWorkingDirectory().getChildFile (argv[1]));
    out.deleteFile();
    juce::FileOutputStream stream (out);
    juce::PNGImageFormat png;
    if (! stream.openedOk() || ! png.writeImageToStream (image, stream))
    {
        std::fprintf (stderr, "could not write %s\n", out.getFullPathName().toRawUTF8());
        return 1;
    }
    std::printf ("wrote %s (%d x %d)\n", out.getFullPathName().toRawUTF8(), image.getWidth(), image.getHeight());
    return 0;
}
