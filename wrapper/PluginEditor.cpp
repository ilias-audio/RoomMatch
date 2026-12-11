#include "PluginEditor.h"
#include "PluginProcessor.h"

#include <algorithm>
#include <cmath>

#include "GraphData.hpp"
#include "Parameters.h"
#include "roommatch/version.hpp"

using roommatch::ui::Gesture;
using roommatch::ui::MainView;
using roommatch::ui::ViewModel;
namespace plugin = roommatch::plugin;
namespace param = roommatch::plugin::param;

namespace
{
constexpr int kMinWidth = 960, kMinHeight = 620, kMaxWidth = 2560, kMaxHeight = 1600;

/** A switch as the view reads it: its index as the value, its choice as the text. */
void addChoice (ViewModel& m, juce::AudioProcessorValueTreeState& state, const char* id)
{
    auto* choice = dynamic_cast<juce::AudioParameterChoice*> (state.getParameter (id));
    if (choice == nullptr)
        return;
    auto& p = m.params[id];
    p.name = choice->getName (64);
    p.value = static_cast<float> (choice->getIndex());
    p.lo = 0.0f;
    p.hi = static_cast<float> (choice->choices.size() - 1);
    p.neutral = choice->convertFrom0to1 (static_cast<const juce::AudioProcessorParameter&> (*choice).getDefaultValue());
    p.logScale = false;
    p.fromMatch = false;
    p.text = choice->getCurrentChoiceName();
}

juce::String clock (double seconds)
{
    const auto s = juce::roundToInt (seconds);
    return juce::String (s / 60) + ":" + juce::String (s % 60).paddedLeft ('0', 2);
}
} // namespace

RoomMatchEditor::RoomMatchEditor (RoomMatchProcessor& p)
    : AudioProcessorEditor (p), owner (p), reader (p.parameters()),
      worker ([this] (const plugin::GraphWorker::Result& r) { showGraphs (r); })
{
    addAndMakeVisible (view);

    // Every slider named after a host parameter is bound to it; the view leaves the range and value of an attached
    // slider alone. The attachment also makes a double-click return the slider to its default, the match.
    auto& state = owner.parameters();
    for (auto* slider : view.parameterSliders())
        if (auto* parameter = state.getParameter (slider->getComponentID()))
        {
            slider->getProperties().set ("attached", true);
            attachments.push_back (std::make_unique<juce::SliderParameterAttachment> (*parameter, *slider));
        }

    view.onEdit = [this] (const juce::String& id, float value, Gesture gesture) { edit (id, value, gesture); };
    view.onResetParameter = [this] (const juce::String& id) { resetParameter (id); };
    view.onFineTuneChange = [this] (bool on) { owner.setFineTune (on); refresh (true); };
    view.onResetToMatch = [this] { resetToMatch(); };
    view.onMatchButton = [this] { chooseFile(); };
    view.onExample = [this] (int index) { owner.loadExample (index); refresh (true); };
    view.onMatchAsChange = [this] (bool impulseResponse) { owner.setMatchAsImpulseResponse (impulseResponse); refresh (true); };
    view.onListen = [this] { owner.setListening (! owner.isListening()); refresh (false, false); };

    // Any size and shape: the view reflows its pages for the window it is given.
    setResizable (true, true);
    setResizeLimits (kMinWidth, kMinHeight, kMaxWidth, kMaxHeight);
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
    view.setBounds (getLocalBounds());
}

void RoomMatchEditor::timerCallback()
{
    refresh (false);
}

void RoomMatchEditor::updateNow()
{
    refresh (true, false);
    showGraphs (plugin::GraphWorker::compute (effective, owner.match().reference, ++requested));
}

