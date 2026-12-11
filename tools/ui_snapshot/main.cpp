// Renders the interface to PNG without a display:  ui_snapshot <out-dir> [scale]
// Writes every page (Match, Tune, Engine), the Learn panel, an edited state and two window sizes. The data are
// real: the measured OK5 Mermaid meeting room (the model bundle's golden input) against the network's match of it,
// rendered by the engine; the controls are set in code.
#include <algorithm>
#include <cmath>
#include <fstream>

#include <juce_gui_basics/juce_gui_basics.h>
#include <nlohmann/json.hpp>

#include "MainView.hpp"
#include "GraphData.hpp"
#include "engines/fdn_b/Controls.hpp"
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

bool writePng (const juce::Image& image, const juce::File& out)
{
    out.deleteFile();
    juce::FileOutputStream stream (out);
    juce::PNGImageFormat png;
    if (! stream.openedOk() || ! png.writeImageToStream (image, stream))
    {
        std::fprintf (stderr, "could not write %s\n", out.getFullPathName().toRawUTF8());
        return false;
    }
    std::printf ("wrote %s (%d x %d)\n", out.getFullPathName().toRawUTF8(), image.getWidth(), image.getHeight());
    return true;
}
} // namespace

int main (int argc, char** argv)
{
    if (argc < 2)
    {
        std::fprintf (stderr, "usage: ui_snapshot <out-dir> [scale]\n");
        return 1;
    }
    const auto scale = argc > 2 ? std::atof (argv[2]) : 1.0;
    juce::ScopedJuceInitialiser_GUI juce;
    const auto dir = juce::File::getCurrentWorkingDirectory().getChildFile (argv[1]);
    dir.createDirectory();

    const std::string root = RM_SOURCE_DIR;
    const auto base = loadParams (root + "/tests/golden/engine/net_ir_r05/case.json");
    auto reference = loadFloats (root + "/models/roomnet-2026-10/golden/ir_r05.f32");
    double energy = 0.0;
    for (const auto v : reference)
        energy += v * v;
    for (auto& v : reference)
        v /= std::sqrt (energy);     // unit energy, as the plugin keeps its references
    nlohmann::json manifest;
    std::ifstream (root + "/models/roomnet-2026-10/manifest.json") >> manifest;
    const double isoScale = manifest.at ("calibration").at ("iso_scale");
    const auto analysed = roommatch::ui::analyseReference (reference, isoScale);

    using roommatch::ui::ViewModel;
    // The view model as the plugin would fill it for these controls.
    const auto modelFor = [&] (const roommatch::fdnb::Controls& c) {
        const auto params = roommatch::fdnb::applyControls (base, c);
        ViewModel model;
        model.fileName = "Mermaid meeting room.wav";
        model.source = ViewModel::Source::impulseResponse;
        model.monitor = ViewModel::Monitor::match;
        model.audition = ViewModel::Audition::voice;
        model.referencePlayable = true;
        model.voiceName = "Voice";
        model.cardNote = "Network only: matched in 9 ms";
        model.fineTuneOn = false;
        model.fineTuneAvailable = true;
        model.cardInfo = "48 kHz   4.0 s   mono   full bandwidth";
        model.cardEnvelopeDb.clear();
        model.examples = { "Meeting room", "Lecture hall", "Stairwell" };
        model.exampleIndex = -1;
        model.inputPeakDb = -14.0f;
        model.outputPeakDb = -9.0f;
        double longest = 0.0;
        for (std::size_t k = 0; k < 9; ++k)
        {
            model.decayKnob[k] = static_cast<float> (params.rt60[k]);
            model.decayKnobAtMatch[k] = static_cast<float> (base.rt60[k]);
            longest = std::max (longest, params.rt60[k]);
        }
        model.displaySeconds = static_cast<float> (std::clamp (1.25 * longest + 0.2, 1.0, 4.0));
        roommatch::fdnb::PartEnergies parts;
        roommatch::ui::fillGraphs (model, analysed.get(),
                                   roommatch::fdnb::renderImpulse (params, {}, static_cast<int> (reference.size()), false, &parts),
                                   isoScale, params);
        model.partLevels = { parts.direct, parts.early, parts.late, params.direct, params.erLevelDb, 0.0 };
        for (const auto g : params.outGains)
            model.partLevels.lateGainSq += g * g;
        roommatch::ui::fillEngine (model, params, base, c.predelayMs);
        roommatch::ui::fillParams (model, c, params, base);
        const auto choice = [&] (const char* id, const char* name, int index, int count, const juce::String& text) {
            auto& p = model.params[id];
            p.name = name;
            p.value = static_cast<float> (index);
            p.lo = 0.0f;
            p.hi = static_cast<float> (count - 1);
            p.text = text;
        };
        choice ("directMode", "Direct mode", 0, 2, "Matched");
        choice ("monitor", "Monitor", 1, 3, "Match");
        choice ("audition", "Audition", 1, 4, "Voice");
        model.statusLeft = juce::String::fromUTF8 ("RoomMatch 1.0.0   \xc2\xb7   Room network, October 2026 (non-commercial)");
        model.statusRight = juce::String::fromUTF8 ("Host 48 kHz   \xc2\xb7   graphs 120 ms");
        return model;
    };

    struct Shot
    {
        const char* name;
        roommatch::ui::Page page;
        bool learn;
        int step;
        int width, height;
        bool edited;
        roommatch::ui::TuneView view = roommatch::ui::TuneView::spectrum;
    };
    const Shot shots[] {
        { "01_match", roommatch::ui::Page::match, false, 0, 1280, 800, false },
        { "02_match_edited", roommatch::ui::Page::match, false, 0, 1280, 800, true },
        { "03_engine", roommatch::ui::Page::engine, false, 0, 1280, 800, false },
        { "04_engine_edited", roommatch::ui::Page::engine, false, 0, 1280, 800, true },
        { "05_tune", roommatch::ui::Page::tune, false, 0, 1280, 800, false },
        { "05b_tune_edited", roommatch::ui::Page::tune, false, 0, 1280, 800, true },
        { "06_learn_step1", roommatch::ui::Page::match, true, 0, 1280, 800, false },
        { "07_learn_step4", roommatch::ui::Page::engine, true, 3, 1280, 800, false },
        { "08_match_small_1000x660", roommatch::ui::Page::match, false, 0, 1000, 660, false },
        { "09_engine_wide_1680x900", roommatch::ui::Page::engine, false, 0, 1680, 900, false },
        { "10_match_tall_1100x900", roommatch::ui::Page::match, false, 0, 1100, 900, false },
        { "11_tune_small_960x620", roommatch::ui::Page::tune, false, 0, 960, 620, false },
        { "12_tune_decay_per_band", roommatch::ui::Page::tune, false, 0, 1280, 800, false, roommatch::ui::TuneView::bands },
        { "12b_tune_decay_per_band_edited", roommatch::ui::Page::tune, false, 0, 1280, 800, true, roommatch::ui::TuneView::bands },
        { "13_tune_relief", roommatch::ui::Page::tune, false, 0, 1280, 800, false, roommatch::ui::TuneView::relief },
        { "14_tune_decay_per_band_960x620", roommatch::ui::Page::tune, false, 0, 960, 620, false, roommatch::ui::TuneView::bands },
    };

    roommatch::fdnb::Controls edited;
    edited.bandDecay[0] = 0.6;
    edited.bandDecay[6] = 1.8;
    edited.bandDecay[7] = 2.2;
    edited.lineDelay[2] = 2.5;
    edited.lineDelay[6] = 0.5;
    edited.angleDeg[1] = 30.0;
    edited.bandToneDb[7] = -6.0;
    edited.lineOutDb[4] = -9.0;
    edited.earlyLength = 2.0;

    // Every control's reading and tooltip, edited state, for proofreading what the interface says.
    {
        juce::String tips;
        for (const auto& [id, p] : modelFor (edited).params)
            tips << id << " = " << p.text << (p.active ? "" : "   (dimmed)") << "\n    " << p.tooltip << "\n\n";
        if (! dir.getChildFile ("tooltips.txt").replaceWithText (tips))
            return 1;
    }

    for (const auto& shot : shots)
    {
        roommatch::ui::MainView view;
        view.setBounds (0, 0, shot.width, shot.height);
        view.setModel (modelFor (shot.edited ? edited : roommatch::fdnb::Controls {}));
        view.setPage (shot.page);
        view.setTuneView (shot.view);
        view.setLearnOpen (shot.learn);
        view.learn().setStep (shot.step);
        const auto image = view.createComponentSnapshot (view.getLocalBounds(), true, static_cast<float> (scale));
        if (! writePng (image, dir.getChildFile (juce::String (shot.name) + ".png")))
            return 1;
    }
    return 0;
}
