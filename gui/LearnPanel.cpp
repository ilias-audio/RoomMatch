#include "LearnPanel.hpp"

#include "LearnSketches.hpp"
#include "Theme.hpp"

namespace roommatch::ui
{
namespace
{
constexpr float margin = 22.0f;            // the card's inner margin, px
constexpr float buttonHeight = 34.0f;

juce::String utf8 (const char* s)
{
    return juce::String::fromUTF8 (s);
}

/** A paragraph as attributed text: words between asterisks in semibold ink, the rest in `colour`. */
juce::AttributedString styled (const juce::String& text, float size, juce::Colour colour)
{
    juce::AttributedString s;
    bool strong = false;
    for (int start = 0; start <= text.length();)
    {
        auto end = text.indexOfChar (start, '*');
        if (end < 0)
            end = text.length();
        const auto run = text.substring (start, end);
        if (run.isNotEmpty())
            s.append (run, font (size, strong ? Weight::semibold : Weight::regular), strong ? colours::ink : colour);
        strong = ! strong;
        start = end + 1;
    }
    s.setWordWrap (juce::AttributedString::byWord);
    s.setLineSpacing (0.32f * size);
    return s;
}

juce::TextLayout layoutFor (const juce::AttributedString& s, float width)
{
    juce::TextLayout layout;
    layout.createLayout (s, juce::jmax (1.0f, width));
    return layout;
}

juce::Font buttonFont()
{
    return font (13.5f, Weight::semibold);
}
} // namespace

LearnPanel::LearnPanel()
{
    using M = ViewModel::Monitor;
    using A = ViewModel::Audition;
    const auto isMonitor = [] (M m) { return [m] (const ViewModel& v) { return v.monitor == m; }; };
    const auto isAudition = [] (A a) { return [a] (const ViewModel& v) { return v.audition == a; }; };
    const auto showPage = [this] (Page p) { return [this, p] { if (onShowPage != nullptr) onShowPage (p); }; };

    steps = {
        { "A room has a fingerprint",
          { "Clap in a room and it answers with its own reverberation: the *impulse response*.",
            "It holds the direct sound, a few early reflections from nearby walls, then a dense tail that dies away." },
          { { "Hear the measured room",
              [this] { setAudition (A::clicks); setMonitor (M::reference); },
              [] (const ViewModel& v) { return v.monitor == M::reference && v.audition == A::clicks; }, {}, {} } } },

        { "Each octave decays at its own pace",
          { "Large, hard rooms ring for longer; soft furnishings and the air itself swallow the high frequencies first.",
            "The *Decay* chart shows how long each octave takes to fall by 60 dB: its reverberation time. "
            "Circles: the measured room. Line: the reverb." },
          { { "Show the decay", showPage (Page::match), {}, {}, {} } } },

        { "Matching: from a recording to a reverb",
          { "A small neural network listens to four seconds of the recording, an impulse response or a person "
            "talking, and sets about 130 parameters of an algorithmic reverb in a few milliseconds, on this computer.",
            "For an impulse response, *Fine-tune* then renders the reverb, measures it the way the room was measured, "
            "and corrects its decay and colour in under a second.",
            "Still a little off? On the *Tune* page, drag each octave's decay and tone onto the reference's rings. "
            "Under them, *Decay per band* shows each octave's decay curve against the reference's, *Spectrum* the tone, "
            "and *Relief* both at once." },
          { { "Tune it by hand", showPage (Page::tune), {}, {}, {} } } },

        { "Inside the reverb",
          { "Eight delay lines feed back into each other through a mixing matrix. On every trip round a line the sound "
            "loses a little energy, more at high frequencies: that sets how fast each octave decays.",
            "Drag a delay line and listen: long, unmixed lines ring like a metal tube; short, well-mixed lines blur "
            "into a smooth tail." },
          { { "Open the engine", showPage (Page::engine), {}, {}, {} } } },

        { "Listen and compare",
          { "Switch between the measured room (*Reference*) and the reverb (*Match*) with speech, drums or clicks.",
            "Matching is judged by ear and by acoustic measures: the decay time of each octave, the clarity (early "
            "energy against late) and the energy decay curve." },
          { { "Reference", [this] { setMonitor (M::reference); }, isMonitor (M::reference), {}, "Hear" },
            { "Match", [this] { setMonitor (M::match); }, isMonitor (M::match), {}, "Hear" },
            { "Voice", [this] { setAudition (A::voice); }, isAudition (A::voice), {}, "Play" },
            { "Drums", [this] { setAudition (A::drums); }, isAudition (A::drums), {}, "Play" },
            { "Clicks", [this] { setAudition (A::clicks); }, isAudition (A::clicks), {}, "Play" } } },

        { "Why a parametric reverb?",
          { "A convolution reverb plays the room exactly as it was measured, and nothing else.",
            "The match is a compact description you can change: make the room larger, darker or longer, move the voice "
            "further away, automate it in your DAW. And it costs a fraction of the processing." },
          {} },

        { "Match the room you are in",
          { "Press *Listen* and talk: the network matches the room from your voice alone, and refines the match as it "
            "hears more, up to half a minute of speech.",
            "Use headphones, so the loudspeakers do not feed back into the microphone." },
          { { "Listen", [this] { if (onListen != nullptr) onListen(); }, [] (const ViewModel& v) { return v.listening; },
              [this] { return onListen != nullptr; }, {} } } },
    };
    jassert (static_cast<int> (steps.size()) == numSteps());
}

LearnPanel::~LearnPanel() = default;

int LearnPanel::numSteps()
{
    return 7;
}

void LearnPanel::setModel (const ViewModel* m)
{
    model = m;
    if (! isVisible())
        return;
    // Lay out again only if a "Try it" button appeared or went (onListen set late); otherwise just the lit states.
    size_t available = 0;
    for (const auto& t : steps[static_cast<size_t> (step)].tries)
        available += t.available == nullptr || t.available() ? 1u : 0u;
    if (available != tryAreas.size())
        layoutStep();
    repaint();
}

void LearnPanel::setStep (int s)
{
    step = juce::jlimit (0, numSteps() - 1, s);
    hover = pressed = -1;
    layoutStep();
    repaint();
}

void LearnPanel::setMonitor (ViewModel::Monitor m)
{
    if (onEdit != nullptr)
        onEdit ("monitor", static_cast<float> (static_cast<int> (m)), Gesture::single);
}

void LearnPanel::setAudition (ViewModel::Audition a)
{
    if (onEdit != nullptr)
        onEdit ("audition", static_cast<float> (static_cast<int> (a)), Gesture::single);
}

void LearnPanel::resized()
{
    layoutStep();
}

void LearnPanel::layoutStep()
{
    const auto& s = steps[static_cast<size_t> (step)];
    auto area = getLocalBounds().toFloat().reduced (margin, 0.0f);
    area.removeFromTop (18.0f);
    closeArea = area.removeFromTop (24.0f).removeFromRight (24.0f);
    area.removeFromTop (12.0f);
    progressArea = area.removeFromTop (4.0f);
    area.removeFromTop (22.0f);

    auto footer = area.removeFromBottom (buttonHeight + 20.0f).withTrimmedBottom (20.0f);
    backArea = footer.removeFromLeft (92.0f);
    nextArea = footer.removeFromRight (112.0f);
    area.removeFromBottom (12.0f);

    tryIndex.clear();
    for (size_t i = 0; i < s.tries.size(); ++i)
        if (s.tries[i].available == nullptr || s.tries[i].available())
            tryIndex.push_back (static_cast<int> (i));

    // The "Try it" buttons flow onto as many rows as they need; a named group starts its own row, led by its name.
    const auto width = area.getWidth();
    constexpr float groupWidth = 44.0f;
    std::vector<juce::Rectangle<float>> buttons;
    std::vector<std::pair<juce::String, juce::Rectangle<float>>> groups;
    float x = 0.0f, y = 0.0f;
    juce::String group;
    for (const auto i : tryIndex)
    {
        const auto& t = s.tries[static_cast<size_t> (i)];
        if (t.group != group || (x > 0.0f && x + textWidth (buttonFont(), t.label) + 30.0f > width))
        {
            if (x > 0.0f)
            {
                x = 0.0f;
                y += buttonHeight + 8.0f;
            }
            if (t.group != group && t.group.isNotEmpty())
                groups.push_back ({ t.group, { 0.0f, y, groupWidth, buttonHeight } });
            group = t.group;
            if (group.isNotEmpty())
                x = groupWidth;
        }
        const auto w = juce::jmin (width - x, textWidth (buttonFont(), t.label) + 30.0f);
        buttons.push_back ({ x, y, w, buttonHeight });
        x += w + 8.0f;
    }
    const auto tryHeight = buttons.empty() ? 0.0f : 26.0f + 22.0f + y + buttonHeight;

    // The largest text that fits without clipping: with the sketch down to 14 px for the body, then without it down
    // to 12 px.
    sketchHeight = 96.0f;
    for (bodySize = 15.0f;; bodySize -= 0.5f)
    {
        if (bodySize < 14.0f && sketchHeight > 0.0f)
        {
            sketchHeight = 0.0f;
            bodySize = 15.0f;
        }
        const auto titleSize = juce::jmax (18.0f, bodySize + 7.0f);
        juce::AttributedString t;
        t.append (s.title, font (titleSize, Weight::bold), colours::ink);
        t.setWordWrap (juce::AttributedString::byWord);
        titleLayout = layoutFor (t, width);
        paragraphLayouts.clear();
        float total = (sketchHeight > 0.0f ? sketchHeight + 18.0f : 0.0f) + titleLayout.getHeight() + 14.0f;
        for (const auto& p : s.paragraphs)
        {
            paragraphLayouts.push_back (layoutFor (styled (p, bodySize, colours::ink.withAlpha (0.86f)), width));
            total += paragraphLayouts.back().getHeight() + 0.7f * bodySize;
        }
        if (total + tryHeight <= area.getHeight() || bodySize <= 12.0f)
        {
            if (sketchHeight > 0.0f)     // spare room goes partly to the sketch
                sketchHeight += juce::jlimit (0.0f, 32.0f, 0.4f * (area.getHeight() - total - tryHeight));
            break;
        }
    }

    sketchArea = area.removeFromTop (sketchHeight);
    if (sketchHeight > 0.0f)
        area.removeFromTop (18.0f);
    titleArea = area.removeFromTop (titleLayout.getHeight());
    area.removeFromTop (14.0f);
    paragraphAreas.clear();
    for (const auto& l : paragraphLayouts)
    {
        paragraphAreas.push_back (area.removeFromTop (l.getHeight()));
        area.removeFromTop (0.7f * bodySize);
    }

    tryAreas.clear();
    groupLabels.clear();
    if (! buttons.empty())
    {
        area.removeFromTop (12.0f);
        tryLabelArea = area.removeFromTop (22.0f);
        area.removeFromTop (4.0f);
        for (const auto& b : buttons)
            tryAreas.push_back (b.translated (area.getX(), area.getY()));
        groupLabels.clear();
        for (const auto& [name, r] : groups)
            groupLabels.push_back ({ name, r.translated (area.getX(), area.getY()) });
    }
}

int LearnPanel::hitAt (juce::Point<float> p) const
{
    if (closeArea.expanded (6.0f).contains (p))
        return 0;
    if (step > 0 && backArea.contains (p))
        return 1;
    if (nextArea.contains (p))
        return 2;
    for (size_t i = 0; i < tryAreas.size(); ++i)
        if (tryAreas[i].contains (p))
            return 10 + static_cast<int> (i);
    return -1;
}

void LearnPanel::mouseMove (const juce::MouseEvent& e)
{
    const auto h = hitAt (e.position);
    setMouseCursor (h >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
    if (h != hover)
    {
        hover = h;
        repaint();
    }
}

void LearnPanel::mouseExit (const juce::MouseEvent&)
{
    if (hover >= 0)
    {
        hover = -1;
        repaint();
    }
}

void LearnPanel::mouseDown (const juce::MouseEvent& e)
{
    pressed = hitAt (e.position);
}

void LearnPanel::mouseUp (const juce::MouseEvent& e)
{
    const auto hit = hitAt (e.position);
    const auto wasPressed = pressed;
    pressed = -1;
    if (hit < 0 || hit != wasPressed)
        return;
    if (hit == 0 || (hit == 2 && step == numSteps() - 1))
    {
        if (onClose != nullptr)
            onClose();
    }
    else if (hit == 1)
        setStep (step - 1);
    else if (hit == 2)
        setStep (step + 1);
    else
    {
        const auto& t = steps[static_cast<size_t> (step)].tries[static_cast<size_t> (tryIndex[static_cast<size_t> (hit - 10)])];
        if (t.action != nullptr)
            t.action();
    }
}

void LearnPanel::paint (juce::Graphics& g)
{
    const auto accent = model != nullptr ? accentFor (*model) : colours::fromIr;
    const auto& s = steps[static_cast<size_t> (step)];

    // The card, a module of its own, with a lit strip along its top.
    const auto card = getLocalBounds().toFloat();
    paintModule (g, card, 8.0f);
    {
        juce::Path shape;
        shape.addRoundedRectangle (card, 8.0f);
        juce::Graphics::ScopedSaveState save (g);
        g.reduceClipRegion (shape);
        g.setColour (accent.withAlpha (0.25f));
        g.fillRect (card.withHeight (6.0f));
        g.setColour (accent);
        g.fillRect (card.withHeight (2.5f));
    }

    // Header: what this is, where we are, close.
    const auto header = juce::Rectangle<float> (margin, closeArea.getY(), closeArea.getX() - margin - 8.0f, closeArea.getHeight());
    paintSectionTitle (g, "WHAT IS REVERB MATCHING?", header, colours::muted, false);
    g.setColour (colours::muted);
    g.setFont (font (12.5f, Weight::semibold));
    g.drawText (juce::String (step + 1) + " of " + juce::String (numSteps()), header, juce::Justification::centredRight);
    if (hover == 0)
    {
        g.setColour (colours::hover);
        g.fillEllipse (closeArea.expanded (3.0f));
    }
    g.setColour (hover == 0 ? colours::ink : colours::muted);
    const auto cross = closeArea.reduced (7.0f);
    g.drawLine ({ cross.getTopLeft(), cross.getBottomRight() }, 1.6f);
    g.drawLine ({ cross.getBottomLeft(), cross.getTopRight() }, 1.6f);

    // Progress: one segment per step.
    const auto n = numSteps();
    const auto segment = (progressArea.getWidth() - 4.0f * static_cast<float> (n - 1)) / static_cast<float> (n);
    for (int i = 0; i < n; ++i)
    {
        g.setColour (i < step ? accent.withAlpha (0.38f) : i == step ? accent : colours::gridStrong);
        g.fillRoundedRectangle (progressArea.withX (progressArea.getX() + static_cast<float> (i) * (segment + 4.0f)).withWidth (segment), 1.5f);
    }

    if (sketchHeight > 0.0f)
        drawLearnSketch (g, step, sketchArea, accent);
    titleLayout.draw (g, titleArea);
    for (size_t i = 0; i < paragraphLayouts.size() && i < paragraphAreas.size(); ++i)
        paragraphLayouts[i].draw (g, paragraphAreas[i]);

    // Try it.
    if (! tryAreas.empty())
    {
        g.setFont (font (11.5f, Weight::bold));
        g.setColour (accent);
        g.drawText ("TRY IT", tryLabelArea, juce::Justification::bottomLeft);
        g.setFont (font (13.0f));
        g.setColour (colours::muted);
        for (const auto& [name, r] : groupLabels)
            g.drawText (name, r, juce::Justification::centredLeft);
        for (size_t i = 0; i < tryAreas.size(); ++i)
        {
            const auto& t = s.tries[static_cast<size_t> (tryIndex[i])];
            const auto on = model != nullptr && t.isOn != nullptr && t.isOn (*model);
            const auto r = tryAreas[i];
            const auto hot = hover == 10 + static_cast<int> (i);
            paintKey (g, r, 4.0f, hot, false, accent, on ? 0.22f : 0.0f);
            if (on)
                paintLed (g, { r.getX() + 11.0f, r.getCentreY() }, 3.2f, accent, 1.0f);
            g.setColour (colours::ink);
            g.setFont (buttonFont());
            g.drawText (t.label, r, juce::Justification::centred);
        }
    }

    // Back and Next (Done on the last step).
    const auto first = step == 0, last = step == n - 1;
    if (first)
        paintTray (g, backArea, 4.0f);
    else
        paintKey (g, backArea, 4.0f, hover == 1, false);
    g.setColour (first ? colours::faint : colours::ink);
    g.setFont (buttonFont());
    g.drawText (utf8 ("\xe2\x86\x90  Back"), backArea, juce::Justification::centred);

    paintKey (g, nextArea, 4.0f, hover == 2, false, accent, 1.0f);
    g.setColour (colours::background);
    g.drawText (last ? juce::String ("Done") : utf8 ("Next  \xe2\x86\x92"), nextArea, juce::Justification::centred);
}
} // namespace roommatch::ui
