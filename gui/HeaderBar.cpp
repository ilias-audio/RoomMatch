#include "HeaderBar.hpp"

#include "Theme.hpp"

namespace roommatch::ui
{
namespace
{
constexpr int controlHeight = 30;
const juce::String hearLabel ("Hear"), playLabel ("Play");
} // namespace

// ------------------------------------------------------------------------------------------- PeakMeter

PeakMeter::PeakMeter()
{
    setTooltip ("Output peak level (dBFS).");
}

void PeakMeter::setLevel (float dbfs)
{
    const auto q = dbfs <= -60.0f ? -60.0f : std::round (2.0f * dbfs) / 2.0f;
    if (! juce::exactlyEqual (q, shownDb))
    {
        shownDb = q;
        repaint();
    }
}

void PeakMeter::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    g.setColour (colours::muted);
    g.setFont (font (12.5f));
    g.drawText ("Out", r.removeFromLeft (28.0f), juce::Justification::centredLeft);
    const auto text = r.removeFromRight (44.0f);
    const auto bar = r.reduced (2.0f, 0.0f).withSizeKeepingCentre (r.getWidth() - 4.0f, 6.0f);
    g.setColour (colours::background);
    g.fillRoundedRectangle (bar, 3.0f);
    const auto level = juce::jlimit (0.0f, 1.0f, (shownDb + 60.0f) / 60.0f);
    if (level > 0.0f)
    {
        const auto c = shownDb > -1.0f ? colours::live : shownDb > -6.0f ? colours::fromRecording : juce::Colour (0xff4fc08d);
        g.setColour (c);
        g.fillRoundedRectangle (bar.withWidth (juce::jmax (3.0f, bar.getWidth() * level)), 3.0f);
    }
    g.setColour (shownDb > -60.0f ? colours::ink : colours::faint);
    g.setFont (font (12.5f, Weight::semibold));
    g.drawText (shownDb > -60.0f ? juce::String (juce::roundToInt (shownDb)) + " dB" : juce::String::fromUTF8 ("\xe2\x80\x93"),
                text, juce::Justification::centredRight);
}

// ------------------------------------------------------------------------------------------- HeaderBar

HeaderBar::HeaderBar() : accent (colours::fromIr)
{
    setOpaque (true);
    tabs.setTooltips ({ "The room: match a file, shape its decay, hear it.",
                        "Inside the reverb: the delay network the network set up, every part editable.",
                        "Every graph against the reference, in detail." });
    tabs.onChange = [this] (int index) {
        if (onPage != nullptr)
            onPage (static_cast<Page> (index));
    };
    monitor.setSelected (1);
    monitor.setTooltips ({ "Hear the reference: the file you matched (an impulse response is heard on the audition sound).",
                           "Hear the matched reverb.",
                           "Hear the audition sound with no reverb." });
    monitor.onChange = [this] (int index) {
        if (onEdit != nullptr)
            onEdit ("monitor", static_cast<float> (index), Gesture::single);
    };
    audition.setTooltips ({ "Feed the reverb with this track's input (or the microphone).",
                            "Feed the reverb with a built-in voice.",
                            "Feed the reverb with a built-in drum loop.",
                            "Feed the reverb with clicks: hear the room's response on its own." });
    audition.onChange = [this] (int index) {
        if (onEdit != nullptr)
            onEdit ("audition", static_cast<float> (index), Gesture::single);
    };
    reset.setTooltip ("Return every control that comes from the match to it, on every page. Pre-delay, width, the cuts, "
                      "mix and output are your own additions and stay.");
    reset.setEnabled (false);
    reset.onClick = [this] {
        if (onResetToMatch != nullptr)
            onResetToMatch();
    };
    listen.setDot (colours::muted);
    listen.setTooltip ("Listen to the live input (someone speaking) and match its room as it plays.");
    listen.onClick = [this] {
        if (onListen != nullptr)
            onListen();
    };
    learn.setTooltip ("What is reverb matching? A short guided tour.");
    learn.onClick = [this] {
        if (onLearn != nullptr)
            onLearn();
    };
    for (auto* c : std::initializer_list<juce::Component*> { &tabs, &reset, &monitor, &audition, &listen, &learn, &meter })
        addAndMakeVisible (c);
}

