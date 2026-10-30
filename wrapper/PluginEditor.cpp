#include "PluginEditor.h"
#include "PluginProcessor.h"

#include <algorithm>
#include <cmath>
#include <limits>

#include "Parameters.h"
#include "roommatch/version.hpp"

using roommatch::ui::MainView;
using roommatch::ui::ViewModel;
namespace plugin = roommatch::plugin;
namespace param = roommatch::plugin::param;

RoomMatchEditor::RoomMatchEditor (RoomMatchProcessor& p)
    : AudioProcessorEditor (p), owner (p),
      worker ([this] (const plugin::GraphWorker::Result& r) { showGraphs (r); })
{
    addAndMakeVisible (view);

    auto& state = owner.parameters();
    auto& knobs = view.knobs();
    for (const auto& id : knobs.knobIds())
        if (auto* parameter = state.getParameter (id))
            knobAttachments.push_back (std::make_unique<juce::SliderParameterAttachment> (*parameter, *knobs.slider (id)));

    directModeAttachment = std::make_unique<juce::ParameterAttachment> (
        *state.getParameter (param::directMode), [this] (float index) { view.knobs().setDirectMatched (index < 0.5f); });
    directModeAttachment->sendInitialUpdate();
    knobs.onDirectModeChange = [this] (bool matched) { directModeAttachment->setValueAsCompleteGesture (matched ? 0.0f : 1.0f); };
    view.onFineTuneChange = [this] (bool on) { owner.setFineTune (on); refresh (true); };
    view.onResetToMatch = [this] { resetToMatch(); };
    view.onMatchButton = [this] { chooseFile(); };
    view.onPlayFile = [this] { owner.playFile (! owner.filePlaying()); refreshTransport(); };
    view.onMonitorChange = [this] (ViewModel::Monitor m) {
        owner.setMonitor (static_cast<RoomMatchProcessor::Monitor> (static_cast<int> (m)));
        refreshTransport();
    };
    view.onSourcePlay = [this] { owner.playSource (! owner.sourcePlaying()); refreshTransport(); };
    view.onSourceMenu = [this] (juce::Rectangle<int> area) { showSourceMenu (area); };
    view.onKindMenu = [this] (juce::Rectangle<int> area) { showKindMenu (area); };
    tooltips.setLookAndFeel (&view.getLookAndFeel());
    owner.setListening (true);

    // Laid out at 1280 x 800 and scaled as a whole.
    setResizable (true, true);
    setResizeLimits (MainView::defaultWidth * 3 / 4, MainView::defaultHeight * 3 / 4,
                     MainView::defaultWidth * 2, MainView::defaultHeight * 2);
    if (auto* limits = getConstrainer())
        limits->setFixedAspectRatio (static_cast<double> (MainView::defaultWidth) / MainView::defaultHeight);
    setSize (MainView::defaultWidth, MainView::defaultHeight);

    refresh (true);
    refreshTransport();
    startTimerHz (30);
}

RoomMatchEditor::~RoomMatchEditor()
{
    stopTimer();
    owner.setListening (false);
    tooltips.setLookAndFeel (nullptr);
}

void RoomMatchEditor::resized()
{
    view.setTransform (juce::AffineTransform::scale (static_cast<float> (getWidth()) / MainView::defaultWidth));
    view.setBounds (0, 0, MainView::defaultWidth, MainView::defaultHeight);
}

void RoomMatchEditor::timerCallback()
{
    refresh (owner.sourceError() != shownSourceError);
    refreshTransport();
}

void RoomMatchEditor::updateNow()
{
    refresh (true, false);
    refreshTransport();
    showGraphs (plugin::GraphWorker::compute (effective, owner.match().reference, ++requested));
}

