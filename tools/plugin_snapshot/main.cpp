// Runs the plugin's processor and editor without a host or a display:  plugin_snapshot <out-dir> [scale]
// Checks pass-through audio, the match coming back bit for bit after a host-style reset, and the saved state's
// round trip; then writes PNGs of the editor at the match and with knobs moved. Exit code 1 if a check fails.
#include <cmath>
#include <cstdio>
#include <cstring>

#include "Parameters.h"
#include "PluginEditor.h"
#include "PluginProcessor.h"
#include "QuickAnalysis.hpp"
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
    juce::AudioBuffer<float> buffer (2, 256), dry (2, 256);
    for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < 256; ++i)
            dry.setSample (ch, i, std::sin (0.01f * static_cast<float> (i * (ch + 1))));
    buffer.makeCopyOf (dry);
    juce::MidiBuffer midi;
    processor.processBlock (buffer, midi);
    bool same = true;
    for (int ch = 0; ch < 2; ++ch)
        same = same && std::memcmp (buffer.getReadPointer (ch), dry.getReadPointer (ch), 256 * sizeof (float)) == 0;
    check (same, "audio passes through unchanged");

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
        roommatch::ui::ViewModel graphs;
        roommatch::ui::quick::analyse (reference, ir, graphs);
        const auto t3 = juce::Time::getMillisecondCounterHiRes();
        std::printf ("     %.1f s render: loop %.0f ms, whole render %.0f ms; stand-in analysis %.0f ms\n",
                     static_cast<double> (loop.size()) / roommatch::fdnb::kFs, t1 - t0, t2 - t1, t3 - t2);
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

        shoot ("01_match_fine_tuned.png");
        processor.setFineTune (false);
        shoot ("02_match_network_only.png");
        processor.setFineTune (true);
        set (processor, param::decay, 2.0f);
        shoot ("03_decay_x2.png");
        set (processor, param::decay, 1.0f);
        set (processor, param::trebleDecay, 0.4f);
        set (processor, param::size, 1.5f);
        set (processor, param::directMode, 1.0f);
        shoot ("04_treble_x0.4_size_150_direct_from_input.png");
    }

    // The saved state brings back every control and the Fine-tune switch.
    resetAll (processor);
    set (processor, param::late, -4.5f);
    set (processor, param::highCut, 8000.0f);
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

    std::printf ("%s\n", failures == 0 ? "all checks passed" : "CHECKS FAILED");
    return failures == 0 ? 0 : 1;
}
