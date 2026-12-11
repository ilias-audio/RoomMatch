#include "EngineBlocks.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "Controls.hpp"
#include "Theme.hpp"

namespace roommatch::ui::engine
{
namespace
{
constexpr float pad = 12.0f;            // a block's inner margin, px
constexpr float titleHeight = 22.0f;
constexpr float headerGap = 8.0f;       // between the title row and the content
constexpr int numLines = 8, numBands = 9;

juce::Font captionFont() { return font (12.5f); }

juce::TextLayout makeLayout (const juce::String& text, const juce::Font& f, juce::Colour c, float width)
{
    juce::AttributedString s;
    s.append (text, f, c);
    s.setWordWrap (juce::AttributedString::byWord);
    s.setJustification (juce::Justification::topLeft);
    juce::TextLayout layout;
    layout.createLayout (s, juce::jmax (1.0f, width));
    return layout;
}

/** -1..+1 as a colour: blue below zero, warm above, the plot background at zero. */
juce::Colour divergingColour (float v)
{
    static const juce::Colour negative { 0xff4f8fe6 }, positive { 0xffe8875b };
    const auto t = juce::jlimit (-1.0f, 1.0f, v);
    const auto zero = lift (colours::screen, 0.12f);
    return t >= 0.0f ? zero.interpolatedWith (positive, std::pow (t, 0.75f))
                     : zero.interpolatedWith (negative, std::pow (-t, 0.75f));
}

/** A loss per trip (dB) as a colour, on a log-like scale: dark for a little, bright for a lot (24 dB and more). */
float lossPosition (float db)
{
    return juce::jlimit (0.0f, 1.0f, std::log2 (1.0f + juce::jmax (0.0f, db)) / std::log2 (25.0f));
}

juce::Colour lossColour (float db)
{
    return reliefColour (0.2f + 0.8f * lossPosition (db));
}

const char* bandLabel (int k)
{
    static const char* labels[] { "63", "125", "250", "500", "1k", "2k", "4k", "8k", "16k" };
    return labels[juce::jlimit (0, numBands - 1, k)];
}

/** A round tick spacing giving at most `ticks` intervals over `span`. */
float niceStep (float span, int ticks)
{
    for (const auto s : { 1.0f, 2.0f, 5.0f, 10.0f, 20.0f, 25.0f, 50.0f, 100.0f, 200.0f, 250.0f, 500.0f, 1000.0f })
        if (span / s <= static_cast<float> (ticks))
            return s;
    return 2000.0f;
}

juce::String signedDb (float db, int decimals = 1)
{
    if (std::abs (db) < 0.05f)
        return "0 dB";
    return (db > 0.0f ? "+" : juce::String::fromUTF8 ("\xe2\x88\x92")) + juce::String (std::abs (db), decimals) + " dB";
}

/** A knob's name above it and its reading (the slider's "text" property) on a small display below it, lit in the
    accent while the knob is touched. */
void drawKnobLabels (juce::Graphics& g, const juce::Slider& s, const juce::String& label)
{
    const auto b = s.getBounds();
    const auto& props = s.getProperties();
    const auto active = static_cast<bool> (props.getWithDefault ("active", true));
    const auto hot = active && s.isMouseOverOrDragging();
    const auto accent = juce::Colour::fromString (props.getWithDefault ("accent", colours::fromIr.toString()).toString());
    g.setColour (! active ? colours::faint : hot ? colours::ink : colours::muted);
    g.setFont (font (12.0f, Weight::semibold));
    g.drawText (label, b.withY (b.getY() - 17).withHeight (16).expanded (16, 0), juce::Justification::centred);
    const auto w = juce::jmax (48.0f, static_cast<float> (b.getWidth()) + 12.0f);
    const auto readout = juce::Rectangle<float> (static_cast<float> (b.getCentreX()) - w / 2.0f, static_cast<float> (b.getBottom() + 2), w, 18.0f);
    paintTray (g, readout, 3.0f);
    g.setColour (! active ? colours::faint : hot ? accent : colours::ink);
    g.setFont (font (12.5f, Weight::semibold));
    g.drawText (props["text"].toString(), readout.reduced (2.0f, 0.0f), juce::Justification::centred, true);
}

} // namespace

// ------------------------------------------------------------------------------------------- helpers

std::unique_ptr<juce::Slider> makeKnob (const juce::String& parameterId)
{
    std::unique_ptr<juce::Slider> s = std::make_unique<ui::Knob>();
    s->setComponentID (parameterId);     // the editor attaches every slider whose ID is a parameter id
    return s;
}

bool updateSlider (juce::Slider& s, const ViewModel& m)
{
    const auto* p = m.param (s.getComponentID());
    if (p == nullptr)
        return false;
    auto& props = s.getProperties();

    // Only the snapshot tool leaves a slider unattached; with a host parameter the attachment owns range and value.
    if (! props.contains ("attached"))
    {
        const auto lo = static_cast<double> (p->lo), hi = static_cast<double> (p->hi);
        const bool logRange = p->logScale && lo > 0.0 && hi > lo;
        if (! juce::exactlyEqual (s.getMinimum(), lo) || ! juce::exactlyEqual (s.getMaximum(), hi)
            || static_cast<bool> (props.getWithDefault ("logRange", false)) != logRange)
        {
            if (logRange)
                s.setNormalisableRange ({ lo, hi,
                                          [] (double a, double b, double x) { return a * std::pow (b / a, x); },
                                          [] (double a, double b, double v) { return std::log (v / a) / std::log (b / a); } });
            else if (hi > lo)
                s.setNormalisableRange ({ lo, hi });
            props.set ("logRange", logRange);
        }
        s.setValue (static_cast<double> (p->value), juce::dontSendNotification);
    }

    bool changed = false;
    const auto setProperty = [&] (const juce::Identifier& key, const juce::var& v) {
        if (! props.contains (key) || props[key] != v)
        {
            props.set (key, v);
            changed = true;
        }
    };
    const auto neutral = juce::jlimit (0.0, 1.0, s.valueToProportionOfLength (static_cast<double> (p->neutral)));
    setProperty ("text", p->text);
    setProperty ("tip", p->tooltip);
    setProperty ("active", p->active);
    setProperty ("accent", accentFor (m).toString());
    setProperty ("origin", neutral);
    if (p->fromMatch)
        setProperty ("match", neutral);
    else if (props.contains ("match"))
    {
        props.remove ("match");
        changed = true;
    }
    if (changed)
    {
        s.setTooltip (p->tooltip.isNotEmpty() ? p->tooltip : p->name);
        s.setAlpha (p->active ? 1.0f : 0.35f);
        s.setDoubleClickReturnValue (true, static_cast<double> (p->neutral));
        s.repaint();
    }
    return changed;
}

void PillLookAndFeel::drawLinearSlider (juce::Graphics& g, int x, int, int width, int, float sliderPos, float, float,
                                        juce::Slider::SliderStyle, juce::Slider& s)
{
    const auto bounds = s.getLocalBounds().toFloat().reduced (0.5f);
    const auto& props = s.getProperties();
    const auto accent = juce::Colour::fromString (props.getWithDefault ("accent", colours::fromIr.toString()).toString());
    constexpr float radius = 3.0f;
    const auto active = s.isMouseOverOrDragging();
    const auto origin = static_cast<float> (static_cast<double> (props.getWithDefault ("match", props.getWithDefault ("origin", 0.0))));
    const auto matchX = static_cast<float> (x) + origin * static_cast<float> (width);

    paintTray (g, bounds, radius);
    {
        // Lit from the match to the value, so an edited gain stands out.
        juce::Graphics::ScopedSaveState save (g);
        juce::Path inside;
        inside.addRoundedRectangle (bounds.reduced (1.0f), radius - 0.5f);
        g.reduceClipRegion (inside);
        const auto a = juce::jmin (matchX, sliderPos), b = juce::jmax (matchX, sliderPos);
        g.setColour (accent.withAlpha (active ? 0.62f : 0.45f));
        g.fillRect (juce::Rectangle<float> (a, bounds.getY(), b - a, bounds.getHeight()));
    }
    if (active)
    {
        g.setColour (accent.withAlpha (0.7f));
        g.drawRoundedRectangle (bounds, radius, 1.0f);
    }
    if (props.contains ("match"))
    {
        g.setColour (colours::muted);
        g.fillRect (juce::Rectangle<float> (matchX - 0.75f, bounds.getY() + 1.0f, 1.5f, 3.5f));
        g.fillRect (juce::Rectangle<float> (matchX - 0.75f, bounds.getBottom() - 4.5f, 1.5f, 3.5f));
    }
    g.setColour (colours::ink);
    g.setFont (font (juce::jmin (12.5f, bounds.getHeight() - 5.0f), Weight::semibold));
    g.drawText (props["text"].toString(), bounds, juce::Justification::centred);
}

// ------------------------------------------------------------------------------------------- block

Block::Block (juce::String t, juce::String c) : accent (colours::fromIr), title (std::move (t)), caption (std::move (c))
{
    setOpaque (false);
}

int Block::headerHeight (int) const
{
    return juce::roundToInt (10.0f + titleHeight + headerGap);
}

juce::String Block::getTooltip()
{
    if (titleArea.expanded (pad, 6.0f).contains (getMouseXYRelative().toFloat()))
        return title + ": " + caption;
    return juce::SettableTooltipClient::getTooltip();
}

void Block::setModel (const ViewModel* m)
{
    model = m;
    if (model == nullptr)
    {
        repaint();
        return;
    }
    const auto a = accentFor (*model);
    const bool accentChanged = a != accent;
    accent = a;
    if (update() || accentChanged)
        repaint();
}

void Block::resized()
{
    auto inner = getLocalBounds().toFloat().reduced (pad, 0.0f);
    inner.removeFromTop (10.0f);
    titleArea = inner.removeFromTop (titleHeight);
    inner.removeFromTop (headerGap);
    inner.removeFromBottom (10.0f);
    layout (inner.toNearestInt());
}

void Block::paint (juce::Graphics& g)
{
    paintModule (g, getLocalBounds().toFloat().withTrimmedBottom (1.0f));
    const auto titleText = title.toUpperCase();
    const auto right = paintSectionTitle (g, titleText, titleArea, colours::ink.withAlpha (0.86f), false, 12.5f);
    paintTitleRow (g, titleArea.withLeft (right + 16.0f));
    if (model != nullptr)
        paintContent (g);
}

// ------------------------------------------------------------------------------------------- knob block

KnobBlock::KnobBlock (juce::String t, juce::String c, std::vector<Spec> specs) : Block (std::move (t), std::move (c))
{
    for (auto& s : specs)
    {
        Knob k { s.id, s.label, makeKnob (s.id) };
        addAndMakeVisible (*k.slider);
        knobs.push_back (std::move (k));
    }
}

float KnobBlock::infoHeight (float width) const
{
    if (infoText.isEmpty())
        return 0.0f;
    if (infoText != measuredInfo || ! juce::exactlyEqual (width, measuredWidth))
    {
        measuredHeight = makeLayout (infoText, captionFont(), colours::ink, width).getHeight();
        measuredInfo = infoText;
        measuredWidth = width;
    }
    return measuredHeight;
}

int KnobBlock::preferredHeight (int width) const
{
    const auto infoSpace = infoText.isEmpty() ? 0.0f : infoHeight (static_cast<float> (width) - 2.0f * pad) + 8.0f;
    return headerHeight (width) + juce::roundToInt (17.0f + 48.0f + 20.0f + infoSpace) + 10;
}

bool KnobBlock::update()
{
    bool changed = false;
    for (auto& k : knobs)
        changed = updateSlider (*k.slider, *model) || changed;
    const auto text = info != nullptr ? info (*model) : juce::String();
    if (text != infoText)
    {
        infoText = text;
        resized();     // the knobs move up or down if the text wraps differently
        changed = true;
    }
    return changed;
}

void KnobBlock::layout (juce::Rectangle<int> r)
{
    const auto area = r.toFloat();
    constexpr float above = 17.0f, below = 22.0f;     // the name over a knob, the reading under it
    auto infoSpace = infoText.isEmpty() ? 0.0f : infoHeight (area.getWidth()) + 8.0f;
    if (area.getHeight() < above + 34.0f + below + infoSpace)
        infoSpace = 0.0f;     // too short: the knobs come first
    showInfo = infoSpace > 0.0f;
    const auto n = static_cast<int> (knobs.size());
    const auto knobFor = [&] (int columns, int rows) {
        const auto cellW = area.getWidth() / static_cast<float> (columns);
        const auto rowRoom = (area.getHeight() - infoSpace) / static_cast<float> (rows) - above - below;
        return juce::jmin (cellW - 14.0f, rowRoom, 52.0f);
    };
    // One row, or two when the block is tall enough for clearly bigger knobs.
    auto columns = n == 4 && knobFor (2, 2) > knobFor (4, 1) + 6.0f ? 2 : juce::jmax (1, n);
    if (columns == 2 && extra != nullptr && infoSpace > 0.0f)
    {
        // Two rows only if the drawing under the text still fits; it explains more than bigger knobs do.
        const auto twoRows = 2.0f * (above + juce::jlimit (30.0f, 52.0f, knobFor (2, 2)) + below) + 6.0f + infoHeight (area.getWidth()) + 12.0f;
        if (area.getHeight() - twoRows < 72.0f)
            columns = n;
    }
    const auto rows = (n + columns - 1) / columns;
    const auto knob = juce::jlimit (30.0f, 52.0f, knobFor (columns, rows));
    const auto cellW = area.getWidth() / static_cast<float> (columns);
    const auto rowH = above + knob + below;
    for (int i = 0; i < n; ++i)
    {
        const auto cx = area.getX() + cellW * (static_cast<float> (i % columns) + 0.5f);
        const auto y = area.getY() + above + rowH * static_cast<float> (i / columns);
        knobs[static_cast<size_t> (i)].slider->setBounds (juce::Rectangle<float> (cx - knob / 2.0f, y, knob, knob).toNearestInt());
    }
    infoArea = area.withTrimmedTop (rowH * static_cast<float> (rows) + 6.0f);
    extraArea = {};
    if (showInfo && extra != nullptr)
    {
        const auto rest = infoArea.withTrimmedTop (infoHeight (area.getWidth()) + 12.0f);
        if (rest.getHeight() >= 56.0f)
            extraArea = rest.withHeight (juce::jmin (rest.getHeight(), 96.0f));
    }
}

void KnobBlock::paintContent (juce::Graphics& g)
{
    for (const auto& k : knobs)
        drawKnobLabels (g, *k.slider, k.label);
    if (showInfo && infoText.isNotEmpty())
        makeLayout (infoText, captionFont(), colours::ink.withAlpha (0.85f), infoArea.getWidth()).draw (g, infoArea);
    if (! extraArea.isEmpty())
        extra (g, extraArea, *model, accent);
}

// ------------------------------------------------------------------------------------------- delay lines

DelayLinesBlock::DelayLinesBlock()
    : Block ("Delay lines", "Eight delay lines pass the sound round and round through the mixing matrix; each trip "
                            "loses a little energy, more in the treble, and that sets how long each octave rings.")
{
    const auto makePill = [this] (const juce::String& id) {
        auto s = std::make_unique<juce::Slider> (juce::Slider::LinearHorizontal, juce::Slider::NoTextBox);
        s->setComponentID (id);
        s->setSliderSnapsToMousePosition (false);     // a small target: drag it relatively, never jump
        s->setLookAndFeel (&pillLookAndFeel);
        s->setMouseCursor (juce::MouseCursor::LeftRightResizeCursor);
        addAndMakeVisible (*s);
        return s;
    };
    for (int i = 0; i < numLines; ++i)
    {
        inSliders[static_cast<size_t> (i)] = makePill ("lineIn" + juce::String (i));
        outSliders[static_cast<size_t> (i)] = makePill ("lineOut" + juce::String (i));
    }
}

DelayLinesBlock::~DelayLinesBlock()
{
    for (auto* group : { &inSliders, &outSliders })
        for (auto& s : *group)
            s->setLookAndFeel (nullptr);
}

bool DelayLinesBlock::update()
{
    for (auto* group : { &inSliders, &outSliders })
        for (auto& s : *group)
            updateSlider (*s, *model);     // the pills repaint themselves

    juce::StringArray texts;
    std::array<bool, 8> changedLines {};
    for (int i = 0; i < numLines; ++i)
    {
        const auto* p = model->param ("lineDelay" + juce::String (i));
        texts.add (p != nullptr ? p->text : juce::String (model->engine.delayMs[static_cast<size_t> (i)], 1) + " ms");
        changedLines[static_cast<size_t> (i)] = p != nullptr && ! juce::approximatelyEqual (p->value, p->neutral);
    }
    if (std::memcmp (&shown, &model->engine, sizeof shown) == 0 && texts == delayTexts && changedLines == edited)
        return false;
    shown = model->engine;
    delayTexts = texts;
    edited = changedLines;
    if (dragLine < 0)     // the axis holds still while a bar is dragged
        updateAxis();
    return true;
}

void DelayLinesBlock::updateAxis()
{
    float longest = 0.0f;
    for (size_t i = 0; i < 8; ++i)
        longest = juce::jmax (longest, shown.delayMs[i], shown.delayMsAtMatch[i]);
    const auto target = juce::jmax (80.0f, 1.2f * longest);
    const auto step = niceStep (target, 6);
    axisMs = std::ceil (target / step) * step;
}

void DelayLinesBlock::layout (juce::Rectangle<int> r)
{
    auto a = r.toFloat();
    footerArea = a.removeFromBottom (18.0f);
    a.removeFromBottom (4.0f);
    axisArea = a.removeFromBottom (16.0f);
    headerArea = a.removeFromTop (30.0f);
    rowsArea = a;
    rowH = rowsArea.getHeight() / static_cast<float> (numLines);

    const auto w = a.getWidth();
    const auto gap = w < 600.0f ? 8.0f : 12.0f;
    constexpr float numberW = 14.0f, valueW = 60.0f;
    pillW = juce::jlimit (50.0f, 84.0f, w * 0.09f);
    cellW = juce::jlimit (14.0f, 32.0f, w * (w < 600.0f ? 0.25f : 0.3f) / static_cast<float> (numBands));
    numberX = a.getX();
    inX = numberX + numberW + 6.0f;
    trackX = inX + pillW + gap + 2.0f;
    outX = a.getRight() - pillW;
    lossX = outX - gap - static_cast<float> (numBands) * cellW;
    valueX = lossX - gap - valueW;
    trackW = juce::jmax (40.0f, valueX - 10.0f - trackX);

    const auto pillH = juce::jlimit (16.0f, 22.0f, rowH - 8.0f);
    for (size_t i = 0; i < 8; ++i)
    {
        const auto cy = rowsArea.getY() + rowH * (static_cast<float> (i) + 0.5f);
        inSliders[i]->setBounds (juce::Rectangle<float> (inX, cy - pillH / 2.0f, pillW, pillH).toNearestInt());
        outSliders[i]->setBounds (juce::Rectangle<float> (outX, cy - pillH / 2.0f, pillW, pillH).toNearestInt());
    }
}

float DelayLinesBlock::msToX (float ms) const
{
    return trackX + trackW * juce::jlimit (0.0f, 1.0f, ms / axisMs);
}

int DelayLinesBlock::lineAt (juce::Point<float> p) const
{
    if (p.x < trackX - 6.0f || p.x > trackX + trackW + 6.0f || ! rowsArea.contains (p))
        return -1;
    return juce::jlimit (0, numLines - 1, static_cast<int> ((p.y - rowsArea.getY()) / rowH));
}

void DelayLinesBlock::paintTitleRow (juce::Graphics& g, juce::Rectangle<float> r)
{
    // Legend: the tick is where the network put the line.
    const auto f = font (12.0f);
    const auto text = juce::String ("the match");
    auto legend = r.removeFromRight (textWidth (f, text) + 14.0f);
    g.setColour (colours::ink.withAlpha (0.8f));
    g.fillRect (juce::Rectangle<float> (legend.getX(), legend.getCentreY() - 7.0f, 2.0f, 14.0f));
    g.setColour (colours::muted);
    g.setFont (f);
    g.drawText (text, legend.withTrimmedLeft (8.0f), juce::Justification::centredLeft);
}

void DelayLinesBlock::paintContent (juce::Graphics& g)
{
    const auto bandFont = font (10.5f);
    const auto headFont = labelFont (10.5f);

    // Column heads.
    const auto lossW = static_cast<float> (numBands) * cellW;
    // The lines' lengths and losses sit on a display; the gains are keys either side of it.
    paintScreen (g, juce::Rectangle<float> (trackX - 10.0f, rowsArea.getY() - 2.0f, lossX + lossW + 8.0f - (trackX - 10.0f),
                                            axisArea.getBottom() + 3.0f - (rowsArea.getY() - 2.0f)));
    g.setFont (headFont);
    g.setColour (colours::muted);
    const auto headRow = headerArea.withTrimmedTop (14.0f);
    g.drawText ("INPUT", juce::Rectangle<float> (inX, headRow.getY(), pillW, 16.0f), juce::Justification::centred);
    g.drawText ("OUTPUT", juce::Rectangle<float> (outX, headRow.getY(), pillW, 16.0f), juce::Justification::centred);
    g.drawText ("LENGTH", juce::Rectangle<float> (trackX, headRow.getY(), trackW, 16.0f), juce::Justification::centredLeft);
    g.drawText ("LOSS PER TRIP, dB", juce::Rectangle<float> (lossX, headerArea.getY() - 2.0f, lossW, 15.0f), juce::Justification::centred);
    g.setFont (bandFont);
    for (int k = 0; k < numBands; ++k)
    {
        if (cellW < 20.0f && (k % 2) == 1)
            continue;
        g.drawText (bandLabel (k), juce::Rectangle<float> (lossX + cellW * static_cast<float> (k) - 4.0f, headRow.getY(), cellW + 8.0f, 16.0f),
                    juce::Justification::centred);
    }

    // The millisecond axis, shared by every line.
    const auto step = niceStep (axisMs, juce::jlimit (3, 10, static_cast<int> (trackW / 48.0f)));
    g.setFont (font (11.0f));
    for (auto ms = 0.0f; ms <= axisMs + 1e-3f; ms += step)
    {
        const auto x = msToX (ms);
        g.setColour (colours::grid);
        g.drawVerticalLine (juce::roundToInt (x), rowsArea.getY(), rowsArea.getBottom());
        g.setColour (colours::muted);
        const auto last = ms + step > axisMs + 1e-3f;
        g.drawText (juce::String (juce::roundToInt (ms)) + (last ? " ms" : ""),
                    juce::Rectangle<float> (x - 30.0f, axisArea.getY(), 60.0f, axisArea.getHeight()), juce::Justification::centred);
    }

    const auto barH = juce::jlimit (8.0f, 16.0f, rowH * 0.42f);
    const auto cellH = juce::jlimit (12.0f, 24.0f, rowH - 6.0f);
    for (int i = 0; i < numLines; ++i)
    {
        const auto ui = static_cast<size_t> (i);
        const auto cy = rowsArea.getY() + rowH * (static_cast<float> (i) + 0.5f);
        if (i > 0)
        {
            g.setColour (colours::grid.withAlpha (0.6f));
            g.drawHorizontalLine (juce::roundToInt (rowsArea.getY() + rowH * static_cast<float> (i)), numberX, outX + pillW);
        }
        g.setColour (colours::muted);
        g.setFont (font (12.0f, Weight::semibold));
        g.drawText (juce::String (i + 1), juce::Rectangle<float> (numberX, cy - 8.0f, 14.0f, 16.0f), juce::Justification::centred);

        // The line as a bar on the shared axis, with the match's tick.
        const auto hot = i == hoverLine || i == dragLine;
        const auto track = juce::Rectangle<float> (trackX, cy - barH / 2.0f, trackW, barH);
        g.setColour (juce::Colour (0xff15191d));
        g.fillRoundedRectangle (track, 2.0f);
        const auto end = msToX (shown.delayMs[ui]);
        const auto bar = track.withRight (juce::jmax (trackX + 3.0f, end));
        if (hot)
        {
            g.setColour (accent.withAlpha (0.2f));
            g.fillRoundedRectangle (bar.expanded (3.0f), 4.0f);
        }
        g.setGradientFill (juce::ColourGradient (accent.withAlpha (hot ? 0.75f : 0.45f), bar.getX(), 0.0f, accent.withAlpha (hot ? 1.0f : 0.85f),
                                                 bar.getRight(), 0.0f, false));
        g.fillRoundedRectangle (bar, 2.0f);
        if (hot)     // a handle at the end of the bar while it is under the mouse
        {
            g.setColour (lift (accent, 0.4f));
            g.fillRoundedRectangle (juce::Rectangle<float> (bar.getRight() - 2.5f, cy - barH / 2.0f - 3.0f, 5.0f, barH + 6.0f), 2.0f);
        }
        const auto matchX = msToX (shown.delayMsAtMatch[ui]);
        g.setColour (colours::ink.withAlpha (0.85f));
        g.fillRect (juce::Rectangle<float> (matchX - 1.0f, cy - barH / 2.0f - 4.0f, 2.0f, barH + 8.0f));

        g.setColour (edited[ui] ? accent : colours::ink);
        g.setFont (font (13.0f, Weight::semibold));
        g.drawText (delayTexts[i], juce::Rectangle<float> (valueX, cy - 9.0f, 60.0f, 18.0f), juce::Justification::centredRight);

        // dB lost per trip, octave by octave.
        for (int k = 0; k < numBands; ++k)
        {
            const auto db = shown.lossDbPerPass[ui][static_cast<size_t> (k)];
            const auto cell = juce::Rectangle<float> (lossX + cellW * static_cast<float> (k), cy - cellH / 2.0f, cellW, cellH).reduced (1.0f, 0.0f);
            g.setColour (lossColour (db));
            g.fillRoundedRectangle (cell, 2.0f);
            if (cellW >= 19.0f && cellH >= 14.0f)
            {
                g.setColour (lossPosition (db) > 0.55f ? colours::screen : colours::ink);
                g.setFont (font (juce::jmin (11.0f, cellH - 3.0f)));
                g.drawText (db < 9.95f ? juce::String (db, 1) : juce::String (juce::roundToInt (db)), cell, juce::Justification::centred);
            }
        }
    }

    // One line about the loop as a whole, and a hint when there is room for it.
    const auto footFont = font (12.0f);
    const auto times = juce::String::fromUTF8 ("\xc3\x97");
    const auto dot = juce::String::fromUTF8 ("   \xc2\xb7   ");
    const auto about = "Modal density " + juce::String (100.0f * shown.modesPerHz, 1) + " modes / 100 Hz" + dot + "Size " + times
                       + juce::String (shown.size, 2) + " on every line";
    g.setFont (footFont);
    g.setColour (colours::muted);
    g.drawText (about, footerArea, juce::Justification::centredLeft, true);
}

void DelayLinesBlock::mouseMove (const juce::MouseEvent& e)
{
    const auto line = lineAt (e.position);
    static const char* bands[] { "63 Hz", "125 Hz", "250 Hz", "500 Hz", "1 kHz", "2 kHz", "4 kHz", "8 kHz", "16 kHz" };
    const auto row = rowsArea.contains (e.position) ? juce::jlimit (0, numLines - 1, static_cast<int> ((e.position.y - rowsArea.getY()) / rowH)) : -1;
    const auto band = static_cast<int> (std::floor ((e.position.x - lossX) / cellW));
    if (line >= 0)
        setTooltip ("Delay line " + juce::String (line + 1) + ": " + delayTexts[line]
                    + ". Drag to change its length; double-click to return it to the match.");
    else if (row >= 0 && band >= 0 && band < numBands)
        setTooltip ("Line " + juce::String (row + 1) + " loses " + juce::String (shown.lossDbPerPass[static_cast<size_t> (row)][static_cast<size_t> (band)], 1)
                    + " dB on each trip at " + bands[band] + ". More loss per trip, a shorter decay in that octave.");
    else
        setTooltip ({});
    setMouseCursor (line >= 0 ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor);
    if (line != hoverLine)
    {
        hoverLine = line;
        repaint (rowsArea.toNearestInt());
    }
}

void DelayLinesBlock::mouseExit (const juce::MouseEvent&)
{
    if (hoverLine >= 0)
    {
        hoverLine = -1;
        repaint (rowsArea.toNearestInt());
    }
}

void DelayLinesBlock::mouseDown (const juce::MouseEvent& e)
{
    const auto line = lineAt (e.position);
    const auto* p = model != nullptr && line >= 0 ? model->param ("lineDelay" + juce::String (line)) : nullptr;
    if (p == nullptr || shown.delayMs[static_cast<size_t> (line)] <= 0.0f)
        return;
    dragLine = line;
    dragBegun = false;
    dragStartX = e.position.x;
    dragStartMs = shown.delayMs[static_cast<size_t> (line)];
    dragStartValue = dragValue = p->value;
}

void DelayLinesBlock::mouseDrag (const juce::MouseEvent& e)
{
    if (dragLine < 0 || model == nullptr)
        return;
    const auto id = "lineDelay" + juce::String (dragLine);
    const auto* p = model->param (id);
    if (p == nullptr)
        return;
    const auto newMs = juce::jmax (0.1f, dragStartMs + (e.position.x - dragStartX) * axisMs / trackW);
    dragValue = juce::jlimit (p->lo, p->hi, dragStartValue * newMs / dragStartMs);
    if (onEdit == nullptr)
        return;
    if (! dragBegun)
    {
        onEdit (id, dragStartValue, Gesture::begin);
        dragBegun = true;
    }
    onEdit (id, dragValue, Gesture::drag);
}

void DelayLinesBlock::mouseUp (const juce::MouseEvent&)
{
    if (dragLine >= 0 && dragBegun && onEdit != nullptr)
        onEdit ("lineDelay" + juce::String (dragLine), dragValue, Gesture::end);
    dragLine = -1;
    dragBegun = false;
    updateAxis();
    repaint();
}

void DelayLinesBlock::mouseDoubleClick (const juce::MouseEvent& e)
{
    const auto line = lineAt (e.position);
    const auto id = "lineDelay" + juce::String (line);
    const auto* p = model != nullptr && line >= 0 ? model->param (id) : nullptr;
    if (p != nullptr && onEdit != nullptr)
        onEdit (id, p->neutral, Gesture::single);
}

// ------------------------------------------------------------------------------------------- matrix

MatrixBlock::MatrixBlock()
    : Block ("Mixing matrix", juce::String::fromUTF8 ("Three angles, each mixing pairs of lines (0\xc2\xb0 apart, 45\xc2\xb0 an equal split, "
                                                     "90\xc2\xb0 a swap), multiply into this matrix. All at 0\xc2\xb0: each line feeds only "
                                                     "itself and rings like a metal tube; all at 45\xc2\xb0: every line feeds every other "
                                                     "and the tail turns smooth and dense."))
{
    for (size_t a = 0; a < knobs.size(); ++a)
    {
        knobs[a].id = "angle" + juce::String (static_cast<int> (a));
        knobs[a].label = "Angle " + juce::String (static_cast<int> (a) + 1);
        knobs[a].slider = makeKnob (knobs[a].id);
        addAndMakeVisible (*knobs[a].slider);
    }
}

int MatrixBlock::preferredHeight (int width) const
{
    const auto inner = static_cast<float> (width) - 2.0f * pad;
    const auto side = juce::jlimit (96.0f, 180.0f, inner * 0.47f);
    return headerHeight (width) + juce::roundToInt (juce::jmax (side, 17.0f + 44.0f + 20.0f + 40.0f)) + 10;
}

bool MatrixBlock::update()
{
    bool changed = false;
    for (auto& k : knobs)
        changed = updateSlider (*k.slider, *model) || changed;
    if (model->engine.matrix != matrix)
    {
        matrix = model->engine.matrix;
        changed = true;
    }
    return changed;
}

void MatrixBlock::layout (juce::Rectangle<int> r)
{
    auto area = r.toFloat().reduced (4.0f, 0.0f).withTrimmedTop (4.0f);
    const auto side = juce::jmin (area.getHeight() - 4.0f, juce::jlimit (96.0f, 180.0f, area.getWidth() * 0.47f));
    heatArea = area.removeFromLeft (side).withHeight (side);
    area.removeFromLeft (18.0f);
    const auto cellW = area.getWidth() / 3.0f;
    const auto knob = juce::jlimit (30.0f, 48.0f, juce::jmin (cellW - 10.0f, area.getHeight() - 17.0f - 20.0f - 40.0f));
    for (size_t i = 0; i < knobs.size(); ++i)
    {
        const auto cx = area.getX() + cellW * (static_cast<float> (i) + 0.5f);
        knobs[i].slider->setBounds (juce::Rectangle<float> (cx - knob / 2.0f, area.getY() + 17.0f, knob, knob).toNearestInt());
    }
    legendArea = area.withTrimmedTop (17.0f + knob + 26.0f).withHeight (36.0f);
}

void MatrixBlock::paintContent (juce::Graphics& g)
{
    paintScreen (g, heatArea.expanded (4.0f), 3.0f);
    const auto cell = heatArea.getWidth() / 8.0f;
    for (size_t i = 0; i < 8; ++i)
        for (size_t j = 0; j < 8; ++j)
        {
            const auto r = juce::Rectangle<float> (heatArea.getX() + cell * static_cast<float> (j),
                                                   heatArea.getY() + cell * static_cast<float> (i), cell, cell).reduced (0.5f);
            g.setColour (divergingColour (matrix[i][j]));
            g.fillRoundedRectangle (r, 1.5f);
        }

    for (const auto& k : knobs)
        drawKnobLabels (g, *k.slider, k.label);

    // The colour scale.
    if (legendArea.getBottom() <= static_cast<float> (getHeight()))
    {
        auto bar = legendArea.withHeight (8.0f);
        const auto n = 40;
        for (int i = 0; i < n; ++i)
        {
            const auto t = static_cast<float> (i) / static_cast<float> (n - 1);
            g.setColour (divergingColour (2.0f * t - 1.0f));
            g.fillRect (bar.withX (bar.getX() + bar.getWidth() * static_cast<float> (i) / static_cast<float> (n))
                           .withWidth (bar.getWidth() / static_cast<float> (n) + 0.5f));
        }
        g.setFont (font (11.0f));
        g.setColour (colours::muted);
        const auto labels = legendArea.withTrimmedTop (10.0f).withHeight (14.0f);
        g.drawText (juce::String::fromUTF8 ("\xe2\x88\x92") + "1", labels, juce::Justification::centredLeft);
        g.drawText ("0", labels, juce::Justification::centred);
        g.drawText ("+1", labels, juce::Justification::centredRight);
        g.drawText ("how much each line feeds another", legendArea.withTrimmedTop (24.0f).withHeight (14.0f), juce::Justification::centred, true);
    }
}

void MatrixBlock::mouseMove (const juce::MouseEvent& e)
{
    if (! heatArea.contains (e.position))
    {
        setTooltip ({});
        return;
    }
    const auto cell = heatArea.getWidth() / 8.0f;
    const auto i = juce::jlimit (0, 7, static_cast<int> ((e.position.y - heatArea.getY()) / cell));
    const auto j = juce::jlimit (0, 7, static_cast<int> ((e.position.x - heatArea.getX()) / cell));
    const auto v = matrix[static_cast<size_t> (i)][static_cast<size_t> (j)];
    setTooltip ("Line " + juce::String (j + 1) + " feeds line " + juce::String (i + 1) + " with a gain of "
                + (v >= 0.0f ? "+" : juce::String::fromUTF8 ("\xe2\x88\x92")) + juce::String (std::abs (v), 2) + ".");
}

// ------------------------------------------------------------------------------------------- tone

ToneBlock::ToneBlock() : Block ("Tone", "Colours the whole reverb one octave at a time: drag a point up or down.") {}

bool ToneBlock::update()
{
    if (model->engine.toneDb == tone && model->engine.toneDbAtMatch == toneAtMatch)
        return false;
    tone = model->engine.toneDb;
    toneAtMatch = model->engine.toneDbAtMatch;
    return true;
}

void ToneBlock::layout (juce::Rectangle<int> r)
{
    plot = r.toFloat().withTrimmedLeft (34.0f).withTrimmedBottom (20.0f).withTrimmedTop (8.0f).withTrimmedRight (6.0f);
}

juce::Point<float> ToneBlock::pointFor (int band, float db) const
{
    constexpr float range = 15.0f;
    const auto x = plot.getX() + plot.getWidth() * (static_cast<float> (band) + 0.5f) / static_cast<float> (numBands);
    const auto y = plot.getCentreY() - plot.getHeight() / 2.0f * juce::jlimit (-1.0f, 1.0f, db / range);
    return { x, y };
}

int ToneBlock::bandAt (juce::Point<float> p) const
{
    if (! plot.expanded (6.0f).contains (p))
        return -1;
    return juce::jlimit (0, numBands - 1, static_cast<int> ((p.x - plot.getX()) / plot.getWidth() * static_cast<float> (numBands)));
}

void ToneBlock::paintContent (juce::Graphics& g)
{
    paintScreen (g, plot.expanded (6.0f).withLeft (plot.getX() - 34.0f).withBottom (plot.getBottom() + 18.0f));
    g.setFont (font (11.0f));
    for (const auto db : { -12.0f, -6.0f, 0.0f, 6.0f, 12.0f })
    {
        const auto y = pointFor (0, db).y;
        g.setColour (juce::exactlyEqual (db, 0.0f) ? colours::gridStrong : colours::grid);
        g.drawHorizontalLine (juce::roundToInt (y), plot.getX(), plot.getRight());
        const auto zero = juce::exactlyEqual (db, 0.0f);
        if (plot.getHeight() > 70.0f || (plot.getHeight() > 40.0f && std::abs (db) > 6.0f) || zero)
        {
            g.setColour (colours::muted);
            g.drawText ((db > 0.0f ? "+" : db < 0.0f ? juce::String::fromUTF8 ("\xe2\x88\x92") : juce::String()) + juce::String (std::abs (db), 0),
                        juce::Rectangle<float> (plot.getX() - 32.0f, y - 7.0f, 27.0f, 14.0f), juce::Justification::centredRight);
        }
    }
    g.setColour (colours::muted);
    for (int k = 0; k < numBands; ++k)
        g.drawText (bandLabel (k), juce::Rectangle<float> (pointFor (k, 0.0f).x - 16.0f, plot.getBottom() + 2.0f, 32.0f, 14.0f),
                    juce::Justification::centred);

    const auto curve = [&] (const std::array<float, 9>& db) {
        juce::Path p;
        for (int k = 0; k < numBands; ++k)
        {
            const auto pt = pointFor (k, db[static_cast<size_t> (k)]);
            if (k == 0)
                p.startNewSubPath (pt);
            else
                p.lineTo (pt);
        }
        return p;
    };

    // The area between the curve and 0 dB, the curve, and the match as a dashed ghost.
    auto fill = curve (tone);
    fill.lineTo (pointFor (numBands - 1, 0.0f));
    fill.lineTo (pointFor (0, 0.0f));
    fill.closeSubPath();
    g.setColour (accent.withAlpha (0.13f));
    g.fillPath (fill);
    if (tone != toneAtMatch)
    {
        const float dashes[] { 4.0f, 3.0f };
        juce::Path d;
        juce::PathStrokeType (1.4f).createDashedStroke (d, curve (toneAtMatch), dashes, 2);
        g.setColour (accent.withAlpha (0.5f));
        g.fillPath (d);
    }
    strokeGlow (g, curve (tone), accent, 2.0f);

    for (int k = 0; k < numBands; ++k)
    {
        const auto pt = pointFor (k, tone[static_cast<size_t> (k)]);
        const auto hot = k == hoverBand || k == dragBand;
        const auto r = hot ? 6.5f : 5.0f;
        g.setColour (hot ? colours::ink : accent);
        g.fillEllipse (pt.x - r, pt.y - r, 2.0f * r, 2.0f * r);
        g.setColour (colours::screen);
        g.drawEllipse (pt.x - r, pt.y - r, 2.0f * r, 2.0f * r, 1.5f);
    }

    // The band under the mouse, in words.
    const auto band = dragBand >= 0 ? dragBand : hoverBand;
    if (band >= 0)
    {
        static const char* names[] { "63 Hz", "125 Hz", "250 Hz", "500 Hz", "1 kHz", "2 kHz", "4 kHz", "8 kHz", "16 kHz" };
        const auto text = juce::String (names[band]) + "  " + signedDb (tone[static_cast<size_t> (band)]);
        g.setFont (font (12.0f, Weight::semibold));
        const auto w = textWidth (font (12.0f, Weight::semibold), text) + 14.0f;
        const auto box = juce::Rectangle<float> (plot.getRight() - w - 4.0f, plot.getY() + 4.0f, w, 18.0f);
        g.setColour (juce::Colour (0xf21a1b1e));
        g.fillRoundedRectangle (box, 4.0f);
        g.setColour (accent.withAlpha (0.8f));
        g.drawRoundedRectangle (box.reduced (0.5f), 4.0f, 1.0f);
        g.setColour (colours::ink);
        g.drawText (text, box, juce::Justification::centred);
    }
}

void ToneBlock::mouseMove (const juce::MouseEvent& e)
{
    const auto band = bandAt (e.position);
    setTooltip (band >= 0 ? juce::String ("Drag up or down; double-click to return it to the match.") : juce::String());
    setMouseCursor (band >= 0 ? juce::MouseCursor::UpDownResizeCursor : juce::MouseCursor::NormalCursor);
    if (band != hoverBand)
    {
        hoverBand = band;
        repaint();
    }
}

void ToneBlock::mouseExit (const juce::MouseEvent&)
{
    if (hoverBand >= 0)
    {
        hoverBand = -1;
        repaint();
    }
}

void ToneBlock::mouseDown (const juce::MouseEvent& e)
{
    const auto band = bandAt (e.position);
    const auto* p = model != nullptr && band >= 0 ? model->param ("toneBand" + juce::String (band)) : nullptr;
    if (p == nullptr)
        return;
    dragBand = band;
    dragBegun = false;
    dragStartY = e.position.y;
    dragStartValue = dragValue = p->value;
    repaint();
}

void ToneBlock::mouseDrag (const juce::MouseEvent& e)
{
    if (dragBand < 0 || onEdit == nullptr)
        return;
    const auto id = "toneBand" + juce::String (dragBand);
    const auto dbPerPixel = 30.0f / juce::jmax (1.0f, plot.getHeight());
    dragValue = juce::jlimit (-12.0f, 12.0f, dragStartValue + (dragStartY - e.position.y) * dbPerPixel);
    if (! dragBegun)
    {
        onEdit (id, dragStartValue, Gesture::begin);
        dragBegun = true;
    }
    onEdit (id, dragValue, Gesture::drag);
}

void ToneBlock::mouseUp (const juce::MouseEvent&)
{
    if (dragBand >= 0 && dragBegun && onEdit != nullptr)
        onEdit ("toneBand" + juce::String (dragBand), dragValue, Gesture::end);
    dragBand = -1;
    dragBegun = false;
    repaint();
}

void ToneBlock::mouseDoubleClick (const juce::MouseEvent& e)
{
    const auto band = bandAt (e.position);
    const auto id = "toneBand" + juce::String (band);
    const auto* p = model != nullptr && band >= 0 ? model->param (id) : nullptr;
    if (p != nullptr && onEdit != nullptr)
        onEdit (id, p->neutral, Gesture::single);
}

// ------------------------------------------------------------------------------------------- impulse response

ImpulseBlock::ImpulseBlock()
    : Block ("Impulse response, live", "The reverb's answer to a single click, as you hear it now: the direct sound, "
                                       "a few early reflections, then the late reverb dying away.")
{
}

bool ImpulseBlock::update()
{
    const auto& m = *model;
    const auto* extra = m.param ("predelay");     // the Pre-delay control holds back the room, not the direct sound
    const auto direct = juce::jmax (0.0f, m.engine.predelayMs - (extra != nullptr ? extra->value : 0.0f));
    const auto earlyStart = m.engine.predelayMs + m.engine.earlyOnsetMs;
    const auto earlyEnd = earlyStart + m.engine.earlyLengthMs;
    if (m.irWave == wave && m.irReferenceWave == referenceWave && m.irEnvelopeDb == envelopeDb
        && m.irReferenceEnvelopeDb == referenceEnvelopeDb && juce::exactlyEqual (direct, directMs)
        && juce::exactlyEqual (earlyStart, earlyStartMs) && juce::exactlyEqual (earlyEnd, earlyEndMs)
        && juce::exactlyEqual (m.displaySeconds, displaySeconds))
        return false;
    wave = m.irWave;
    referenceWave = m.irReferenceWave;
    envelopeDb = m.irEnvelopeDb;
    referenceEnvelopeDb = m.irReferenceEnvelopeDb;
    directMs = direct;
    earlyStartMs = earlyStart;
    earlyEndMs = earlyEnd;
    displaySeconds = m.displaySeconds;
    return true;
}

void ImpulseBlock::layout (juce::Rectangle<int> r)
{
    plot = r.toFloat().withTrimmedLeft (38.0f).withTrimmedBottom (20.0f).withTrimmedTop (6.0f).withTrimmedRight (8.0f);
}

void ImpulseBlock::paintTitleRow (juce::Graphics& g, juce::Rectangle<float> r)
{
    // Tabs on the right, the active one underlined; the legend to their left.
    const juce::StringArray names { "First 200 ms", "Whole" };
    const auto tabFont = font (12.5f, Weight::semibold);
    auto tabsRow = r.withSizeKeepingCentre (r.getWidth(), 24.0f);
    for (int i = names.size(); --i >= 0;)
        tabAreas[static_cast<size_t> (i)] = tabsRow.removeFromRight (textWidth (tabFont, names[i]) + 22.0f);
    paintTray (g, tabAreas[0].getUnion (tabAreas[1]), 5.0f);
    g.setFont (tabFont);
    for (int i = 0; i < names.size(); ++i)
    {
        const auto t = tabAreas[static_cast<size_t> (i)];
        if (i == view)
            paintKey (g, t.reduced (1.5f), 3.5f, false, false);
        g.setColour (i == view ? colours::ink : colours::muted);
        g.drawText (names[i], t, juce::Justification::centred);
    }
    r.removeFromRight (r.getRight() - tabsRow.getRight() + 18.0f);

    const auto key = [&] (juce::Colour c, float width, const juce::String& text) {
        const auto f = font (12.0f);
        const auto w = textWidth (f, text);
        auto k = r.removeFromRight (w + 26.0f);
        g.setColour (c);
        g.fillRect (juce::Rectangle<float> (k.getX(), k.getCentreY() - width / 2.0f, 16.0f, width));
        g.setColour (colours::muted);
        g.setFont (f);
        g.drawText (text, k.withTrimmedLeft (22.0f), juce::Justification::centredLeft);
        r.removeFromRight (12.0f);
    };
    if (! referenceWave.empty() || ! referenceEnvelopeDb.empty())
        key (colours::ink, 1.2f, "the measured room");
    key (accent, 2.0f, "the reverb");
}

void ImpulseBlock::mouseMove (const juce::MouseEvent& e)
{
    const auto overTab = tabAreas[0].contains (e.position) || tabAreas[1].contains (e.position);
    setMouseCursor (overTab ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
}

void ImpulseBlock::mouseDown (const juce::MouseEvent& e)
{
    for (size_t i = 0; i < tabAreas.size(); ++i)
        if (tabAreas[i].contains (e.position) && view != static_cast<int> (i))
        {
            view = static_cast<int> (i);
            repaint();
        }
}

void ImpulseBlock::paintRegions (juce::Graphics& g, float x0Ms, float spanMs)
{
    const auto xAt = [&] (float ms) { return plot.getX() + plot.getWidth() * juce::jlimit (0.0f, 1.0f, (ms - x0Ms) / spanMs); };
    const auto directStart = xAt (directMs - 0.5f);
    const auto directEnd = juce::jmax (directStart + 3.0f, xAt (juce::jmin (directMs + 2.5f, earlyStartMs)));
    const auto earlyStart = juce::jmax (directEnd, xAt (earlyStartMs));
    const auto earlyEnd = juce::jmax (earlyStart + 2.0f, xAt (earlyEndMs));

    const auto fillSpan = [&] (float a, float b, juce::Colour c) {
        g.setColour (c);
        g.fillRect (juce::Rectangle<float> (a, plot.getY(), juce::jmax (0.0f, b - a), plot.getHeight()));
    };
    fillSpan (directStart, directEnd, colours::direct);
    fillSpan (earlyStart, earlyEnd, colours::early);
    fillSpan (earlyEnd, plot.getRight(), colours::late);

    // Labels along the top, each pushed right of the one before so they never overlap.
    const auto f = font (11.5f, Weight::semibold);
    g.setFont (f);
    float next = plot.getX() + 4.0f;
    const auto label = [&] (float x, const juce::String& text, juce::Colour c) {
        const auto lx = juce::jmax (x + 4.0f, next);
        const auto w = textWidth (f, text);
        if (lx + w > plot.getRight() - 4.0f)
            return;
        g.setColour (c);
        g.drawText (text, juce::Rectangle<float> (lx, plot.getY() + 3.0f, w + 2.0f, 14.0f), juce::Justification::centredLeft);
        next = lx + w + 12.0f;
    };
    label (directStart - 4.0f, "Direct", juce::Colour (0xffd9c36a));
    label (earlyStart, "Early reflections", juce::Colour (0xff7cc7dc));
    label (earlyEnd, "Late reverb", juce::Colour (0xff9fb0d6));
}

void ImpulseBlock::paintContent (juce::Graphics& g)
{
    paintScreen (g, plot.expanded (6.0f).withLeft (plot.getX() - 38.0f).withBottom (plot.getBottom() + 20.0f));
    if (view == 0)
        paintWave (g);
    else
        paintEnvelope (g);
}

void ImpulseBlock::paintWave (juce::Graphics& g)
{
    constexpr float spanMs = 200.0f;
    paintRegions (g, 0.0f, spanMs);

    g.setFont (font (11.0f));
    for (auto ms = 0.0f; ms <= spanMs + 1e-3f; ms += 20.0f)
    {
        const auto x = plot.getX() + plot.getWidth() * ms / spanMs;
        g.setColour (colours::grid.withAlpha (0.8f));
        g.drawVerticalLine (juce::roundToInt (x), plot.getY() + 18.0f, plot.getBottom());
        g.setColour (colours::muted);
        g.drawText (juce::String (juce::roundToInt (ms)) + (ms > spanMs - 1.0f ? " ms" : ""),
                    juce::Rectangle<float> (x - 30.0f, plot.getBottom() + 2.0f, 60.0f, 14.0f), juce::Justification::centred);
    }
    g.setColour (colours::gridStrong);
    g.drawHorizontalLine (juce::roundToInt (plot.getCentreY()), plot.getX(), plot.getRight());
    g.setColour (colours::muted);
    g.drawText ("0", juce::Rectangle<float> (plot.getX() - 32.0f, plot.getCentreY() - 7.0f, 26.0f, 14.0f), juce::Justification::centredRight);

    // Each pixel column shows the lowest and highest sample it covers.
    const auto columns = juce::jmax (1, juce::roundToInt (plot.getWidth()));
    const auto samplesShown = static_cast<int> (spanMs * 48.0f);
    const auto half = (plot.getHeight() - 20.0f) / 2.0f;
    const auto mid = plot.getCentreY() + 9.0f;
    const auto range = [&] (const std::vector<float>& v, int column) {
        const auto a = static_cast<size_t> (column * samplesShown / columns);
        const auto b = juce::jmax (a + 1, static_cast<size_t> ((column + 1) * samplesShown / columns));
        auto lo = 0.0f, hi = 0.0f;
        for (auto n = a; n < b && n < v.size(); ++n)
        {
            lo = juce::jmin (lo, v[n]);
            hi = juce::jmax (hi, v[n]);
        }
        return std::pair<float, float> { lo, hi };
    };

    // A square-root amplitude scale, so the reflections and the tail show beside the direct sound.
    const auto yAt = [&] (float v) {
        const auto c = juce::jlimit (-1.0f, 1.0f, v);
        return mid - half * (c >= 0.0f ? std::sqrt (c) : -std::sqrt (-c));
    };
    const auto columnsOf = [&] (const std::vector<float>& v, juce::Colour colour, float minHeight) {
        g.setColour (colour);
        for (int c = 0; c < columns && ! v.empty(); ++c)
        {
            const auto [lo, hi] = range (v, c);
            const auto top = yAt (hi);
            g.fillRect (juce::Rectangle<float> (plot.getX() + static_cast<float> (c), top, 1.0f, juce::jmax (minHeight, yAt (lo) - top)));
        }
    };
    columnsOf (referenceWave, colours::ink.withAlpha (0.42f), 1.0f);
    columnsOf (wave, accent.withAlpha (0.92f), 1.0f);
    g.setFont (font (11.0f));
    g.setColour (colours::faint);
    g.drawText ("square-root amplitude scale", plot.reduced (6.0f, 4.0f), juce::Justification::bottomRight);
}

void ImpulseBlock::paintEnvelope (juce::Graphics& g)
{
    const auto spanMs = 1000.0f * displaySeconds;
    constexpr float floorDb = -80.0f;
    paintRegions (g, 0.0f, spanMs);

    const auto yAt = [&] (float db) { return plot.getY() + 18.0f + (plot.getHeight() - 18.0f) * juce::jlimit (0.0f, 1.0f, db / floorDb); };
    g.setFont (font (11.0f));
    for (auto db = 0.0f; db >= floorDb - 1e-3f; db -= 20.0f)
    {
        g.setColour (colours::grid.withAlpha (0.8f));
        g.drawHorizontalLine (juce::roundToInt (yAt (db)), plot.getX(), plot.getRight());
        g.setColour (colours::muted);
        g.drawText (db < 0.0f ? juce::String::fromUTF8 ("\xe2\x88\x92") + juce::String (juce::roundToInt (-db)) : juce::String ("0 dB"),
                    juce::Rectangle<float> (plot.getX() - 40.0f, yAt (db) - 7.0f, 34.0f, 14.0f), juce::Justification::centredRight);
    }
    const auto step = niceStep (spanMs, juce::jlimit (4, 10, static_cast<int> (plot.getWidth() / 90.0f)));
    for (auto ms = 0.0f; ms <= spanMs + 1e-3f; ms += step)
    {
        const auto x = plot.getX() + plot.getWidth() * ms / spanMs;
        g.setColour (colours::grid.withAlpha (0.8f));
        g.drawVerticalLine (juce::roundToInt (x), plot.getY() + 18.0f, plot.getBottom());
        g.setColour (colours::muted);
        const auto text = step >= 1000.0f || std::fmod (ms, 1000.0f) < 1e-3f ? juce::String (ms / 1000.0f, 0) + " s"
                                                                              : juce::String (ms / 1000.0f, step < 100.0f ? 2 : 1);
        g.drawText (text, juce::Rectangle<float> (x - 30.0f, plot.getBottom() + 2.0f, 60.0f, 14.0f), juce::Justification::centred);
    }

    const auto curve = [&] (const std::vector<float>& db) {
        juce::Path p;
        // Silence (no finite level) sits on the floor, so the curve stays one piece and can be filled.
        const auto frames = juce::jmin (db.size(), static_cast<size_t> (spanMs));
        for (size_t n = 0; n < frames; ++n)
        {
            const juce::Point<float> pt (plot.getX() + plot.getWidth() * (static_cast<float> (n) + 0.5f) / spanMs,
                                         yAt (std::isfinite (db[n]) ? db[n] : floorDb));
            if (n == 0)
                p.startNewSubPath (pt);
            else
                p.lineTo (pt);
        }
        return p;
    };
    if (envelopeDb.size() > 1)
    {
        const auto p = curve (envelopeDb);
        auto area = p;
        area.lineTo (area.getCurrentPosition().withY (plot.getBottom()));
        area.lineTo (plot.getX(), plot.getBottom());
        area.closeSubPath();
        g.setColour (accent.withAlpha (0.16f));
        g.fillPath (area);
        g.setColour (accent);
        g.strokePath (p, juce::PathStrokeType (1.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    if (referenceEnvelopeDb.size() > 1)
    {
        g.setColour (colours::ink.withAlpha (0.85f));
        g.strokePath (curve (referenceEnvelopeDb), juce::PathStrokeType (1.0f));
    }
}
} // namespace roommatch::ui::engine
