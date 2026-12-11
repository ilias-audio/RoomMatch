// Runs the plugin's processor and editor without a host or a display:  plugin_snapshot <out-dir> [scale]
// Checks the audio (at the match, the plugin's output is the reverb's impulse response; Monitor Reference plays the
// measured impulse response and Dry the input; From input with Mix at 0 is the dry signal; edited delay lines,
// decay bands, mixing angles and tone give the offline render of the edited set, and a live drag stays finite; the
// built-in audition sources play), the match coming back bit for bit after a host-style reset, the saved state's
// round trip, dropped files and Listen (the live input matched as it plays); then times a graph update and writes
// PNGs of every page of the editor. Exit code 1 if a check fails.
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <tuple>

#include "Parameters.h"
#include "PluginEditor.h"
#include "PluginProcessor.h"
#include "GraphData.hpp"
#include "GraphWorker.h"
#include "dsp/Fft.hpp"
#include "engines/fdn_b/Render.hpp"

namespace
{
namespace param = roommatch::plugin::param;

int failures = 0;

void check (bool ok, const char* what)
{
    std::printf ("%s %s\n", ok ? "ok  " : "FAIL", what);
    failures += ok ? 0 : 1;
}

void set (RoomMatchProcessor& p, const char* id, float value)
{
    auto* parameter = p.parameters().getParameter (id);
    parameter->setValueNotifyingHost (parameter->convertTo0to1 (value));
}

void resetAll (RoomMatchProcessor& p)
{
    for (auto* parameter : p.getParameters())
        parameter->setValueNotifyingHost (parameter->getDefaultValue());
}

std::vector<float> readFloats (const juce::File& f)
{
    juce::MemoryBlock data;
    f.loadFileAsData (data);
    std::vector<float> x (data.getSize() / sizeof (float));
    std::memcpy (x.data(), data.getData(), x.size() * sizeof (float));
    return x;
}

bool writeWav (const juce::File& f, const std::vector<float>& x)
{
    f.deleteFile();
    std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (f);
    const auto options = juce::AudioFormatWriterOptions {}.withSampleRate (48000.0).withNumChannels (1).withBitsPerSample (32)
                             .withSampleFormat (juce::AudioFormatWriterOptions::SampleFormat::floatingPoint);
    const auto writer = juce::WavAudioFormat().createWriterFor (stream, options);
    const float* channels[] { x.data() };
    return writer != nullptr && writer->writeFromFloatArrays (channels, 1, static_cast<int> (x.size()));
}

/** Runs `n` samples of `input` (silence past its end) through the plugin in blocks of 256, both channels fed the
    same signal; returns the left output. */
std::vector<double> run (RoomMatchProcessor& p, const std::vector<float>& input, std::size_t n)
{
    juce::MidiBuffer midi;
    juce::AudioBuffer<float> buffer (2, 256);
    std::vector<double> got (n);
    for (std::size_t start = 0; start < n; start += 256)
    {
        buffer.clear();
        for (std::size_t i = 0; i < 256 && start + i < input.size(); ++i)
            for (int ch = 0; ch < 2; ++ch)
                buffer.setSample (ch, static_cast<int> (i), input[start + i]);
        p.processBlock (buffer, midi);
        for (std::size_t i = 0; i < 256 && start + i < n; ++i)
            got[start + i] = buffer.getSample (0, static_cast<int> (i));
    }
    return got;
}

std::vector<double> impulseThrough (RoomMatchProcessor& p, std::size_t n)
{
    return run (p, { 1.0f }, n);
}

double relL2 (const std::vector<double>& got, const std::vector<double>& want)
{
    double num = 0.0, den = 0.0;
    for (std::size_t i = 0; i < std::min (got.size(), want.size()); ++i)
    {
        num += (got[i] - want[i]) * (got[i] - want[i]);
        den += want[i] * want[i];
    }
    return std::sqrt (num / std::max (den, 1e-300));
}

/** The plugin's reverb for a knob set, offline: the render with the real-time output FIR (the engine's P1). */
std::vector<double> offlineReverb (const roommatch::fdnb::Params& params, std::size_t n)
{
    auto flat = params;
    flat.eq3Db = {};
    flat.edgeHz = 23000.0;
    auto want = roommatch::dsp::convolve (roommatch::fdnb::renderImpulse (flat, {}, static_cast<int> (n), false),
                                          roommatch::fdnb::realtimeOutputFir (params));
    want.resize (n);
    return want;
}

double peak (const std::vector<double>& x)
{
    auto m = 0.0;
    for (const auto v : x)
        m = std::max (m, std::abs (v));
    return m;
}

nlohmann::json loadJson (const juce::File& f)
{
    return nlohmann::json::parse (f.loadFileAsString().toStdString());
}

double worstRel (const std::array<double, roommatch::fdnb::kBands>& a, const std::array<double, roommatch::fdnb::kBands>& b)
{
    auto w = 0.0;
    for (std::size_t k = 0; k < a.size(); ++k)
        w = std::max (w, std::abs (a[k] / b[k] - 1.0));
    return w;
}

bool writePng (const juce::Image& image, const juce::File& file)
{
    file.deleteFile();
    juce::FileOutputStream stream (file);
    juce::PNGImageFormat png;
    return stream.openedOk() && png.writeImageToStream (image, stream);
}
} // namespace