bool RoomMatchEditor::refresh (bool force, bool requestGraphs)
{
    const auto controls = plugin::readControls (owner.parameters());
    const auto fineTune = owner.fineTuneActive();
    const auto rate = owner.hostSampleRate();
    const auto version = owner.matchVersion();
    if (! force && shownControls == controls && shownFineTune == fineTune && juce::exactlyEqual (shownRate, rate)
        && shownVersion == version)
        return false;
    shownControls = controls;
    shownFineTune = fineTune;
    shownRate = rate;
    shownVersion = version;

    const auto& match = owner.match();
    const auto& base = owner.activeBase();
    effective = roommatch::fdnb::applyControls (base, controls);

    // Knob texts, and a mark at the matched position of each control that comes from the match.
    auto& state = owner.parameters();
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
    model.kindChosen = match.kindChosen;
    model.kindCanChange = match.path.isNotEmpty() && juce::File (match.path).existsAsFile();
    model.fineTuneOn = fineTune;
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
        model.cardNote = (! match.fineTuned.has_value() ? juce::String ("Network only")
                          : fineTune                    ? juce::String ("Fine-tuned")
                                                        : juce::String ("Network only (Fine-tune off)"))
                         + (timing.isNotEmpty() ? ": " + timing : juce::String());
    model.cardInfo = match.impulseResponse
                         ? juce::String (model.cardSeconds, 1) + " s   "
                               + (base.edgeHz >= 20000.0 ? juce::String ("full bandwidth")
                                                         : "band-limited at " + juce::String (base.edgeHz / 1000.0, 1) + " kHz")
                         : juce::String (model.cardSeconds, 1) + " s   " + juce::String (static_cast<int> (match.cardWindowsSec.size()))
                               + " windows of 4 s heard";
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
    if (match.path.isEmpty() && ! owner.matching())
        model.notices.add ("Drop an impulse response or a voice recording anywhere on this window to match its room.");
    shownSourceError = owner.sourceError();
    if (shownSourceError.isNotEmpty())
        model.notices.add (shownSourceError);
    model.statusLeft = statusLeft();
    model.statusRight = statusRight();
    fillDetails();
    view.setModel (model);

    if (requestGraphs)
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
    model.earlyReferenceDb = g.earlyReferenceDb;
    model.earlyMatchDb = g.earlyMatchDb;
    model.reliefDifferenceDb = g.reliefDifferenceDb;
    model.spectrumWindows = g.spectrumWindows;
    graphMs = r.milliseconds;
    model.statusRight = statusRight();
    fillDetails();
    view.setModel (model);
}

void RoomMatchEditor::refreshTransport()
{
    ViewModel::Transport t;
    t.monitor = static_cast<ViewModel::Monitor> (static_cast<int> (owner.monitor()));
    t.referenceAvailable = owner.canMonitorReference();
    t.sourceName = owner.sourceName();
    t.sourcePlaying = owner.sourcePlaying();
    t.sourceLoading = owner.loadingSource();
    t.canPlayFile = owner.canPlayFile();
    t.filePlaying = owner.filePlaying();
    t.fileSeconds = t.filePlaying ? static_cast<float> (owner.fileSeconds()) : 0.0f;
    const auto& s = model.transport;
    if (t.monitor == s.monitor && t.referenceAvailable == s.referenceAvailable && t.sourceName == s.sourceName
        && t.sourcePlaying == s.sourcePlaying && t.sourceLoading == s.sourceLoading && t.canPlayFile == s.canPlayFile
        && t.filePlaying == s.filePlaying && juce::exactlyEqual (t.fileSeconds, s.fileSeconds))
        return;
    model.transport = t;
    view.setTransport (t);
}