void RoomMatchEditor::edit (const juce::String& id, float value, Gesture gesture)
{
    auto* parameter = owner.parameters().getParameter (id);
    if (parameter == nullptr)
        return;
    // Values arrive in the parameter's own units (a choice's index for a switch).
    const auto normalised = parameter->convertTo0to1 (value);
    if (gesture == Gesture::begin || gesture == Gesture::single)
        parameter->beginChangeGesture();
    parameter->setValueNotifyingHost (normalised);
    if (gesture == Gesture::end || gesture == Gesture::single)
        parameter->endChangeGesture();
    // The view follows the mouse now rather than at the next timer tick.
    refresh (false);
}

void RoomMatchEditor::resetParameter (const juce::String& id)
{
    if (auto* parameter = owner.parameters().getParameter (id))
    {
        parameter->beginChangeGesture();
        parameter->setValueNotifyingHost (parameter->getDefaultValue());
        parameter->endChangeGesture();
        refresh (false);
    }
}

void RoomMatchEditor::refresh (bool force, bool requestGraphs)
{
    const auto settings = reader.readAll();
    const auto fineTune = owner.fineTuneActive();
    const auto rate = owner.hostSampleRate();
    const auto version = owner.matchVersion();
    const auto listening = owner.isListening();
    const auto& match = owner.match();

    // The header changes all the time (meters, Listen's clock); the rest only when the sound or the match does.
    model.inputPeakDb = owner.inputPeakDb();
    model.outputPeakDb = owner.outputPeakDb();
    model.listening = listening;
    model.listenSeconds = static_cast<float> (owner.listenSeconds());
    model.listenWindows = match.live ? static_cast<int> (match.cardWindowsSec.size()) : 0;
    model.listenText = ! listening ? juce::String()
                                   : "Listening " + clock (owner.listenSeconds())
                                         + (model.listenWindows > 0 ? ", " + juce::String (model.listenWindows)
                                                                          + (model.listenWindows == 1 ? " window" : " windows")
                                                                          + " of speech"
                                                                    : juce::String());

    const auto changed = force || ! shownSettings.has_value() || ! (*shownSettings == settings) || shownFineTune != fineTune
                         || ! juce::exactlyEqual (shownRate, rate) || shownVersion != version || shownListening != listening;
    if (! changed)
    {
        view.setModel (model);
        return;
    }
    const auto soundChanged = force || ! shownSettings.has_value() || ! (shownSettings->controls == settings.controls)
                              || shownFineTune != fineTune || ! juce::exactlyEqual (shownRate, rate) || shownVersion != version;
    shownSettings = settings;
    shownFineTune = fineTune;
    shownRate = rate;
    shownVersion = version;
    shownListening = listening;

    const auto& controls = settings.controls;
    const auto& base = owner.activeBase();
    effective = roommatch::fdnb::applyControls (base, controls);

    // Every control's value and text, the switches, and the engine as it runs.
    roommatch::ui::fillParams (model, controls, effective, base);
    auto& state = owner.parameters();
    addChoice (model, state, param::directMode);
    addChoice (model, state, param::monitor);
    addChoice (model, state, param::audition);
    roommatch::ui::fillEngine (model, effective, base, controls.predelayMs);
    model.monitor = static_cast<ViewModel::Monitor> (settings.monitor);
    model.audition = static_cast<ViewModel::Audition> (settings.audition);
    model.referencePlayable = owner.referencePlayable();
    model.voiceName = "Voice";

    // The decay handles now, against the match they started from.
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
    model.fineTuneAvailable = match.fineTuned.has_value();
    model.matchAsImpulseResponse = owner.matchAsImpulseResponse();
    model.impulseResponseChoosable = ! listening;
    model.kindQuestion = owner.matching() ? juce::String() : owner.kindQuestion();
    model.kindOfferIsImpulseResponse = owner.kindOfferedIsImpulseResponse();
    model.examples = plugin::exampleNames();
    model.exampleIndex = match.path.isEmpty() && ! match.live ? model.examples.indexOf (match.name) : -1;

    // The card: the loaded file, what the network made of it, and how long that took.
    model.cardEnvelopeDb = match.cardEnvelopeDb;
    model.cardSeconds = match.cardSeconds > 0.0f ? match.cardSeconds : 4.0f;
    model.cardWindowsSec = match.cardWindowsSec;
    const auto ms = [] (double v) { return v < 1000.0 ? juce::String (juce::roundToInt (v)) + " ms" : juce::String (v / 1000.0, 2) + " s"; };
    const auto timing = match.networkMs > 0.0 ? "network " + ms (match.networkMs)
                                                    + (match.fineTuneMs > 0.0 ? ", fine-tune " + ms (match.fineTuneMs) : juce::String())
                                              : juce::String();
    if (owner.matching() || owner.matchStatus().isNotEmpty())
        model.cardNote = owner.matchStatus();
    else
        model.cardNote = (match.live                     ? juce::String ("Matched from the live input")
                          : ! match.fineTuned.has_value() ? juce::String ("Network only")
                          : fineTune                     ? juce::String ("Fine-tuned")
                                                         : juce::String ("Network only (Fine-tune off)"))
                         + (timing.isNotEmpty() ? ": " + timing : juce::String());
    model.cardInfo = match.impulseResponse
                         ? juce::String (model.cardSeconds, 1) + " s   "
                               + (base.edgeHz >= 20000.0 ? juce::String ("full bandwidth")
                                                         : "band-limited at " + juce::String (base.edgeHz / 1000.0, 1) + " kHz")
                         : juce::String (model.cardSeconds, 1) + " s   " + juce::String (static_cast<int> (match.cardWindowsSec.size()))
                               + (match.cardWindowsSec.size() == 1 ? " window" : " windows") + " of 4 s heard";

    model.notices = match.notices;
    if (rate > 0.0 && std::abs (rate - roommatch::fdnb::kFs) > 1.0)
    {
        // Until resampling is added the engine runs at the host's rate, so its times scale by 48 kHz / rate.
        const auto change = juce::roundToInt (100.0 * std::abs (roommatch::fdnb::kFs / rate - 1.0));
        model.notices.add ("The host runs at " + juce::String (rate / 1000.0, 1) + " kHz. The reverb is made at 48 kHz and"
                           + (rate < roommatch::fdnb::kFs ? " plays " + juce::String (change) + " % longer and lower"
                                                          : " plays " + juce::String (change) + " % shorter and higher")
                           + " until resampling is added: set the host to 48 kHz.");
    }
    if (listening)
    {
        model.notices.add ("Listening to the input: talk in the room. Use headphones so the speakers do not feed the microphone.");
        if (settings.audition != plugin::Audition::host)
            model.notices.add ("Listen hears the host's input, not the built-in " + model.params[param::audition].text.toLowerCase() + ".");
    }
    if (settings.monitor == plugin::Monitor::reference && ! model.referencePlayable)
        model.notices.add ("Nothing measured to compare with: Reference plays the match.");
    if (match.path.isEmpty() && match.name.isEmpty() && ! owner.matching())
        model.notices.add ("Drop an impulse response or a voice recording anywhere on this window to match its room.");
    model.statusLeft = statusLeft();
    model.statusRight = statusRight();
    view.setModel (model);

    if (requestGraphs && soundChanged)
        worker.request (effective, match.reference, ++requested);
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
    model.bandDecay = g.bandDecay;
    model.reliefFrames = g.reliefFrames;
    model.reliefBins = g.reliefBins;
    model.reliefSeconds = g.reliefSeconds;
    model.reliefFrequencyHz = g.reliefFrequencyHz;
    model.reliefMatchDb = g.reliefMatchDb;
    model.reliefReferenceDb = g.reliefReferenceDb;
    model.spectrumFrequencyHz = g.spectrumFrequencyHz;
    model.spectrumReferenceDb = g.spectrumReferenceDb;
    model.spectrumMatchDb = g.spectrumMatchDb;
    model.toneVsReferenceDb = g.toneVsReferenceDb;
    model.toneForReferenceDb = g.toneForReferenceDb;
    model.numbers = g.numbers;
    model.irWave = g.irWave;
    model.irReferenceWave = g.irReferenceWave;
    model.irEnvelopeDb = g.irEnvelopeDb;
    model.irReferenceEnvelopeDb = g.irReferenceEnvelopeDb;
    // The level readouts read the render's energies: refresh the controls' texts now they have new ones.
    model.partLevels = g.partLevels;
    if (shownSettings.has_value())
        roommatch::ui::fillParams (model, shownSettings->controls, effective, owner.activeBase());
    graphMs = r.milliseconds;
    model.statusRight = statusRight();
    view.setModel (model);
}

