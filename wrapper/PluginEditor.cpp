#include "PluginEditor.h"
#include "PluginProcessor.h"

#include <algorithm>
#include <cmath>

#include "Parameters.h"
#include "roommatch/version.hpp"

using roommatch::ui::MainView;
using roommatch::ui::ViewModel;
namespace plugin = roommatch::plugin;
namespace param = roommatch::plugin::param;

RoomMatchEditor::RoomMatchEditor (RoomMatchProcessor& p)
    : AudioProcessorEditor (p), processor (p),
      worker ([this] (const plugin::GraphWorker::Result& r) { showGraphs (r); })
{
    addAndMakeVisible (view);

    auto& state = processor.parameters();
    auto& knobs = view.knobs();
    for (const auto& id : knobs.knobIds())
        if (auto* parameter = state.getParameter (id))
            knobAttachments.push_back (std::make_unique<juce::SliderParameterAttachment> (*parameter, *knobs.slider (id)));

    directModeAttachment = std::make_unique<juce::ParameterAttachment> (
        *state.getParameter (param::directMode), [this] (float index) { view.knobs().setDirectMatched (index < 0.5f); });
    directModeAttachment->sendInitialUpdate();
    knobs.onDirectModeChange = [this] (bool matched) { directModeAttachment->setValueAsCompleteGesture (matched ? 0.0f : 1.0f); };
    view.onFineTuneChange = [this] (bool on) { processor.setFineTune (on); refresh (true); };
    view.onResetToMatch = [this] { resetToMatch(); };

    // Laid out at 1280 x 800 and scaled as a whole.
    setResizable (true, true);
    setResizeLimits (MainView::defaultWidth * 3 / 4, MainView::defaultHeight * 3 / 4,
                     MainView::defaultWidth * 2, MainView::defaultHeight * 2);
    if (auto* limits = getConstrainer())
        limits->setFixedAspectRatio (static_cast<double> (MainView::defaultWidth) / MainView::defaultHeight);
    setSize (MainView::defaultWidth, MainView::defaultHeight);

    refresh (true);
    startTimerHz (30);
}

RoomMatchEditor::~RoomMatchEditor()
{
    stopTimer();
}

void RoomMatchEditor::resized()
{
    view.setTransform (juce::AffineTransform::scale (static_cast<float> (getWidth()) / MainView::defaultWidth));
    view.setBounds (0, 0, MainView::defaultWidth, MainView::defaultHeight);
}

void RoomMatchEditor::timerCallback()
{
    refresh (false);
}

void RoomMatchEditor::updateNow()
{
    refresh (true, false);
    if (const auto& reference = processor.match().reference; reference != nullptr && ! reference->empty())
        showGraphs (plugin::GraphWorker::compute (effective, *reference, ++requested));
}

bool RoomMatchEditor::refresh (bool force, bool requestGraphs)
{
    const auto controls = plugin::readControls (processor.parameters());
    const auto fineTune = processor.fineTuneActive();
    const auto rate = processor.hostSampleRate();
    if (! force && shownControls == controls && shownFineTune == fineTune && juce::exactlyEqual (shownRate, rate))
        return false;
    shownControls = controls;
    shownFineTune = fineTune;
    shownRate = rate;

    const auto& match = processor.match();
    const auto& base = processor.activeBase();
    effective = roommatch::fdnb::applyControls (base, controls);

    // Knob texts, and a mark at the matched position of each control that comes from the match.
    auto& state = processor.parameters();
    auto& knobs = view.knobs();
    for (const auto& id : knobs.knobIds())
    {
        auto* parameter = state.getParameter (id);
        if (parameter == nullptr)
            continue;
        auto text = plugin::formatValue (id, parameter->convertFrom0to1 (parameter->getValue()));
        if (id == param::decay)     // the mid-frequency decay it gives, rather than the factor
            text = juce::String (0.5 * (effective.rt60[3] + effective.rt60[4]), 2) + " s";
        const auto matched = plugin::comesFromMatch (id) ? parameter->convertTo0to1 (plugin::neutralValue (id)) : -1.0f;
        const auto origin = id == param::highCut ? 1.0f : id == param::output ? parameter->convertTo0to1 (0.0f) : 0.0f;
        knobs.setKnobDisplay (id, text, matched, origin);
    }

    // The instant layer: decay knobs now, against the match they started from.
    double longest = 0.0;
    for (std::size_t k = 0; k < model.decayKnob.size(); ++k)
    {
        model.decayKnob[k] = static_cast<float> (effective.rt60[k]);
        model.decayKnobAtMatch[k] = static_cast<float> (base.rt60[k]);
        longest = std::max (longest, effective.rt60[k]);
    }
    const auto seconds = match.reference != nullptr ? static_cast<double> (match.reference->size()) / roommatch::fdnb::kFs : 4.0;
    model.displaySeconds = static_cast<float> (std::clamp (1.25 * longest + 0.2, 1.0, std::max (1.0, seconds)));

    model.outputText = plugin::formatValue (param::output, static_cast<float> (controls.outputDb));
    model.fileName = match.fileName.isNotEmpty() ? match.fileName : juce::String ("No file loaded");
    model.source = match.impulseResponse ? ViewModel::Source::impulseResponse : ViewModel::Source::recording;
    model.fineTuneOn = fineTune;
    model.cardNote = ! match.fineTuned.has_value() ? "Network only"
                     : fineTune                    ? "Fine-tuned: decay and colour corrected"
                                                   : "Network only (Fine-tune off)";
    model.cardInfo = "48 kHz   " + juce::String (seconds, 1) + " s   mono   "
                     + (base.edgeHz >= 20000.0 ? juce::String ("full bandwidth")
                                               : "band-limited at " + juce::String (base.edgeHz / 1000.0, 1) + " kHz");
    model.notices.clear();
    if (rate > 0.0 && std::abs (rate - roommatch::fdnb::kFs) > 1.0)
    {
        // Until resampling is added the engine runs at the host's rate, so its times scale by 48 kHz / rate.
        const auto change = juce::roundToInt (100.0 * std::abs (roommatch::fdnb::kFs / rate - 1.0));
        model.notices.add ("The host runs at " + juce::String (rate / 1000.0, 1) + " kHz. The reverb is made at 48 kHz and"
                           + (rate < roommatch::fdnb::kFs ? " plays " + juce::String (change) + " % longer and lower"
                                                          : " plays " + juce::String (change) + " % shorter and higher")
                           + " until resampling is added: set the host to 48 kHz.");
    }
    model.notices.add ("Preview: loading files, Monitor and the dry-file player come next.");
    model.statusLeft = statusLeft();
    model.statusRight = statusRight();
    view.setModel (model);

    if (requestGraphs && match.reference != nullptr && ! match.reference->empty())
        worker.request (effective, match.reference, ++requested);
    return true;
}