void RoomMatchEditor::fillDetails()
{
    const auto& match = owner.match();
    const auto& base = owner.activeBase();
    const auto controls = plugin::readControls (owner.parameters());
    const auto ms = [] (double v) { return v < 1000.0 ? juce::String (juce::roundToInt (v)) + " ms" : juce::String (v / 1000.0, 2) + " s"; };
    const auto sec = [] (double v) { return std::isfinite (v) ? juce::String (v, 2) : juce::String::fromUTF8 ("\xe2\x80\x93"); };
    const auto db = [] (double v) { return (v >= 0.0 ? "+" : "") + juce::String (v, 1) + " dB"; };
    std::vector<ViewModel::Table> tables;

    // The file and how it was matched.
    ViewModel::Table file { "The file", {}, {}, {} };
    const auto row = [] (ViewModel::Table& t, const juce::String& label, const juce::String& value) { t.rows.push_back ({ label, value }); };
    row (file, "Name", match.fileName.isNotEmpty() ? match.fileName : juce::String ("none"));
    row (file, "Matched as", juce::String (match.impulseResponse ? "Impulse response" : "Recording")
                                 + (match.path.isEmpty() ? juce::String() : match.kindChosen ? " (your choice)" : " (detected)"));
    if (match.fileDetails.isNotEmpty())
        row (file, "Audio", match.fileDetails);
    if (match.impulseResponse && match.onsetMs > 0.05)
        row (file, "Onset", juce::String (match.onsetMs, 1) + " ms of silence cut before the direct sound");
    if (match.impulseResponse)
        row (file, "Bandwidth", base.edgeHz >= 20000.0 ? juce::String ("full")
                                                       : "band-limited at " + juce::String (base.edgeHz / 1000.0, 1) + " kHz");
    else
        row (file, "Speech heard", juce::String (static_cast<int> (match.cardWindowsSec.size())) + " windows of 4 s");
    if (match.networkMs > 0.0)
        row (file, "Network", ms (match.networkMs) + " on the CPU");
    row (file, "Fine-tune", ! match.impulseResponse            ? juce::String ("impulse responses only")
                            : ! match.fineTuned.has_value()    ? juce::String ("not run (session recalled)")
                            : ! owner.fineTuneActive()         ? juce::String ("off")
                            : match.fineTuneMs > 0.0           ? "on, " + ms (match.fineTuneMs)
                                                               : juce::String ("on"));
    if (match.credit.isNotEmpty())
        row (file, "Credit", match.credit);
    tables.push_back (std::move (file));

    // The room the reverb models now, with the controls.
    ViewModel::Table room { "The room the reverb models", {}, {}, {} };
    row (room, "Decay, mid", juce::String (0.5 * (effective.rt60[3] + effective.rt60[4]), 2) + " s (500 Hz and 1 kHz)");
    row (room, "Room volume", juce::String::fromUTF8 ("about ") + juce::String (juce::roundToInt (effective.roomVolumeM3))
                                  + juce::String::fromUTF8 (" m\xc2\xb3 (sets how fast echoes thicken)"));
    row (room, "Size", juce::String::fromUTF8 ("\xc3\x97") + juce::String (effective.size, 2) + " the reverb's base delay lengths");
    row (room, "Pre-delay", juce::String (effective.predelay * 1000.0 / roommatch::fdnb::kFs, 1) + " ms"
                                + (controls.predelayMs > 0.0 ? " + " + juce::String (juce::roundToInt (controls.predelayMs)) + " ms from the control"
                                                             : juce::String()));
    row (room, "Direct sound", db (20.0 * std::log10 (std::max (1e-6, std::abs (effective.direct)))));
    row (room, "Early reflections", "from " + juce::String (effective.erOnsetMs, 1) + " ms, " + db (effective.erLevelDb) + ", "
                                        + juce::String (juce::roundToInt (effective.erDecayMs)) + " ms to fade");
    room.note = juce::String ("The network's knobs") + (owner.fineTuneActive() ? ", fine-tuned," : "")
                + " with your controls. Early reflections start after the direct sound; their level is re the direct sound.";
    tables.push_back (std::move (room));

    // Decay per octave: what was measured and what the knobs say.
    const auto hasReference = match.reference != nullptr;
    const auto hasFineTune = match.fineTuned.has_value();
    ViewModel::Table decayTable { "Decay per octave (s)", { "Band" }, {}, {} };
    if (hasReference)
        decayTable.columns.add ("Reference");
    decayTable.columns.add ("Network");
    if (hasFineTune)
        decayTable.columns.add ("Fine-tuned");
    decayTable.columns.addArray ({ "Now", "Reverb" });
    const juce::StringArray bands { "63 Hz", "125 Hz", "250 Hz", "500 Hz", "1 kHz", "2 kHz", "4 kHz", "8 kHz", "16 kHz" };
    const auto nan = std::numeric_limits<double>::quiet_NaN();
    for (std::size_t k = 0; k < roommatch::fdnb::kBands; ++k)
    {
        const auto measured = [&] (const std::array<float, 8>& a) { return k < a.size() ? static_cast<double> (a[k]) : nan; };
        juce::StringArray r { bands[static_cast<int> (k)] };
        if (hasReference)
            r.add (sec (measured (model.decayReference)));
        r.add (sec (match.network.rt60[k]));
        if (hasFineTune)
            r.add (sec (match.fineTuned->rt60[k]));
        r.addArray ({ sec (effective.rt60[k]), sec (measured (model.decayMeasured)) });
        decayTable.rows.push_back (r);
    }
    decayTable.note = juce::String (hasReference ? "Reference and Reverb are" : "Reverb is")
                      + " measured (ISO 3382: T30, else T20, to 8 kHz); the other columns are the reverb's decay knobs.";
    tables.push_back (std::move (decayTable));

    // The acoustic numbers of the numbers row, named in full.
    ViewModel::Table numbers { "Acoustic numbers", { "", "Reverb" }, {}, {} };
    if (hasReference)
        numbers.columns.add ("Reference");
    for (const auto& n : model.numbers)
    {
        juce::StringArray r { n.tooltip + " (" + n.label + ")", n.match };
        if (hasReference)
            r.add (n.reference);
        numbers.rows.push_back (r);
    }
    numbers.note = "ISO 3382, on the reverb's impulse response as the controls set it.";
    tables.push_back (std::move (numbers));
    model.details = std::move (tables);
}