void HeaderBar::setModel (const ViewModel& m)
{
    const auto a = accentFor (m);
    if (a != accent)
    {
        accent = a;
        tabs.setAccent (a);
        monitor.setAccent (a);
        audition.setAccent (a);
        learn.setAccent (a);
        reset.setAccent (a);
        repaint (wordmark);
    }
    reset.setEnabled (m.editedFromMatch);
    monitor.setSelected (static_cast<int> (m.monitor));
    monitor.setItemEnabled (0, m.referencePlayable);
    audition.setSelected (static_cast<int> (m.audition));
    meter.setLevel (m.outputPeakDb);

    if (m.listening != listening || m.listenText != listenText)
    {
        listening = m.listening;
        listenText = m.listenText;
        listen.setLive (listening);
        listen.setDot (listening ? colours::live : colours::muted);
        listen.setButtonText (listening ? (listenText.isNotEmpty() ? listenText : juce::String ("Listening")) : juce::String ("Listen"));
        listen.setTooltip (listening ? listenText + ". Click to stop."
                                     : juce::String ("Listen to the live input (someone speaking) and match its room as it plays."));
        resized();
    }
}

void HeaderBar::setPage (Page p)
{
    tabs.setSelected (static_cast<int> (p));
}

void HeaderBar::setLearnOpen (bool open)
{
    learn.setToggleState (open, juce::dontSendNotification);
}

void HeaderBar::resized()
{
    auto r = getLocalBounds().reduced (2 * spacing, 0);
    const auto centred = [&] (juce::Rectangle<int> b) { return b.withSizeKeepingCentre (b.getWidth(), controlHeight); };

    wordmark = r.removeFromLeft (118);
    r.removeFromLeft (2 * spacing);
    tabs.setBounds (r.removeFromLeft (juce::roundToInt (tabs.getIdealWidth())));
    r.removeFromLeft (2 * spacing);
    reset.setBounds (centred (r.removeFromLeft (juce::roundToInt (reset.getIdealWidth()))));
    r.removeFromLeft (2 * spacing);

    // From the right: Learn, the meter, Listen, Audition, Monitor. Listen takes what is left while it shows its text.
    const auto labelW = [] (const juce::String& s) { return juce::roundToInt (textWidth (font (13.0f), s)) + spacing; };
    learn.setBounds (centred (r.removeFromRight (juce::roundToInt (learn.getIdealWidth()))));
    r.removeFromRight (spacing + 4);
    meter.setBounds (centred (r.removeFromRight (124)));
    r.removeFromRight (2 * spacing);

    const auto monitorW = labelW (hearLabel) + juce::roundToInt (monitor.getIdealWidth());
    const auto auditionW = labelW (playLabel) + juce::roundToInt (audition.getIdealWidth());
    const auto spare = r.getWidth() - monitorW - auditionW - 4 * spacing;
    const auto listenW = juce::jlimit (juce::jmin (92, spare), juce::jmax (92, spare), juce::roundToInt (listen.getIdealWidth()));
    listen.setBounds (centred (r.removeFromRight (listenW)));
    r.removeFromRight (2 * spacing);

    auto play = r.removeFromRight (auditionW);
    auditionLabel = play.removeFromLeft (labelW (playLabel));
    audition.setBounds (centred (play));
    r.removeFromRight (2 * spacing);
    auto hear = r.removeFromRight (monitorW);
    monitorLabel = hear.removeFromLeft (labelW (hearLabel));
    monitor.setBounds (centred (hear));
}

void HeaderBar::paint (juce::Graphics& g)
{
    g.fillAll (colours::headerBar);
    g.setColour (colours::grid.brighter (0.1f));
    g.fillRect (getLocalBounds().removeFromBottom (1));

    // The wordmark: "Room" in ink, "Match" in the accent of the current source.
    const auto f = font (21.0f, Weight::bold);
    const auto roomW = textWidth (f, "Room");
    g.setFont (f);
    g.setColour (colours::ink);
    g.drawText ("Room", wordmark.toFloat().withWidth (roomW + 1.0f), juce::Justification::centredLeft);
    g.setColour (accent);
    g.drawText ("Match", wordmark.toFloat().withTrimmedLeft (roomW), juce::Justification::centredLeft);

    g.setColour (colours::muted);
    g.setFont (font (13.0f));
    g.drawText (hearLabel, monitorLabel, juce::Justification::centredLeft);
    g.drawText (playLabel, auditionLabel, juce::Justification::centredLeft);
}
} // namespace roommatch::ui