void RoomMatchEditor::showGraphs (const plugin::GraphWorker::Result& r)
{
    const auto& g = r.graphs;
    model.decayMeasured = g.decayMeasured;
    model.decayReference = g.decayReference;
    model.edcTimeSec = g.edcTimeSec;
    model.edcReferenceDb = g.edcReferenceDb;
    model.edcMatchDb = g.edcMatchDb;
    model.noiseFloorSec = g.noiseFloorSec;
    model.reliefFrames = g.reliefFrames;
    model.reliefBins = g.reliefBins;
    model.reliefSeconds = g.reliefSeconds;
    model.reliefFrequencyHz = g.reliefFrequencyHz;
    model.reliefMatchDb = g.reliefMatchDb;
    model.reliefReferenceDb = g.reliefReferenceDb;
    model.spectrumFrequencyHz = g.spectrumFrequencyHz;
    model.spectrumReferenceDb = g.spectrumReferenceDb;
    model.spectrumMatchDb = g.spectrumMatchDb;
    model.numbers = g.numbers;
    model.cardEnvelopeDb = g.cardEnvelopeDb;
    model.cardSeconds = g.cardSeconds;
    graphMs = r.milliseconds;
    model.statusRight = statusRight();
    view.setModel (model);
}

void RoomMatchEditor::resetToMatch()
{
    // The controls that come from the match return to it. Pre-delay, width, the cuts, mix and output are the
    // engineer's own additions and stay.
    for (const auto& id : view.knobs().knobIds())
        if (plugin::comesFromMatch (id))
            if (auto* parameter = processor.parameters().getParameter (id))
            {
                parameter->beginChangeGesture();
                parameter->setValueNotifyingHost (parameter->getDefaultValue());
                parameter->endChangeGesture();
            }
    refresh (true);
}

juce::String RoomMatchEditor::statusLeft() const
{
    const auto& match = processor.match();
    return juce::String (RM_PRODUCT_NAME) + " " + roommatch::versionString()
           + (match.credit.isNotEmpty() ? juce::String::fromUTF8 ("   \xc2\xb7   Example: ") + match.credit : juce::String());
}

juce::String RoomMatchEditor::statusRight() const
{
    const auto dot = juce::String::fromUTF8 ("   \xc2\xb7   ");
    const auto rate = processor.getSampleRate();
    return juce::String ("Host: ") + juce::PluginHostType().getHostDescription() + " ("
           + juce::AudioProcessor::getWrapperTypeDescription (processor.wrapperType) + ")"
           + (rate > 0.0 ? dot + juce::String (rate / 1000.0, 1) + " kHz" : juce::String())
           + (graphMs > 0.0 ? dot + "graphs " + juce::String (juce::roundToInt (graphMs)) + " ms" : juce::String());
}