void RoomMatchEditor::resetToMatch()
{
    // The controls that come from the match return to it. Pre-delay, width, the cuts, mix and output are the
    // engineer's own additions and stay, and so do the switches.
    for (const auto& spec : roommatch::fdnb::controlSpecs())
        if (spec.fromMatch)
            if (auto* parameter = owner.parameters().getParameter (juce::String (spec.id.data(), spec.id.size())))
            {
                parameter->beginChangeGesture();
                parameter->setValueNotifyingHost (parameter->getDefaultValue());
                parameter->endChangeGesture();
            }
    refresh (true);
}

juce::String RoomMatchEditor::statusLeft() const
{
    const auto& match = owner.match();
    return juce::String ("RoomMatch ") + roommatch::versionString()
           + (match.credit.isNotEmpty() ? juce::String::fromUTF8 ("   \xc2\xb7   Example: ") + match.credit : juce::String());
}

juce::String RoomMatchEditor::statusRight() const
{
    const auto dot = juce::String::fromUTF8 ("   \xc2\xb7   ");
    const auto rate = owner.getSampleRate();
    return juce::String ("Host: ") + juce::PluginHostType().getHostDescription() + " ("
           + juce::AudioProcessor::getWrapperTypeDescription (owner.wrapperType) + ")"
           + (rate > 0.0 ? dot + juce::String (rate / 1000.0, 1) + " kHz" : juce::String())
           + (graphMs > 0.0 ? dot + "graphs " + juce::String (juce::roundToInt (graphMs)) + " ms" : juce::String());
}