int main (int argc, char** argv)
{
    if (argc < 2)
    {
        std::fprintf (stderr, "usage: plugin_snapshot <out-dir> [scale]\n");
        return 2;
    }
    const auto scale = static_cast<float> (argc > 2 ? std::atof (argv[2]) : 1.0);
    juce::ScopedJuceInitialiser_GUI juce;
    const auto out = juce::File::getCurrentWorkingDirectory().getChildFile (argv[1]);
    out.createDirectory();

    RoomMatchProcessor processor;
    check (processor.match().reference != nullptr && processor.match().fineTuned.has_value(),
           "the built-in example loads, with its fine-tuned set");

    processor.setPlayConfigDetails (2, 2, 48000.0, 256);
    processor.prepareToPlay (48000.0, 256);
    juce::MidiBuffer midi;
    const auto n = static_cast<std::size_t> (roommatch::fdnb::kIrLength);
    {
        // An impulse through the plugin, against the offline render with the real-time output FIR (the engine's P1).
        const auto err = relL2 (impulseThrough (processor, n), offlineReverb (processor.activeBase(), n));
        std::printf ("     plugin output vs the offline render: rel L2 %.2e\n", err);
        check (err <= 1e-5, "at the match, the plugin's output is the reverb's impulse response");
    }
    {
        // Monitor Reference: the input convolved with the measured impulse response; Dry: the input as it is. The
        // switches cross-fade over 20 ms, so each is checked after 0.1 s of silence.
        set (processor, param::monitor, 0.0f);
        run (processor, {}, 4800);
        const auto& reference = *processor.match().reference;
        const auto want = std::vector<double> (reference.begin(), reference.begin() + static_cast<long> (std::min (n, reference.size())));
        const auto heard = impulseThrough (processor, want.size());
        const auto err = relL2 (heard, want);
        std::printf ("     Monitor Reference vs the measured impulse response: rel L2 %.2e\n", err);
        if (err > 1e-5)
        {
            const auto at = [] (const std::vector<double>& x) {
                return std::distance (x.begin(), std::max_element (x.begin(), x.end(), [] (double a, double b) { return std::abs (a) < std::abs (b); }));
            };
            double eh = 0.0, ew = 0.0;
            for (std::size_t i = 0; i < want.size(); ++i)
            {
                eh += heard[i] * heard[i];
                ew += want[i] * want[i];
            }
            std::printf ("     heard vs measured: peak at sample %ld vs %ld; energy %.4g vs %.4g; first samples %.4g %.4g %.4g vs %.4g %.4g %.4g\n",
                         static_cast<long> (at (heard)), static_cast<long> (at (want)), eh, ew, heard[0], heard[1], heard[2], want[0], want[1], want[2]);
        }
        check (err <= 1e-5, "Monitor Reference plays the measured impulse response");

        set (processor, param::monitor, 2.0f);
        run (processor, {}, 4800);
        const auto dry = impulseThrough (processor, 4800);
        check (juce::exactlyEqual (dry[0], 1.0) && juce::exactlyEqual (peak (std::vector<double> (dry.begin() + 1, dry.end())), 0.0),
               "Monitor Dry plays the input as it is");
        set (processor, param::monitor, 1.0f);
        run (processor, {}, 4800);
    }
    {
        // From input with Mix at 0: once the 20 ms glides settle, exactly the dry signal.
        set (processor, param::directMode, 1.0f);
        set (processor, param::mix, 0.0f);
        processor.updateEngine();   // the timer's job in a host
        juce::AudioBuffer<float> buffer (2, 256), dry (2, 256);
        auto worst = 0.0f;
        for (int block = 0; block < 40; ++block)
        {
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < 256; ++i)
                    dry.setSample (ch, i, std::sin (0.01f * static_cast<float> ((block * 256 + i) * (ch + 1))));
            buffer.makeCopyOf (dry);
            processor.processBlock (buffer, midi);
            if (block >= 20)
                for (int ch = 0; ch < 2; ++ch)
                    for (int i = 0; i < 256; ++i)
                        worst = std::max (worst, std::abs (buffer.getSample (ch, i) - dry.getSample (ch, i)));
        }
        check (juce::exactlyEqual (worst, 0.0f), "Direct mode From input with Mix at 0 gives the dry signal");
        resetAll (processor);
        processor.updateEngine();
    }

    {
        // The engine's own parameters: a longer delay line, a longer 2 kHz band, a wider mixing angle, a darker
        // 4 kHz octave, a quieter line output. After a host-style reset (prepareToPlay, no glide) the plugin plays
        // the offline render of the edited set.
        set (processor, "lineDelay3", 2.0f);
        set (processor, "decayBand5", 1.5f);
        set (processor, "angle1", 15.0f);
        set (processor, "toneBand6", -6.0f);
        set (processor, "lineOut4", -9.0f);
        set (processor, "earlyLength", 2.0f);
        processor.prepareToPlay (48000.0, 256);
        const auto edited = roommatch::fdnb::applyControls (processor.activeBase(), roommatch::plugin::readControls (processor.parameters()));
        const auto err = relL2 (impulseThrough (processor, n), offlineReverb (edited, n));
        std::printf ("     edited engine parameters, plugin vs offline render: rel L2 %.2e\n", err);
        check (err <= 1e-5, "edited delay lines, bands, angles, tone and early reflections play as the offline render");

        // A live drag: delay line 4 swept from x0.5 to x3 over one second while noise plays, 60 updates a second.
        juce::Random random (7);
        juce::AudioBuffer<float> buffer (2, 256);
        auto worst = 0.0f;
        auto finite = true;
        for (int block = 0; block < 400; ++block)
        {
            if (block % 3 == 0 && block < 190)
            {
                set (processor, "lineDelay3", 0.5f + 2.5f * static_cast<float> (block) / 190.0f);
                processor.updateEngine();
            }
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < 256; ++i)
                    buffer.setSample (ch, i, 0.1f * (random.nextFloat() * 2.0f - 1.0f));
            processor.processBlock (buffer, midi);
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < 256; ++i)
                {
                    finite = finite && std::isfinite (buffer.getSample (ch, i));
                    worst = std::max (worst, std::abs (buffer.getSample (ch, i)));
                }
        }
        std::printf ("     delay line dragged while noise plays: peak %.2f\n", static_cast<double> (worst));
        check (finite && worst < 4.0f, "dragging a delay line while audio plays stays finite and bounded");
        resetAll (processor);
        processor.prepareToPlay (48000.0, 256);
    }
    {
        // Audition: the built-in sources play with no input (Dry shows the source itself).
        set (processor, param::monitor, 2.0f);
        set (processor, param::audition, 1.0f);
        run (processor, {}, 4800);
        const auto voice = peak (run (processor, {}, 96000));
        set (processor, param::audition, 3.0f);
        run (processor, {}, 4800);
        const auto clicks = run (processor, {}, 4 * 48000 + 10);
        const auto count = std::count_if (clicks.begin(), clicks.end(), [] (double v) { return ! juce::exactlyEqual (v, 0.0); });
        set (processor, param::monitor, 1.0f);
        set (processor, param::audition, 2.0f);
        run (processor, {}, 4800);
        const auto drums = peak (run (processor, {}, 96000));
        std::printf ("     audition peaks: voice %.2f, drums through the reverb %.2f; %d clicks in 4 s\n", voice, drums,
                     static_cast<int> (count));
        check (voice > 0.3 && voice < 1.0, "Audition Voice plays the built-in voice");
        check (count == 2, "Audition Clicks plays a click every 2 s");
        check (drums > 0.05, "Audition Drums plays through the reverb");
        resetAll (processor);
        processor.prepareToPlay (48000.0, 256);
    }

    // A host resets through the 0..1 scale; the controls must still leave the match bit for bit.
    set (processor, param::decay, 2.0f);
    set (processor, param::direct, -6.0f);
    resetAll (processor);
    const auto effective = roommatch::fdnb::applyControls (processor.activeBase(), roommatch::plugin::readControls (processor.parameters()));
    check (std::memcmp (&effective, &processor.activeBase(), sizeof effective) == 0,
           "every control at its default gives the match bit for bit (after the host's 0..1 round trip)");

    // Where a graph update's time goes (the plan's budget for the measured layer is 150 ms).
    {
        const auto& reference = *processor.match().reference;
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        const auto loop = roommatch::fdnb::loopImpulse (processor.activeBase(), {}, static_cast<int> (reference.size()));
        const auto t1 = juce::Time::getMillisecondCounterHiRes();
        const auto ir = roommatch::fdnb::renderImpulse (processor.activeBase(), {}, static_cast<int> (reference.size()), false);
        const auto t2 = juce::Time::getMillisecondCounterHiRes();
        const auto analysed = roommatch::ui::analyseReference (reference, roommatch::plugin::GraphWorker::kIsoScale);
        const auto t3 = juce::Time::getMillisecondCounterHiRes();
        roommatch::ui::ViewModel graphs;
        roommatch::ui::fillGraphs (graphs, analysed.get(), ir, roommatch::plugin::GraphWorker::kIsoScale, processor.activeBase());
        const auto t4 = juce::Time::getMillisecondCounterHiRes();
        std::printf ("     %.1f s render: loop %.0f ms, whole render %.0f ms; reference analysis %.0f ms (once per match), "
                     "the render's graphs %.0f ms\n",
                     static_cast<double> (loop.size()) / roommatch::fdnb::kFs, t1 - t0, t2 - t1, t3 - t2, t4 - t3);
    }

    {
        std::unique_ptr<juce::AudioProcessorEditor> base (processor.createEditorAndMakeActive());
        auto* editor = dynamic_cast<RoomMatchEditor*> (base.get());
        check (editor != nullptr, "the editor opens");
        if (editor == nullptr)
            return 1;

        const auto shoot = [&] (const char* name) {
            const auto start = juce::Time::getMillisecondCounterHiRes();
            editor->updateNow();
            const auto ms = juce::Time::getMillisecondCounterHiRes() - start;
            const auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, scale);
            const auto file = out.getChildFile (name);
            check (writePng (image, file), file.getFileName().toRawUTF8());
            std::printf ("     knobs + graphs %.0f ms, %d x %d\n", ms, image.getWidth(), image.getHeight());
        };

        using roommatch::ui::Page;
        using roommatch::ui::TuneView;
        auto& view = editor->mainView();
        shoot ("01_room_fine_tuned.png");
        processor.setFineTune (false);
        shoot ("02_room_network_only.png");
        processor.setFineTune (true);
        set (processor, "decayBand0", 1.8f);
        set (processor, "decayBand7", 0.5f);
        set (processor, param::size, 1.3f);
        shoot ("03_room_edited.png");
        view.setPage (Page::engine);
        shoot ("04_engine_edited.png");
        resetAll (processor);
        set (processor, "lineDelay2", 2.5f);
        set (processor, "angle0", -30.0f);
        set (processor, "toneBand7", -8.0f);
        shoot ("05_engine_lines.png");
        resetAll (processor);
        view.setPage (Page::tune);
        shoot ("06_tune.png");
        view.setTuneView (TuneView::bands);
        shoot ("06a_tune_decay_per_band.png");
        {
            // The band view's curves are the ones the decay chart's values are read from: each T30 regression gives
            // the value shown, for the reference and the reverb.
            const auto& m = view.getModel();
            bool curves = true, agree = true;
            int t30s = 0;
            for (size_t k = 0; k < m.bandDecay.size(); ++k)
            {
                const auto& b = m.bandDecay[k];
                curves = curves && b.matchDb.size() > 10 && b.referenceDb.size() > 10;
                for (const auto& [isT30, slope, value] : { std::tuple { b.matchIsT30, b.matchSlope, m.decayMeasured[k] },
                                                           std::tuple { b.referenceIsT30, b.referenceSlope, m.decayReference[k] } })
                    if (isT30)
                    {
                        ++t30s;
                        agree = agree && std::abs (-60.0f / slope - value) <= 1e-4f * value;
                    }
            }
            std::printf ("     decay per band: %d of 16 values are T30s\n", t30s);
            check (curves && agree && t30s >= 12, "the decay per band curves carry the decay chart's T30s (reference and reverb)");
        }
        const auto measured250 = view.getModel().decayMeasured[2];
        view.setTuneView (TuneView::relief);
        shoot ("06c_tune_relief.png");
        view.setTuneView (TuneView::spectrum);
        set (processor, "toneBand1", 4.0f);
        set (processor, "toneBand6", -5.0f);
        set (processor, "decayBand2", 1.4f);
        shoot ("06b_tune_edited.png");
        view.setTuneView (TuneView::bands);
        view.selectDecayBand (2);
        shoot ("06d_tune_decay_per_band_edited.png");
        {
            const auto now = view.getModel().decayMeasured[2];
            std::printf ("     250 Hz measured decay: %.3f s at the match, %.3f s with its band x1.4\n",
                         static_cast<double> (measured250), static_cast<double> (now));
            check (now > 1.25f * measured250, "a decay band's edit moves its band's measured curve");
        }
        view.setTuneView (TuneView::spectrum);
        resetAll (processor);
        view.setPage (Page::match);
        view.setLearnOpen (true);
        view.learn().setStep (2);
        shoot ("07_learn.png");
        view.setLearnOpen (false);
        set (processor, param::monitor, 0.0f);
        set (processor, param::audition, 1.0f);
        editor->setSize (1512, 900);
        shoot ("08_room_1512x900_reference_voice.png");
        editor->setSize (960, 620);
        shoot ("09_room_960x620.png");
        editor->setSize (1280, 800);
        resetAll (processor);
        processor.editorBeingDeleted (base.get());   // a host's wrapper does this before deleting the editor
    }

    // The saved state brings back every control and the Fine-tune switch.
    resetAll (processor);
    set (processor, param::late, -4.5f);
    set (processor, param::highCut, 8000.0f);
    set (processor, "lineDelay5", 1.7f);
    set (processor, "toneBand2", 3.0f);
    set (processor, param::audition, 2.0f);
    processor.setFineTune (false);
    juce::MemoryBlock blob;
    processor.getStateInformation (blob);
    RoomMatchProcessor restored;
    restored.setStateInformation (blob.getData(), static_cast<int> (blob.getSize()));
    bool equal = restored.fineTuneSwitch() == processor.fineTuneSwitch() && restored.match().name == processor.match().name;
    for (auto* parameter : processor.getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (parameter))
            equal = equal && juce::exactlyEqual (restored.parameters().getParameter (ranged->getParameterID())->getValue(),
                                                 ranged->getValue());
    check (equal, "the saved state restores every control, the Fine-tune switch and the example");

    // The built-in examples: the plugin opens on the meeting room; every one loads, with its Fine-tune set.
    {
        const auto names = roommatch::plugin::exampleNames();
        bool all = names.size() == 6 && names[0] == "Meeting room" && processor.match().name == "Meeting room";
        for (const auto& name : names)
        {
            const auto m = roommatch::plugin::loadExample (name);
            all = all && m && m->impulseResponse && m->fineTuned && m->reference != nullptr && m->credit.isNotEmpty();
            if (m)
                std::printf ("     example %-18s mid decay: network %.2f s, fine-tuned %.2f s\n", name.toRawUTF8(),
                             0.5 * (m->network.rt60[3] + m->network.rt60[4]),
                             m->fineTuned ? 0.5 * (m->fineTuned->rt60[3] + m->fineTuned->rt60[4]) : 0.0);
        }
        check (all, "six built-in examples, the meeting room first, each with its reference and Fine-tune");
        RoomMatchProcessor cathedral;
        cathedral.setPlayConfigDetails (2, 2, 48000.0, 256);
        cathedral.prepareToPlay (48000.0, 256);
        cathedral.loadExample (names.indexOf ("Cathedral"));
        std::unique_ptr<juce::AudioProcessorEditor> base (cathedral.createEditorAndMakeActive());
        auto* editor = dynamic_cast<RoomMatchEditor*> (base.get());
        editor->updateNow();
        check (writePng (editor->createComponentSnapshot (editor->getLocalBounds(), true, scale), out.getChildFile ("14_example_cathedral.png")),
               "14_example_cathedral.png");
        cathedral.editorBeingDeleted (base.get());
    }

    // Dropping files: an impulse response (the bundle's golden meeting room) and a voice recording (its golden
    // reverberant speech, three 4 s windows back to back) go through the matcher: conditioning, the network, and for
    // the impulse response the Fine-tune.
    {
        const juce::File models (RM_MODELS_DIR);
        const auto golden = models.getChildFile (RM_MODEL_ID).getChildFile ("golden");
        const auto tests = models.getParentDirectory().getChildFile ("tests").getChildFile ("golden");
        const auto irFile = out.getChildFile ("dropped_meeting_room.wav"), voiceFile = out.getChildFile ("dropped_voice.wav");
        check (writeWav (irFile, readFloats (golden.getChildFile ("ir_r05.f32")))
                   && writeWav (voiceFile, readFloats (golden.getChildFile ("voice_p227_r04_k3.f32"))),
               "test files written");

        RoomMatchProcessor dropped;
        dropped.setPlayConfigDetails (2, 2, 48000.0, 256);
        dropped.prepareToPlay (48000.0, 256);
        const auto snap = [&] (const char* name, const std::function<void (roommatch::ui::MainView&)>& setUp = nullptr,
                               const std::function<void (const roommatch::ui::ViewModel&)>& inspect = nullptr) {
            std::unique_ptr<juce::AudioProcessorEditor> base (dropped.createEditorAndMakeActive());
            auto* editor = dynamic_cast<RoomMatchEditor*> (base.get());
            if (setUp != nullptr)
                setUp (editor->mainView());
            editor->updateNow();
            if (inspect != nullptr)
                inspect (editor->mainView().getModel());
            check (writePng (editor->createComponentSnapshot (editor->getLocalBounds(), true, scale), out.getChildFile (name)), name);
            dropped.editorBeingDeleted (base.get());   // a host's wrapper does this before deleting the editor
        };

        const auto irOk = dropped.matchFileNow (irFile);
        if (! irOk)
            std::printf ("     %s\n", dropped.matchStatus().toRawUTF8());
        check (irOk && dropped.match().impulseResponse && dropped.match().fineTuned.has_value(),
               "a dropped impulse response is matched and fine-tuned");
        if (irOk)
        {
            const auto engine = loadJson (tests.getChildFile ("engine/net_ir_r05/case.json"));
            const auto network = roommatch::plugin::paramsFromJson (engine.at ("params"), engine.at ("edge_hz"));
            const auto tuned = loadJson (tests.getChildFile ("finetune/ir_r05/case.json")).at ("passes").back().at ("after");
            const auto fineTuned = roommatch::plugin::paramsFromJson (tuned.at ("params"), tuned.at ("edge_hz"));
            const auto& m = dropped.match();
            const auto netErr = worstRel (m.network.rt60, network.rt60), ftErr = worstRel (m.fineTuned->rt60, fineTuned.rt60);
            std::printf ("     network %.0f ms, fine-tune %.0f ms; decay knobs vs golden: network %.2e, fine-tuned %.2e (rel)\n",
                         m.networkMs, m.fineTuneMs, netErr, ftErr);
            check (netErr <= 1e-3, "the network's knobs for the dropped file are the bundle's golden ones (ONNX Runtime vs PyTorch)");
            check (ftErr <= 0.02, "its Fine-tune lands on the reference's decay (shelf guard on here, off in the reference)");
            snap ("10_dropped_impulse_response.png");

            juce::MemoryBlock session;
            dropped.getStateInformation (session);
            RoomMatchProcessor recalled;
            recalled.setStateInformation (session.getData(), static_cast<int> (session.getSize()));
            check (std::memcmp (&recalled.match().network, &m.network, sizeof (m.network)) == 0
                       && recalled.match().fineTuned.has_value()
                       && std::memcmp (&*recalled.match().fineTuned, &*m.fineTuned, sizeof (m.network)) == 0,
                   "a session recalls the dropped file's knob sets exactly, without the network");
        }

        // The voice dropped while Match as still says impulse response: matched so, and the card asks.
        check (dropped.matchAsImpulseResponse(), "Match as follows the loaded impulse response");
        const auto asIrOk = dropped.matchFileNow (voiceFile);
        if (! asIrOk)
            std::printf ("     %s\n", dropped.matchStatus().toRawUTF8());
        std::printf ("     question: %s\n", dropped.kindQuestion().toRawUTF8());
        check (asIrOk && dropped.match().impulseResponse && dropped.kindQuestion().isNotEmpty()
                   && ! dropped.kindOfferedIsImpulseResponse(),
               "a voice dropped as an impulse response is matched so, and the card offers speech");
        if (asIrOk)
            snap ("11a_voice_as_impulse_response.png");

        // The question's answer: Match as reverberant speech, and the same file again.
        dropped.setMatchAsImpulseResponse (false, false);
        const auto voiceOk = dropped.matchFileNow (voiceFile);
        if (! voiceOk)
            std::printf ("     %s\n", dropped.matchStatus().toRawUTF8());
        check (voiceOk && ! dropped.match().impulseResponse && ! dropped.match().fineTuned.has_value()
                   && dropped.kindQuestion().isEmpty() && ! dropped.matchAsImpulseResponse(),
               "a dropped voice recording is matched from its speech windows");
        if (voiceOk)
        {
            const auto m = dropped.match();   // a copy: Listen replaces the match below
            std::printf ("     voice: %d windows, network %.0f ms, mid decay %.2f s\n", static_cast<int> (m.cardWindowsSec.size()),
                         m.networkMs, 0.5 * (m.network.rt60[3] + m.network.rt60[4]));
            out.getChildFile ("voice_match.json").replaceWithText (nlohmann::json { { "params", roommatch::plugin::paramsToJson (m.network) },
                                                                                   { "edge_hz", m.network.edgeHz } }.dump());
            snap ("11_dropped_voice.png");
            // The Tune page's views without a reference impulse response: the reverb's curves alone.
            const auto tuneView = [] (roommatch::ui::TuneView v) {
                return [v] (roommatch::ui::MainView& view) {
                    view.setPage (roommatch::ui::Page::tune);
                    view.setTuneView (v);
                };
            };
            snap ("11b_voice_tune_decay_per_band.png", tuneView (roommatch::ui::TuneView::bands), [] (const roommatch::ui::ViewModel& vm) {
                bool alone = vm.reliefReferenceDb.empty();
                for (const auto& b : vm.bandDecay)
                    alone = alone && b.referenceDb.empty() && b.matchDb.size() > 10;
                check (alone, "without a reference the decay per band and relief views draw the reverb alone");
            });
            snap ("11c_voice_tune_relief.png", tuneView (roommatch::ui::TuneView::relief));
            snap ("11d_voice_tune_spectrum.png", tuneView (roommatch::ui::TuneView::spectrum));

            // Listen: the same voice played into the plugin as live input, matched every 4 s as it plays (the headless
            // tool drains and matches by hand; in a host the processor's timer does both).
            const auto clip = readFloats (golden.getChildFile ("voice_p227_r04_k3.f32"));
            dropped.setListening (true);
            check (dropped.isListening(), "Listen starts");
            bool liveOk = false;
            int matches = 0;
            for (std::size_t start = 0; start < clip.size(); start += 4 * 48000)
            {
                const auto end = std::min (clip.size(), start + 4 * 48000);
                run (dropped, std::vector<float> (clip.begin() + static_cast<long> (start), clip.begin() + static_cast<long> (end)),
                     end - start);
                liveOk = dropped.listenMatchNow();
                matches += liveOk ? 1 : 0;
                std::printf ("     Listen after %.1f s: %s (%d windows, mid decay %.2f s)\n", dropped.listenSeconds(),
                             liveOk ? "matched" : dropped.matchStatus().toRawUTF8(),
                             static_cast<int> (dropped.match().cardWindowsSec.size()),
                             0.5 * (dropped.match().network.rt60[3] + dropped.match().network.rt60[4]));
            }
            const auto& live = dropped.match();
            const auto liveErr = worstRel (live.network.rt60, m.network.rt60);
            std::printf ("     live match vs the same audio dropped as a file: decay knobs %.2e (rel)\n", liveErr);
            check (liveOk && live.live && ! live.impulseResponse && matches >= 2,
                   "Listen matches the live input as a recording, again as it hears more");
            check (liveErr <= 1e-3, "after the whole clip, the live match equals the match of the same audio as a file");
            set (dropped, param::monitor, 0.0f);
            run (dropped, {}, 4800);
            const auto heardBack = peak (run (dropped, {}, 48000));
            set (dropped, param::monitor, 1.0f);
            std::printf ("     Monitor Reference after Listen: peak %.2f\n", heardBack);
            check (dropped.referencePlayable() && heardBack > 0.1, "Monitor Reference plays the heard recording");
            snap ("12_listening.png");
            dropped.setListening (false);
        }

        // An impulse response dropped while Match as says reverberant speech: the card offers impulse response.
        check (! dropped.matchAsImpulseResponse(), "Match as follows the loaded recording");
        while (dropped.matching())
            juce::Thread::sleep (10);   // Listen's last match, on the matcher's thread, first: one network at a time
        const auto irAsSpeech = dropped.matchFileNow (irFile);
        std::printf ("     impulse response as speech: %s; question: %s\n",
                     irAsSpeech ? "matched" : dropped.matchStatus().toRawUTF8(), dropped.kindQuestion().toRawUTF8());
        check (dropped.kindQuestion().isNotEmpty() && dropped.kindOfferedIsImpulseResponse(),
               "an impulse response dropped as speech makes the card offer impulse response");
        snap ("13_impulse_response_as_speech.png");
        dropped.setMatchAsImpulseResponse (true, false);
        check (dropped.matchFileNow (irFile) && dropped.match().impulseResponse && dropped.kindQuestion().isEmpty(),
               "answering it matches the file as an impulse response");
    }

    std::printf ("%s\n", failures == 0 ? "all checks passed" : "CHECKS FAILED");
    return failures == 0 ? 0 : 1;
}
