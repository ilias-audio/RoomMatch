#include "HeaderBar.hpp"

#include <cmath>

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
    setTooltip ("Output peak level (dBFS), the peak held for 1.5 s.");
}

void PeakMeter::setLevel (float dbfs)
{
    const auto now = juce::Time::getMillisecondCounterHiRes();
    const auto dt = lastMs > 0.0 ? juce::jlimit (0.0, 0.25, (now - lastMs) / 1000.0) : 0.0;
    lastMs = now;
    const auto in = juce::jlimit (-60.0f, 6.0f, std::isfinite (dbfs) ? dbfs : -60.0f);
    barDb = in >= barDb ? in : juce::jmax (in, barDb - 24.0f * static_cast<float> (dt));
    if (in >= holdDb || now - holdMs > 1500.0)
    {
        holdDb = in;
        holdMs = now;
    }

    const auto segmentAt = [] (float db) { return juce::jlimit (0, segments, juce::roundToInt (static_cast<float> (segments) * (db + 60.0f) / 60.0f)); };
    const auto lit = segmentAt (barDb), hold = segmentAt (holdDb);
    const auto text = holdDb <= -59.5f ? -1000 : juce::roundToInt (holdDb);
    if (lit != shownLit || hold != shownHold || text != shownText)
    {
        shownLit = lit;
        shownHold = hold;
        shownText = text;
        repaint();
    }
}

void PeakMeter::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    paintSectionTitle (g, "OUT", r.removeFromLeft (30.0f), colours::muted, false);
    const auto text = r.removeFromRight (44.0f);
    const auto tray = r.reduced (2.0f, 0.0f).withSizeKeepingCentre (r.getWidth() - 4.0f, 12.0f);
    paintTray (g, tray, 3.0f);

    const auto inner = tray.reduced (3.0f, 3.0f);
    const auto w = inner.getWidth() / static_cast<float> (segments);
    for (int i = 0; i < segments; ++i)
    {
        const auto db = -60.0f + 60.0f * (static_cast<float> (i) + 0.5f) / static_cast<float> (segments);
        const auto c = db > -3.0f ? colours::live : db > -12.0f ? colours::fromRecording : colours::meterLow;
        const auto on = i < shownLit || i == shownHold - 1;
        const auto cell = inner.withX (inner.getX() + w * static_cast<float> (i)).withWidth (w).reduced (0.6f, 0.0f);
        g.setColour (on ? c : c.withAlpha (0.13f));
        g.fillRect (cell);
    }

    g.setColour (shownText > -1000 ? colours::ink : colours::faint);
    g.setFont (font (13.0f, Weight::semibold));
    g.drawText (shownText > -1000 ? juce::String (shownText) + " dB" : juce::String::fromUTF8 ("\xe2\x80\x93"),
                text, juce::Justification::centredRight);
}

// ------------------------------------------------------------------------------------------- HeaderBar

HeaderBar::HeaderBar() : accent (colours::fromIr)
{
    setOpaque (true);
    tabs.setTooltips ({ "Match a file or the room you are in, shape its decay, hear it.",
                        "Tune the match by hand: drag each octave's decay and tone until the reverb sits on the "
                        "reference. Below them, check by eye: the spectrum, each octave's decay curve, or the relief.",
                        "Inside the reverb: the delay network the network set up, every part editable." });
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

    const auto brandW = juce::jmax (textWidth (font (21.0f, Weight::bold), "RoomMatch"), textWidth (labelFont (9.5f), "NEURAL FDN REVERB"));
    wordmark = r.removeFromLeft (40 + juce::roundToInt (std::ceil (brandW)) + 2);
    r.removeFromLeft (2 * spacing);
    tabs.setBounds (r.removeFromLeft (juce::roundToInt (tabs.getIdealWidth())));
    r.removeFromLeft (2 * spacing);
    reset.setBounds (centred (r.removeFromLeft (juce::roundToInt (reset.getIdealWidth()))));
    r.removeFromLeft (2 * spacing);

    // From the right: Learn, the meter, Listen, Audition, Monitor. Listen takes what is left while it shows its text.
    const auto labelW = [] (const juce::String& s) { return juce::roundToInt (textWidth (labelFont (11.5f), s.toUpperCase())) + spacing + 2; };
    learn.setBounds (centred (r.removeFromRight (juce::roundToInt (learn.getIdealWidth()))));
    r.removeFromRight (spacing + 6);
    meter.setBounds (centred (r.removeFromRight (136)));
    r.removeFromRight (2 * spacing);

    const auto monitorW = labelW (hearLabel) + juce::roundToInt (monitor.getIdealWidth());
    const auto auditionW = labelW (playLabel) + juce::roundToInt (audition.getIdealWidth());
    const auto spare = r.getWidth() - monitorW - auditionW - 4 * spacing;

    // While listening the key shows as much of the text as fits: all of it, then "Listening 0:12", then the clock alone
    // (the red light already says it is listening). The tooltip always has the whole text.
    if (! listening)
    {
        listen.setButtonText ("Listen");
    }
    else
    {
        const auto full = listenText.isNotEmpty() ? listenText : juce::String ("Listening");
        const auto shorter = full.upToFirstOccurrenceOf (",", false, false);
        const auto clockOnly = shorter.fromFirstOccurrenceOf ("Listening ", false, false).trim();
        const auto fits = [&] (const juce::String& text)
        {
            listen.setButtonText (text);
            return listen.getIdealWidth() <= static_cast<float> (juce::jmax (92, spare));
        };
        if (! fits (full) && ! fits (shorter))
            listen.setButtonText (clockOnly.isNotEmpty() ? clockOnly : shorter);
    }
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
    const auto b = getLocalBounds().toFloat();
    g.setGradientFill (juce::ColourGradient (lift (colours::headerBar, 0.03f), 0.0f, 0.0f, colours::headerBar.darker (0.2f), 0.0f, b.getBottom(), false));
    g.fillRect (b);
    g.setColour (juce::Colours::white.withAlpha (0.06f));
    g.fillRect (b.withHeight (1.0f));
    g.setColour (juce::Colours::black.withAlpha (0.8f));
    g.fillRect (b.withTop (b.getBottom() - 1.0f));

    // The brand: the mark (eight delay lines, cross-coupled), the name, and what it is.
    auto brand = wordmark.toFloat();
    paintLogo (g, brand.removeFromLeft (30.0f).withSizeKeepingCentre (30.0f, 30.0f), accent);
    brand.removeFromLeft (10.0f);
    const auto f = font (21.0f, Weight::bold);
    const auto roomW = textWidth (f, "Room");
    const auto nameRow = brand.withHeight (24.0f).withCentre ({ brand.getCentreX(), brand.getCentreY() - 6.0f });
    g.setFont (f);
    g.setColour (colours::ink);
    g.drawText ("Room", nameRow.withWidth (roomW + 1.0f), juce::Justification::centredLeft);
    g.setColour (accent);
    g.drawText ("Match", nameRow.withTrimmedLeft (roomW), juce::Justification::centredLeft);
    g.setColour (colours::muted);
    g.setFont (labelFont (9.5f));
    g.drawText ("NEURAL FDN REVERB", nameRow.translated (1.0f, 19.0f).withHeight (12.0f), juce::Justification::centredLeft);

    paintSectionTitle (g, hearLabel.toUpperCase(), monitorLabel.toFloat(), colours::muted, false);
    paintSectionTitle (g, playLabel.toUpperCase(), auditionLabel.toFloat(), colours::muted, false);
}
} // namespace roommatch::ui