bool RoomMatchEditor::isInterestedInFileDrag (const juce::StringArray& files)
{
    return std::any_of (files.begin(), files.end(), [] (const juce::String& f) { return plugin::Matcher::canRead (juce::File (f)); });
}

void RoomMatchEditor::fileDragEnter (const juce::StringArray&, int, int)
{
    dragging = true;
    repaint();
}

void RoomMatchEditor::fileDragExit (const juce::StringArray&)
{
    dragging = false;
    repaint();
}

void RoomMatchEditor::filesDropped (const juce::StringArray& files, int, int)
{
    dragging = false;
    repaint();
    for (const auto& f : files)
        if (plugin::Matcher::canRead (juce::File (f)))
        {
            owner.matchFile (juce::File (f));
            refresh (true);
            return;
        }
}

void RoomMatchEditor::chooseFile()
{
    chooser = std::make_unique<juce::FileChooser> ("Match the room of an impulse response or a voice recording",
                                                   juce::File(), "*.wav;*.wave;*.aif;*.aiff;*.flac;*.ogg;*.mp3");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this] (const juce::FileChooser& fc) {
                              if (const auto file = fc.getResult(); file.existsAsFile())
                              {
                                  owner.matchFile (file);
                                  refresh (true);
                              }
                          });
}

void RoomMatchEditor::paintOverChildren (juce::Graphics& g)
{
    if (! dragging)
        return;
    const auto area = getLocalBounds().toFloat().reduced (6.0f);
    g.setColour (roommatch::ui::colours::fromIr.withAlpha (0.12f));
    g.fillRoundedRectangle (area, 10.0f);
    g.setColour (roommatch::ui::colours::fromIr);
    g.drawRoundedRectangle (area, 10.0f, 3.0f);
    g.setFont (roommatch::ui::font (28.0f, roommatch::ui::Weight::bold));
    g.drawText ("Drop to match this room", area, juce::Justification::centred);
}