void RoomMatchEditor::resetToMatch()
{
    // The controls that come from the match return to it. Pre-delay, width, the cuts, mix and output are the
    // engineer's own additions and stay.
    for (const auto& id : view.knobs().knobIds())
        if (plugin::comesFromMatch (id))
            if (auto* parameter = owner.parameters().getParameter (id))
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
    return juce::String (RM_PRODUCT_NAME) + " " + roommatch::versionString()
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

void RoomMatchEditor::chooseSourceFile()
{
    chooser = std::make_unique<juce::FileChooser> ("Choose a dry recording to play through the plugin (a voice, drums...)",
                                                   juce::File(), "*.wav;*.wave;*.aif;*.aiff;*.flac;*.ogg;*.mp3");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this] (const juce::FileChooser& fc) {
                              if (const auto file = fc.getResult(); file.existsAsFile())
                              {
                                  owner.chooseSource (file);
                                  refreshTransport();
                              }
                          });
}

void RoomMatchEditor::showSourceMenu (juce::Rectangle<int> area)
{
    // Built-in sounds, files chosen this session, and a file chooser. Picking one plays it.
    constexpr int chooseFileId = 1, builtInIds = 100, recentIds = 200;
    const auto builtIn = plugin::builtInSources();
    const auto& recent = owner.recentSources();
    juce::PopupMenu menu;
    menu.setLookAndFeel (&view.getLookAndFeel());
    menu.addSectionHeader ("Play through the plugin");
    for (int i = 0; i < builtIn.size(); ++i)
        menu.addItem (builtInIds + i, builtIn[i] + (builtIn[i] == "Clicks" ? juce::String::fromUTF8 ("  \xe2\x80\x93 hear the impulse responses") : juce::String()),
                      true, owner.sourceName() == builtIn[i]);
    if (! recent.isEmpty())
        menu.addSeparator();
    for (int i = 0; i < recent.size(); ++i)
    {
        const juce::File f (recent[i]);
        menu.addItem (recentIds + i, f.getFileName(), f.existsAsFile(), owner.sourceName() == f.getFileName());
    }
    menu.addSeparator();
    menu.addItem (chooseFileId, juce::String::fromUTF8 ("Choose a file\xe2\x80\xa6  (a dry voice, drums...)"));

    juce::Component::SafePointer<RoomMatchEditor> safe (this);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (area).withMinimumWidth (area.getWidth()),
                        [safe, builtIn, recent] (int result) {
                            if (safe == nullptr || result == 0)
                                return;
                            auto& p = safe->owner;
                            if (result == chooseFileId)
                                safe->chooseSourceFile();
                            else if (result >= recentIds)
                                p.chooseSource (juce::File (recent[result - recentIds]));
                            else
                            {
                                p.chooseSource (builtIn[result - builtInIds]);
                                p.playSource (true);
                            }
                            safe->refreshTransport();
                        });
}

void RoomMatchEditor::showKindMenu (juce::Rectangle<int> area)
{
    const auto& m = owner.match();
    juce::PopupMenu menu;
    menu.setLookAndFeel (&view.getLookAndFeel());
    menu.addSectionHeader ("Match " + m.fileName + " as");
    menu.addItem (1, "An impulse response", ! m.impulseResponse, m.impulseResponse);
    menu.addItem (2, "A recording of speech", m.impulseResponse, ! m.impulseResponse);
    juce::Component::SafePointer<RoomMatchEditor> safe (this);
    const juce::File file (m.path);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (area).withMinimumWidth (area.getWidth()),
                        [safe, file] (int result) {
                            if (safe == nullptr || result == 0)
                                return;
                            safe->owner.matchFile (file, result == 1 ? roommatch::conditioning::Kind::impulseResponse
                                                                     : roommatch::conditioning::Kind::recording);
                            safe->refresh (true);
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
