#include "Charts.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <limits>
#include <tuple>
#include <utility>
#include <vector>

#include "Theme.hpp"

namespace roommatch::ui
{
namespace
{
constexpr float titleHeight = 40.0f;
constexpr float sidePad = 16.0f;
constexpr float axisLeft = 42.0f;
constexpr float panelRadius = 8.0f;

constexpr float decayLoHz = 50.0f, decayHiHz = 20000.0f;   // the decay chart's frequency axis

/** Maps a frequency to x on a log axis between lo and hi. */
float logX (float hz, float lo, float hi, juce::Rectangle<float> a)
{
    return a.getX() + a.getWidth() * std::log (hz / lo) / std::log (hi / lo);
}

float linY (float v, float lo, float hi, juce::Rectangle<float> a)
{
    return a.getBottom() - a.getHeight() * (v - lo) / (hi - lo);
}

juce::String hzLabel (float hz)
{
    return hz >= 1000.0f ? juce::String (hz / 1000.0f, hz >= 10000.0f || juce::exactlyEqual (std::fmod (hz, 1000.0f), 0.0f) ? 0 : 1) + "k"
                         : juce::String (juce::roundToInt (hz));
}

/** A decay in the units the parameter texts use: ms below 1 s, else seconds with two decimals. */
juce::String secondsText (float s)
{
    return s < 1.0f ? juce::String (juce::roundToInt (1000.0f * s)) + " ms" : juce::String (s, 2) + " s";
}

float knobHz (int band) { return 62.5f * std::pow (2.0f, static_cast<float> (band)); }
float octaveHz (int octave) { return octave == 0 ? 63.0f : 125.0f * std::pow (2.0f, static_cast<float> (octave - 1)); }

void drawFrequencyGrid (juce::Graphics& g, juce::Rectangle<float> a, float lo, float hi,
                        std::initializer_list<float> marks)
{
    g.setFont (font (11.5f));
    for (const auto hz : marks)
    {
        const auto x = logX (hz, lo, hi, a);
        g.setColour (colours::grid);
        g.drawVerticalLine (juce::roundToInt (x), a.getY(), a.getBottom());
        g.setColour (colours::muted);
        g.drawText (hzLabel (hz), juce::Rectangle<float> (x - 22.0f, a.getBottom() + 4.0f, 44.0f, 14.0f),
                    juce::Justification::centred);
    }
}

void drawValueGrid (juce::Graphics& g, juce::Rectangle<float> a, float lo, float hi, float step,
                    const juce::String& unit, int decimals = -1)
{
    g.setFont (font (11.5f));
    const auto places = decimals >= 0 ? decimals : (std::abs (step - std::round (step)) > 1e-4f ? (step < 0.5f ? 2 : 1) : 0);
    for (auto v = lo; v <= hi + 1e-4f; v += step)
    {
        const auto y = linY (v, lo, hi, a);
        g.setColour (juce::exactlyEqual (v, lo) ? colours::gridStrong : colours::grid);
        g.drawHorizontalLine (juce::roundToInt (y), a.getX(), a.getRight());
        g.setColour (colours::muted);
        g.drawText (juce::String (v, places) + unit, juce::Rectangle<float> (a.getX() - axisLeft - 2.0f, y - 7.0f, axisLeft - 4.0f, 14.0f),
                    juce::Justification::centredRight);
    }
}

void drawTimeAxis (juce::Graphics& g, juce::Rectangle<float> a, float seconds, bool grid)
{
    // Ticks: 20 ms steps for a 100 ms view, else 0.25, 0.5 or 1 s.
    const auto ms = seconds <= 0.2f;
    const auto step = ms ? 0.02f : seconds > 4.5f ? 1.0f : seconds > 1.5f ? 0.5f : 0.25f;
    g.setFont (font (11.5f));
    for (int i = 0;; ++i)
    {
        const auto t = step * static_cast<float> (i);
        if (t > seconds + 1e-4f)
            break;
        const auto x = a.getX() + a.getWidth() * t / seconds;
        if (grid)
        {
            g.setColour (colours::grid);
            g.drawVerticalLine (juce::roundToInt (x), a.getY(), a.getBottom());
        }
        g.setColour (colours::muted);
        const auto text = ms ? juce::String (juce::roundToInt (1000.0f * t)) + " ms"
                             : juce::String (t, step < 0.5f ? 2 : 1) + " s";
        g.drawText (text, juce::Rectangle<float> (x - 24.0f, a.getBottom() + 4.0f, 48.0f, 14.0f), juce::Justification::centred);
    }
}

/** A polyline through the finite points (NaN breaks it), thinned to about one point per pixel. */
juce::Path curvePath (const std::vector<float>& xs, const std::vector<float>& ys, std::size_t count,
                      const std::function<juce::Point<float> (float, float)>& map, float pixels)
{
    juce::Path p;
    const auto n = std::min ({ xs.size(), ys.size(), count });
    const auto stride = std::max<std::size_t> (1, static_cast<std::size_t> (static_cast<float> (n) / juce::jmax (1.0f, pixels)));
    bool started = false;
    for (std::size_t i = 0; i < n; i += stride)
    {
        if (! std::isfinite (ys[i]))
        {
            started = false;
            continue;
        }
        const auto pt = map (xs[i], ys[i]);
        if (! started)
            p.startNewSubPath (pt);
        else
            p.lineTo (pt);
        started = true;
    }
    return p;
}

void strokeCurve (juce::Graphics& g, const juce::Path& p, juce::Colour c, float width, bool dashed = false, bool glow = false)
{
    if (glow && ! dashed)
    {
        strokeGlow (g, p, c, width);
        return;
    }
    // Bevelled joins: as smooth as rounded ones at these widths, and much cheaper on a dense curve.
    g.setColour (c);
    juce::PathStrokeType stroke (width, juce::PathStrokeType::beveled, juce::PathStrokeType::rounded);
    if (dashed)
    {
        const float dashes[] { 5.0f, 4.0f };
        juce::Path d;
        stroke.createDashedStroke (d, p, dashes, 2);
        g.fillPath (d);
    }
    else
    {
        g.strokePath (p, stroke);
    }
}

/** Legend entries drawn from the right edge of `area` leftwards; entries that do not fit are left out. */
struct LegendItem
{
    enum class Mark { line, dashed, ring, dot, handle };
    Mark mark;
    juce::Colour colour;
    juce::String text;
};

void drawLegend (juce::Graphics& g, juce::Rectangle<float> area, std::initializer_list<LegendItem> items)
{
    const auto f = font (12.5f);
    std::vector<LegendItem> list (items);
    float total = 0.0f;
    std::vector<float> widths;
    for (const auto& it : list)
    {
        widths.push_back (24.0f + textWidth (f, it.text) + 14.0f);
        total += widths.back();
    }
    if (total > area.getWidth())     // all or nothing: half a legend misleads
        return;
    auto r = area.withTrimmedLeft (area.getWidth() - total);
    g.setFont (f);
    for (size_t i = 0; i < list.size(); ++i)
    {
        auto cell = r.removeFromLeft (widths[i]);
        const auto mark = cell.removeFromLeft (20.0f);
        const auto c = mark.getCentre();
        g.setColour (list[i].colour);
        switch (list[i].mark)
        {
            case LegendItem::Mark::line: g.fillRoundedRectangle (mark.withSizeKeepingCentre (16.0f, 2.5f), 1.0f); break;
            case LegendItem::Mark::dashed:
                g.fillRect (mark.withSizeKeepingCentre (16.0f, 2.0f).withWidth (6.0f));
                g.fillRect (mark.withSizeKeepingCentre (16.0f, 2.0f).withTrimmedLeft (10.0f));
                break;
            case LegendItem::Mark::ring: g.drawEllipse (c.x - 4.5f, c.y - 4.5f, 9.0f, 9.0f, 1.6f); break;
            case LegendItem::Mark::dot: g.fillEllipse (c.x - 3.5f, c.y - 3.5f, 7.0f, 7.0f); break;
            case LegendItem::Mark::handle:
                g.setColour (list[i].colour.withAlpha (0.35f));
                g.fillEllipse (c.x - 6.0f, c.y - 6.0f, 12.0f, 12.0f);
                g.setColour (list[i].colour);
                g.drawEllipse (c.x - 5.0f, c.y - 5.0f, 10.0f, 10.0f, 2.0f);
                break;
        }
        cell.removeFromLeft (4.0f);
        g.setColour (colours::muted);
        g.drawText (list[i].text, cell, juce::Justification::centredLeft, false);
    }
}

void drawEmpty (juce::Graphics& g, juce::Rectangle<float> a, const juce::String& text)
{
    g.setColour (colours::faint);
    g.setFont (font (13.0f));
    g.drawText (text, a, juce::Justification::centred, true);
}

/** A right-aligned line of muted text in a title row (a note in place of a legend), if it fits. */
void drawNote (juce::Graphics& g, juce::Rectangle<float> area, const juce::String& text)
{
    const auto f = font (12.5f);
    if (textWidth (f, text) > area.getWidth())
        return;
    g.setFont (f);
    g.setColour (colours::muted);
    g.drawText (text, area, juce::Justification::centredRight, false);
}

/** The decay chart's chip: how much longer (red) or shorter (blue) the reverb rings than the reference, in %; a dash
    where either is not measured. */
void drawPercentChip (juce::Graphics& g, juce::Rectangle<float> cell, float reference, float measured)
{
    if (! std::isfinite (reference) || ! std::isfinite (measured) || reference <= 0.0f)
    {
        g.setColour (colours::faint);
        g.drawText (juce::String::fromUTF8 ("\xe2\x80\x93"), cell, juce::Justification::centred);
        return;
    }
    const auto pct = 100.0f * (measured / reference - 1.0f);
    const auto c = pct >= 0.0f ? colours::longer : colours::shorter;
    g.setColour (c.withAlpha (juce::jlimit (0.14f, 0.8f, std::abs (pct) / 40.0f)));
    g.fillRoundedRectangle (cell, 4.0f);
    g.setColour (colours::ink);
    g.drawText ((pct >= 0.0f ? "+" : "") + juce::String (juce::roundToInt (pct)) + "%", cell, juce::Justification::centred);
}

juce::String bandName (int band)
{
    static const char* const names[] { "63 Hz", "125 Hz", "250 Hz", "500 Hz", "1 kHz", "2 kHz", "4 kHz", "8 kHz", "16 kHz" };
    return names[juce::jlimit (0, 8, band)];
}
} // namespace

// ------------------------------------------------------------------------------------------- ChartPanel

juce::StringArray tuneViewTabs()
{
    return { "Spectrum", "Decay per band", "Relief" };
}

ChartPanel::ChartPanel (juce::String t, juce::StringArray tb, int active)
    : activeTab (active), title (std::move (t)), tabs (std::move (tb))
{
    setOpaque (true);
}

void ChartPanel::setModel (const ViewModel* m)
{
    model = m;
    repaint();
}

void ChartPanel::setActiveTab (int index)
{
    if (index == activeTab || ! juce::isPositiveAndBelow (index, tabs.size()))
        return;
    activeTab = index;
    activeTabChanged();
    repaint();
}

void ChartPanel::setModes (juce::StringArray m, int active)
{
    modes = std::move (m);
    activeMode = juce::jlimit (0, juce::jmax (0, modes.size() - 1), active);
    repaint();
}

void ChartPanel::setActiveMode (int index)
{
    if (index == activeMode || ! juce::isPositiveAndBelow (index, modes.size()))
        return;
    activeMode = index;
    activeModeChanged();
    repaint();
}

juce::Rectangle<float> ChartPanel::screenArea() const
{
    return getLocalBounds().toFloat().withTrimmedTop (titleHeight).reduced (10.0f, 0.0f).withTrimmedBottom (11.0f);
}

juce::Rectangle<float> ChartPanel::plotArea() const
{
    return screenArea().withTrimmedLeft (6.0f + axisLeft).withTrimmedRight (14.0f).withTrimmedTop (14.0f)
        .withTrimmedBottom (axisBottom + 10.0f);
}

juce::Rectangle<float> ChartPanel::tabBounds (int index) const
{
    // Small segmented tabs, right-aligned in the title row.
    const auto f = font (12.5f, Weight::semibold);
    auto row = getLocalBounds().toFloat().removeFromTop (titleHeight).reduced (sidePad - 4.0f, 8.0f);
    for (int i = tabs.size(); --i >= 0;)
    {
        const auto r = row.removeFromRight (textWidth (f, tabs[i]) + 20.0f);
        if (i == index)
            return r;
    }
    return {};
}

juce::Rectangle<float> ChartPanel::modeBounds (int index) const
{
    // The same segments, right-aligned left of the tabs with a gap.
    const auto f = font (12.5f, Weight::semibold);
    auto row = getLocalBounds().toFloat().removeFromTop (titleHeight).reduced (sidePad - 4.0f, 8.0f);
    if (! tabs.isEmpty())
        row.setRight (tabBounds (0).getX() - 14.0f);
    for (int i = modes.size(); --i >= 0;)
    {
        const auto r = row.removeFromRight (textWidth (f, modes[i]) + 20.0f);
        if (i == index)
            return r;
    }
    return {};
}

int ChartPanel::tabAt (juce::Point<float> p) const
{
    for (int i = 0; i < tabs.size(); ++i)
        if (tabBounds (i).contains (p))
            return i;
    return -1;
}

int ChartPanel::modeAt (juce::Point<float> p) const
{
    for (int i = 0; i < modes.size(); ++i)
        if (modeBounds (i).contains (p))
            return i;
    return -1;
}

void ChartPanel::paint (juce::Graphics& g)
{
    g.fillAll (colours::background);   // the corners: the panel is opaque so a repaint stops here
    auto bounds = getLocalBounds().toFloat();
    paintModule (g, bounds.withTrimmedBottom (1.0f), panelRadius);

    auto header = bounds.removeFromTop (titleHeight).reduced (sidePad, 0.0f);
    const auto titleText = title.toUpperCase();
    const auto titleW = textWidth (labelFont (12.5f), titleText) + 4.0f;
    paintSectionTitle (g, titleText, header.removeFromLeft (titleW), colours::ink.withAlpha (0.86f), false, 12.5f);

    auto legend = header.withTrimmedLeft (16.0f);
    const auto paintSegments = [&] (const juce::StringArray& labels, int active, int hovered,
                                    const std::function<juce::Rectangle<float> (int)>& segment) {
        if (labels.isEmpty())
            return;
        const auto all = segment (0).getUnion (segment (labels.size() - 1));
        legend = legend.withRight (juce::jmin (legend.getRight(), all.getX() - 16.0f));
        paintTray (g, all, 5.0f);
        for (int i = 0; i < labels.size(); ++i)
        {
            const auto r = segment (i);
            const auto on = i == active;
            if (on)
                paintKey (g, r.reduced (1.5f), 3.5f, false, false);
            g.setColour (on || i == hovered ? colours::ink : colours::muted);
            g.setFont (font (12.5f, Weight::semibold));
            g.drawText (labels[i], r, juce::Justification::centred);
        }
    };
    paintSegments (tabs, activeTab, hoveredTab, [this] (int i) { return tabBounds (i); });
    paintSegments (modes, activeMode, hoveredMode, [this] (int i) { return modeBounds (i); });

    paintScreen (g, screenArea());
    if (model != nullptr)
    {
        if (legend.getWidth() > 40.0f)
            paintLegend (g, legend);
        paintPlot (g, plotArea());
    }
}

void ChartPanel::paintLegend (juce::Graphics& g, juce::Rectangle<float> area)
{
    juce::ignoreUnused (g, area);
}

void ChartPanel::mouseMove (const juce::MouseEvent& e)
{
    const auto t = tabAt (e.position), m = modeAt (e.position);
    if (t != hoveredTab || m != hoveredMode)
    {
        hoveredTab = t;
        hoveredMode = m;
        setMouseCursor (t >= 0 || m >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
        repaint (getLocalBounds().removeFromTop (static_cast<int> (titleHeight)));
    }
}

void ChartPanel::mouseExit (const juce::MouseEvent&)
{
    if (hoveredTab >= 0 || hoveredMode >= 0)
    {
        hoveredTab = hoveredMode = -1;
        repaint (getLocalBounds().removeFromTop (static_cast<int> (titleHeight)));
    }
}

void ChartPanel::mouseDown (const juce::MouseEvent& e)
{
    if (const auto m = modeAt (e.position); m >= 0)
    {
        setActiveMode (m);
        return;
    }
    const auto t = tabAt (e.position);
    if (t >= 0 && t != activeTab)
    {
        setActiveTab (t);
        if (onTabChange != nullptr)
            onTabChange (t);
    }
}

// ------------------------------------------------------------------------------------------- decay

DecayChart::DecayChart() : ChartPanel ("Decay time per octave")
{
    axisBottom = 0.0f;
}

DecayChart::Layout DecayChart::layout() const
{
    Layout l;
    auto a = plotArea();
    l.strip = a.removeFromBottom (26.0f);
    a.removeFromBottom (24.0f);     // the frequency labels
    l.curves = a;
    return l;
}

float DecayChart::axisTop() const
{
    if (dragging >= 0)
        return frozenTop;
    float most = 0.5f;
    if (model != nullptr)
    {
        for (const auto v : model->decayKnob)
            if (std::isfinite (v))
                most = juce::jmax (most, v);
        for (const auto v : model->decayReference)
            if (std::isfinite (v))
                most = juce::jmax (most, v);
        for (const auto v : model->decayMeasured)
            if (std::isfinite (v))
                most = juce::jmax (most, v);
    }
    // Headroom of about 15 %, rounded up to a quarter, half or whole second.
    const auto want = most * 1.15f;
    const auto unit = want > 6.0f ? 1.0f : want > 2.5f ? 0.5f : 0.25f;
    return std::ceil (want / unit) * unit;
}

float DecayChart::knobSeconds (int band) const
{
    if (band == dragging && dragBegun)
        return dragSeconds;
    if (hasShown)
        return shown[static_cast<size_t> (band)];
    return model != nullptr ? model->decayKnob[static_cast<size_t> (band)] : 0.0f;
}

void DecayChart::timerCallback()
{
    // Each tick closes a quarter of the distance (60 Hz: about 0.2 s to settle); a drag or a finished glide snaps.
    if (model == nullptr)
    {
        stopTimer();
        return;
    }
    bool moving = false;
    for (size_t k = 0; k < shown.size(); ++k)
    {
        const auto target = model->decayKnob[k];
        if (dragging >= 0 || ! std::isfinite (target) || ! std::isfinite (shown[k]) || std::abs (target - shown[k]) <= 0.002f * juce::jmax (0.05f, target))
            shown[k] = target;
        else
        {
            shown[k] += 0.25f * (target - shown[k]);
            moving = true;
        }
    }
    if (! moving)
        stopTimer();
    repaint();
}

juce::String DecayChart::getTooltip()
{
    if (model == nullptr || dragging >= 0)
        return {};
    if (hovered >= 0)
        return bandName (hovered) + " decay: drag up or down to change how long this octave rings (hold Shift for fine "
                                    "steps). Double-click to return it to the match.";
    if (! plotArea().contains (getMouseXYRelative().toFloat()))
        return {};
    return "Decay time per octave: how long each octave takes to fade by 60 dB. Rings: the reference, measured. Dots: "
           "the reverb, measured. Drag a point to change that octave; the strip below says how much longer (red) or "
           "shorter (blue) each octave rings than the reference.";
}

int DecayChart::bandAt (juce::Point<float> p) const
{
    if (model == nullptr)
        return -1;
    const auto l = layout();
    // A band owns the column within half an octave of its centre, over the whole height of the plot.
    if (p.y < l.curves.getY() - 12.0f || p.y > l.curves.getBottom() + 12.0f)
        return -1;
    const auto octave = l.curves.getWidth() / std::log2 (decayHiHz / decayLoHz);
    for (int k = 0; k < 9; ++k)
        if (std::abs (p.x - logX (knobHz (k), decayLoHz, decayHiHz, l.curves)) <= 0.5f * octave
            && model->param ("decayBand" + juce::String (k)) != nullptr)
            return k;
    return -1;
}

void DecayChart::setHovered (int band)
{
    if (band == hovered)
        return;
    hovered = band;
    setMouseCursor (band >= 0 ? juce::MouseCursor::UpDownResizeCursor : juce::MouseCursor::NormalCursor);
    repaint();
}

void DecayChart::mouseMove (const juce::MouseEvent& e)
{
    ChartPanel::mouseMove (e);
    setHovered (bandAt (e.position));
}

void DecayChart::mouseExit (const juce::MouseEvent& e)
{
    ChartPanel::mouseExit (e);
    if (dragging < 0)
        setHovered (-1);
}

void DecayChart::mouseDown (const juce::MouseEvent& e)
{
    const auto band = bandAt (e.position);
    if (band < 0 || e.mods.isPopupMenu())
    {
        ChartPanel::mouseDown (e);
        return;
    }
    if (onBandPicked != nullptr)
        onBandPicked (band);
    const auto* p = model->param ("decayBand" + juce::String (band));
    const auto seconds = model->decayKnob[static_cast<size_t> (band)];
    if (p == nullptr || ! (seconds > 0.0f) || ! (p->value > 0.0f))
        return;
    frozenTop = axisTop();
    dragging = band;
    for (size_t k = 0; k < shown.size(); ++k)
        shown[k] = model->decayKnob[k];
    hasShown = true;
    dragBegun = false;
    startFactor = lastFactor = p->value;
    startSeconds = dragSeconds = anchorSeconds = seconds;
    anchorY = e.position.y;
    fine = e.mods.isShiftDown();
}

void DecayChart::mouseDrag (const juce::MouseEvent& e)
{
    if (dragging < 0 || model == nullptr)
        return;
    const auto id = "decayBand" + juce::String (dragging);
    const auto* p = model->param (id);
    if (p == nullptr)
        return;
    if (! dragBegun)
    {
        // The gesture starts with the first movement, so a click or a double-click leaves no undo step.
        if (e.getDistanceFromDragStart() < 2)
            return;
        dragBegun = true;
        if (onEdit != nullptr)
            onEdit (id, startFactor, Gesture::begin);
    }

    // Shift gives a quarter of the travel; changing it mid-drag re-anchors so the handle does not jump.
    if (e.mods.isShiftDown() != fine)
    {
        fine = e.mods.isShiftDown();
        anchorY = e.position.y;
        anchorSeconds = dragSeconds;
    }
    const auto secondsPerPixel = frozenTop / juce::jmax (1.0f, layout().curves.getHeight());
    const auto wanted = juce::jmax (0.01f, anchorSeconds + (anchorY - e.position.y) * secondsPerPixel * (fine ? 0.25f : 1.0f));
    const auto factor = juce::jlimit (p->lo, p->hi, startFactor * wanted / startSeconds);
    dragSeconds = startSeconds * factor / startFactor;
    if (! juce::exactlyEqual (factor, lastFactor))
    {
        lastFactor = factor;
        if (onEdit != nullptr)
            onEdit (id, factor, Gesture::drag);
    }
    repaint();
}

void DecayChart::mouseUp (const juce::MouseEvent& e)
{
    if (dragging < 0)
        return;
    if (dragBegun && onEdit != nullptr)
        onEdit ("decayBand" + juce::String (dragging), lastFactor, Gesture::end);
    dragging = -1;
    dragBegun = false;
    setHovered (bandAt (e.position));
    repaint();
}

void DecayChart::mouseDoubleClick (const juce::MouseEvent& e)
{
    const auto band = bandAt (e.position);
    if (band >= 0 && onResetParameter != nullptr)
        onResetParameter ("decayBand" + juce::String (band));
}

void DecayChart::paintLegend (juce::Graphics& g, juce::Rectangle<float> area)
{
    const auto accent = accentFor (*model);
    drawLegend (g, area, { { LegendItem::Mark::ring, colours::ink, "Reference" },
                           { LegendItem::Mark::dot, accent, "Reverb, measured" },
                           { LegendItem::Mark::handle, accent, "Setting (drag)" } });
}

void DecayChart::paintPlot (juce::Graphics& g, juce::Rectangle<float>)
{
    const auto& m = *model;
    if (! hasShown || ! isShowing())     // off screen (a snapshot, a hidden page): no glide
    {
        shown = m.decayKnob;
        hasShown = true;
    }
    else if (dragging < 0 && ! isTimerRunning() && std::memcmp (shown.data(), m.decayKnob.data(), sizeof (float) * shown.size()) != 0)
        startTimerHz (60);
    const auto accent = accentFor (m);
    const auto l = layout();
    const auto a = l.curves;
    const auto top = axisTop();
    // The finest of 0.25, 0.5, 1 or 2 s that leaves at least 40 px between grid lines.
    auto step = 0.25f;
    while (step < 2.0f && a.getHeight() * step / top < 40.0f)
        step *= 2.0f;
    const auto lo = decayLoHz, hi = decayHiHz;

    // The hovered or dragged band's column.
    const auto active = dragging >= 0 ? dragging : hovered;
    const auto octave = a.getWidth() / std::log2 (hi / lo);
    if (active >= 0)
    {
        const auto x = logX (knobHz (active), lo, hi, a);
        g.setColour (accent.withAlpha (0.07f));
        g.fillRoundedRectangle (juce::Rectangle<float> (x - 0.5f * octave, a.getY(), octave, a.getHeight()), 4.0f);
    }

    drawFrequencyGrid (g, a, lo, hi, { 63.0f, 125.0f, 250.0f, 500.0f, 1000.0f, 2000.0f, 4000.0f, 8000.0f, 16000.0f });
    drawValueGrid (g, a, 0.0f, top, step, " s");

    const auto at = [&] (float hz, float s) { return juce::Point<float> (logX (hz, lo, hi, a), linY (s, 0.0f, top, a)); };
    std::array<juce::Point<float>, 9> handle {};
    for (int k = 0; k < 9; ++k)
        handle[static_cast<size_t> (k)] = at (knobHz (k), knobSeconds (k));

    // Curves and points stay inside the plot (the axis is frozen during a drag, so a value can pass its top).
    g.saveState();
    g.reduceClipRegion (a.expanded (10.0f).toNearestInt());

    // The match as a dashed line once the bands differ from it.
    bool edited = false;
    for (size_t k = 0; k < 9; ++k)
        edited = edited || std::abs (m.decayKnobAtMatch[k] - knobSeconds (static_cast<int> (k))) > 1e-4f * juce::jmax (1.0f, m.decayKnobAtMatch[k]);
    if (edited)
    {
        juce::Path ghost;
        for (int k = 0; k < 9; ++k)
        {
            const auto pt = at (knobHz (k), m.decayKnobAtMatch[static_cast<size_t> (k)]);
            k == 0 ? ghost.startNewSubPath (pt) : ghost.lineTo (pt);
        }
        strokeCurve (g, ghost, colours::muted.withAlpha (0.8f), 1.4f, true);
    }

    // The setting: a line through the handles with a soft fill under it.
    juce::Path line;
    for (size_t k = 0; k < 9; ++k)
        k == 0 ? line.startNewSubPath (handle[k]) : line.lineTo (handle[k]);
    auto fill = line;
    fill.lineTo (handle[8].x, a.getBottom());
    fill.lineTo (handle[0].x, a.getBottom());
    fill.closeSubPath();
    g.setGradientFill (juce::ColourGradient (accent.withAlpha (0.2f), 0.0f, a.getY(), accent.withAlpha (0.02f), 0.0f, a.getBottom(), false));
    g.fillPath (fill);
    strokeCurve (g, line, accent, 2.4f, false, true);

    // Measured: the reference (rings) and the reverb (dots).
    for (int k = 0; k < 8; ++k)
    {
        const auto ref = m.decayReference[static_cast<size_t> (k)], meas = m.decayMeasured[static_cast<size_t> (k)];
        if (std::isfinite (ref))
        {
            const auto p = at (octaveHz (k), ref);
            g.setColour (colours::ink);
            g.drawEllipse (p.x - 5.0f, p.y - 5.0f, 10.0f, 10.0f, 1.7f);
        }
        if (std::isfinite (meas))
        {
            const auto p = at (octaveHz (k), meas);
            g.setColour (colours::screen);
            g.fillEllipse (p.x - 4.5f, p.y - 4.5f, 9.0f, 9.0f);
            g.setColour (accent);
            g.fillEllipse (p.x - 3.2f, p.y - 3.2f, 6.4f, 6.4f);
        }
    }

    // The handles, the active one larger and filled.
    for (int k = 0; k < 9; ++k)
    {
        const auto p = handle[static_cast<size_t> (k)];
        const auto on = k == active;
        const auto r = on ? 8.5f : 7.0f;
        g.setColour (colours::screen);
        g.fillEllipse (p.x - r, p.y - r, 2.0f * r, 2.0f * r);
        g.setColour (on ? accent : accent.withAlpha (0.35f));
        g.fillEllipse (p.x - r, p.y - r, 2.0f * r, 2.0f * r);
        g.setColour (on ? colours::ink : accent);
        g.drawEllipse (p.x - r + 1.0f, p.y - r + 1.0f, 2.0f * r - 2.0f, 2.0f * r - 2.0f, 2.0f);
    }
    g.restoreState();

    // How much longer (red) or shorter (blue) than the reference each octave rings.
    g.setFont (font (11.5f));
    g.setColour (colours::muted);
    g.drawText ("vs ref.", juce::Rectangle<float> (l.strip.getX() - axisLeft - 2.0f, l.strip.getY(), axisLeft - 4.0f, l.strip.getHeight()),
                juce::Justification::centredRight);
    const auto cellW = juce::jmin (48.0f, 0.86f * octave);
    for (int k = 0; k < 8; ++k)
    {
        const auto ref = m.decayReference[static_cast<size_t> (k)], meas = m.decayMeasured[static_cast<size_t> (k)];
        const auto x = logX (octaveHz (k), lo, hi, a);
        const auto cell = juce::Rectangle<float> (x - 0.5f * cellW, l.strip.getY(), cellW, l.strip.getHeight()).reduced (0.0f, 3.0f);
        drawPercentChip (g, cell, ref, meas);
    }

    // The value of the hovered or dragged band, in a bubble above its handle.
    if (active >= 0)
    {
        const auto id = "decayBand" + juce::String (active);
        const auto* p = m.param (id);
        const auto value = active == dragging && dragBegun ? secondsText (dragSeconds) : p != nullptr ? p->text : juce::String();
        const auto label = bandName (active);
        const auto fv = font (14.0f, Weight::semibold), fl = font (12.5f);
        const auto w = textWidth (fv, value) + textWidth (fl, label) + 30.0f;
        const auto pt = handle[static_cast<size_t> (active)];
        auto bubble = juce::Rectangle<float> (w, 26.0f).withCentre ({ pt.x, pt.y - 26.0f });
        if (bubble.getY() < a.getY() - 4.0f)
            bubble.setY (pt.y + 14.0f);
        bubble.setX (juce::jlimit (a.getX(), a.getRight() - w, bubble.getX()));
        g.setColour (juce::Colour (0xf21a1b1e));
        g.fillRoundedRectangle (bubble, 4.0f);
        g.setColour (accent.withAlpha (0.8f));
        g.drawRoundedRectangle (bubble.reduced (0.5f), 4.0f, 1.0f);
        auto inner = bubble.reduced (10.0f, 0.0f);
        g.setColour (colours::muted);
        g.setFont (fl);
        g.drawText (label, inner.removeFromLeft (textWidth (fl, label) + 8.0f), juce::Justification::centredLeft);
        g.setColour (colours::ink);
        g.setFont (fv);
        g.drawText (value, inner, juce::Justification::centredLeft);
    }
}

// ------------------------------------------------------------------------------------------- energy

EnergyChart::EnergyChart() : ChartPanel ("Energy decay", { "Curve", "First 100 ms" }) {}

void EnergyChart::paintLegend (juce::Graphics& g, juce::Rectangle<float> area)
{
    drawLegend (g, area, { { LegendItem::Mark::line, colours::ink, "Reference" },
                           { LegendItem::Mark::line, accentFor (*model), "Reverb" } });
}

void EnergyChart::paintPlot (juce::Graphics& g, juce::Rectangle<float> a)
{
    const auto& m = *model;
    if (m.edcTimeSec.size() < 2)
    {
        drawEmpty (g, a, "Waiting for the analysis");
        return;
    }
    const auto accent = accentFor (m);
    const auto early = activeTab == 1;
    const auto tEnd = early ? 0.1f : juce::jmax (0.1f, juce::jmin (m.displaySeconds, m.edcTimeSec.back()));
    const auto shown = static_cast<size_t> (std::upper_bound (m.edcTimeSec.begin(), m.edcTimeSec.end(), tEnd) - m.edcTimeSec.begin());

    // The whole curve spans -70..0 dB; the first 100 ms zooms in to the range the curves cover there.
    float lo = -70.0f;
    if (early)
    {
        float least = 0.0f;
        for (size_t i = 0; i < shown; ++i)
            for (const auto* v : { &m.edcReferenceDb, &m.edcMatchDb })
                if (i < v->size() && std::isfinite ((*v)[i]))
                    least = juce::jmin (least, (*v)[i]);
        lo = juce::jlimit (-70.0f, -20.0f, std::floor ((least - 3.0f) / 10.0f) * 10.0f);
    }
    constexpr float hi = 0.0f;

    drawValueGrid (g, a, lo, hi, 10.0f, " dB");
    drawTimeAxis (g, a, tEnd, true);

    const auto map = [&] (float t, float db) { return juce::Point<float> (a.getX() + a.getWidth() * t / tEnd,
                                                                          linY (juce::jlimit (lo, hi, db), lo, hi, a)); };
    strokeCurve (g, curvePath (m.edcTimeSec, m.edcReferenceDb, shown, map, a.getWidth()), colours::ink, 1.8f);
    strokeCurve (g, curvePath (m.edcTimeSec, m.edcMatchDb, shown, map, a.getWidth()), accent, 2.0f, false, true);

    if (m.noiseFloorSec > 0.0f && m.noiseFloorSec < tEnd)
    {
        const auto x = a.getX() + a.getWidth() * m.noiseFloorSec / tEnd;
        juce::Path line;
        line.startNewSubPath (x, a.getY());
        line.lineTo (x, a.getBottom());
        strokeCurve (g, line, colours::muted, 1.0f, true);
        g.setFont (font (11.5f));
        const auto right = x + 90.0f < a.getRight();
        g.drawText ("noise floor", juce::Rectangle<float> (right ? x + 5.0f : x - 85.0f, a.getY() + 2.0f, 80.0f, 14.0f),
                    right ? juce::Justification::centredLeft : juce::Justification::centredRight);
    }
}

// ------------------------------------------------------------------------------------------- tone

namespace
{
/** A level change with its sign (a true minus): "+2.1 dB", "−12 dB"; one decimal under 10 dB. */
juce::String levelText (float db)
{
    const auto magnitude = std::abs (db);
    const auto rounded = magnitude < 9.95f ? juce::String (magnitude, 1) : juce::String (juce::roundToInt (magnitude));
    const auto zero = rounded == "0.0";
    return (zero ? juce::String() : db > 0.0f ? juce::String ("+") : juce::String::fromUTF8 ("\xe2\x88\x92")) + rounded + " dB";
}
} // namespace

ToneChart::ToneChart() : ChartPanel ("Tone EQ")
{
    axisBottom = 0.0f;
}

ToneChart::Layout ToneChart::layout() const
{
    // The same rows as the decay chart's, so the two line up side by side.
    Layout l;
    auto a = plotArea();
    l.strip = a.removeFromBottom (26.0f);
    a.removeFromBottom (24.0f);     // the frequency labels
    l.curves = a;
    return l;
}

float ToneChart::axisRange() const
{
    if (dragging >= 0)
        return frozenRange;
    // At least ±15 dB (the trims' ±12 with room), else what is drawn with a little headroom, in 6 dB steps.
    float most = 0.0f;
    if (model != nullptr)
        for (size_t k = 0; k < 9; ++k)
            for (const auto v : { model->engine.toneDb[k], model->engine.toneDbAtMatch[k], model->toneForReferenceDb[k] })
                if (std::isfinite (v))
                    most = juce::jmax (most, std::abs (v));
    return juce::jmax (15.0f, 6.0f * std::ceil (most * 1.1f / 6.0f));
}

float ToneChart::pointDb (int band) const
{
    if (band == dragging && dragBegun)
        return startDb + lastTrim - startTrim;
    return model != nullptr ? model->engine.toneDb[static_cast<size_t> (band)] : 0.0f;
}

juce::String ToneChart::getTooltip()
{
    if (model == nullptr || dragging >= 0)
        return {};
    if (hovered >= 0)
    {
        const auto* p = model->param ("toneBand" + juce::String (hovered));
        return (p != nullptr && p->tooltip.isNotEmpty() ? p->tooltip + " " : juce::String())
               + "Drag up or down (hold Shift for fine steps); double-click to return it to the match.";
    }
    const auto mouse = getMouseXYRelative().toFloat();
    if (const auto chip = chipAt (mouse); chip >= 0)
    {
        const auto d = model->toneVsReferenceDb[static_cast<size_t> (chip)];
        if (! std::isfinite (d))
            return "No reference level to compare with here (a voice recording has none).";
        return bandName (chip) + ": the reverb is " + juce::String (std::abs (d), 1) + (d >= 0.0f ? " dB louder" : " dB quieter")
               + " than the reference in this octave, after the direct sound (the two spectra aligned on their average "
                 "level). Drag its point onto the ring to match it.";
    }
    if (! plotArea().contains (mouse))
        return {};
    return "Tone EQ: lifts or cuts each octave of the early reflections and the tail (not the direct sound). Rings: "
           "where each point would bring its octave to the reference's level. Drag a point to change that octave; the "
           "strip below says how much louder (red) or quieter (blue) than the reference each octave is.";
}

int ToneChart::bandAt (juce::Point<float> p) const
{
    if (model == nullptr)
        return -1;
    const auto l = layout();
    if (p.y < l.curves.getY() - 12.0f || p.y > l.curves.getBottom() + 12.0f)
        return -1;
    const auto octave = l.curves.getWidth() / std::log2 (decayHiHz / decayLoHz);
    for (int k = 0; k < 9; ++k)
        if (std::abs (p.x - logX (knobHz (k), decayLoHz, decayHiHz, l.curves)) <= 0.5f * octave
            && model->param ("toneBand" + juce::String (k)) != nullptr)
            return k;
    return -1;
}

int ToneChart::chipAt (juce::Point<float> p) const
{
    const auto l = layout();
    if (! l.strip.contains (p))
        return -1;
    const auto octave = l.curves.getWidth() / std::log2 (decayHiHz / decayLoHz);
    for (int k = 0; k < 9; ++k)
        if (std::abs (p.x - logX (knobHz (k), decayLoHz, decayHiHz, l.curves)) <= 0.5f * octave)
            return k;
    return -1;
}

void ToneChart::setHovered (int band)
{
    if (band == hovered)
        return;
    hovered = band;
    setMouseCursor (band >= 0 ? juce::MouseCursor::UpDownResizeCursor : juce::MouseCursor::NormalCursor);
    repaint();
}

void ToneChart::mouseMove (const juce::MouseEvent& e)
{
    ChartPanel::mouseMove (e);
    setHovered (bandAt (e.position));
}

void ToneChart::mouseExit (const juce::MouseEvent& e)
{
    ChartPanel::mouseExit (e);
    if (dragging < 0)
        setHovered (-1);
}

void ToneChart::mouseDown (const juce::MouseEvent& e)
{
    const auto band = bandAt (e.position);
    if (band < 0 || e.mods.isPopupMenu())
    {
        ChartPanel::mouseDown (e);
        return;
    }
    const auto* p = model->param ("toneBand" + juce::String (band));
    if (p == nullptr)
        return;
    frozenRange = axisRange();
    dragging = band;
    dragBegun = false;
    startTrim = lastTrim = anchorTrim = p->value;
    startDb = model->engine.toneDb[static_cast<size_t> (band)];
    anchorY = e.position.y;
    fine = e.mods.isShiftDown();
}

void ToneChart::mouseDrag (const juce::MouseEvent& e)
{
    if (dragging < 0 || model == nullptr)
        return;
    const auto id = "toneBand" + juce::String (dragging);
    const auto* p = model->param (id);
    if (p == nullptr)
        return;
    if (! dragBegun)
    {
        // The gesture starts with the first movement, so a click or a double-click leaves no undo step.
        if (e.getDistanceFromDragStart() < 2)
            return;
        dragBegun = true;
        if (onEdit != nullptr)
            onEdit (id, startTrim, Gesture::begin);
    }

    // Shift gives a quarter of the travel; changing it mid-drag re-anchors so the point does not jump.
    if (e.mods.isShiftDown() != fine)
    {
        fine = e.mods.isShiftDown();
        anchorY = e.position.y;
        anchorTrim = lastTrim;
    }
    const auto dbPerPixel = 2.0f * frozenRange / juce::jmax (1.0f, layout().curves.getHeight());
    const auto trim = juce::jlimit (p->lo, p->hi, anchorTrim + (anchorY - e.position.y) * dbPerPixel * (fine ? 0.25f : 1.0f));
    if (! juce::exactlyEqual (trim, lastTrim))
    {
        lastTrim = trim;
        if (onEdit != nullptr)
            onEdit (id, trim, Gesture::drag);
    }
    repaint();
}

void ToneChart::mouseUp (const juce::MouseEvent& e)
{
    if (dragging < 0)
        return;
    if (dragBegun && onEdit != nullptr)
        onEdit ("toneBand" + juce::String (dragging), lastTrim, Gesture::end);
    dragging = -1;
    dragBegun = false;
    setHovered (bandAt (e.position));
    repaint();
}

void ToneChart::mouseDoubleClick (const juce::MouseEvent& e)
{
    const auto band = bandAt (e.position);
    const auto id = "toneBand" + juce::String (band);
    const auto* p = model != nullptr && band >= 0 ? model->param (id) : nullptr;
    if (p != nullptr && onEdit != nullptr)
        onEdit (id, p->neutral, Gesture::single);
}

void ToneChart::paintLegend (juce::Graphics& g, juce::Rectangle<float> area)
{
    drawLegend (g, area, { { LegendItem::Mark::ring, colours::ink, "Reference level" },
                           { LegendItem::Mark::handle, accentFor (*model), "Setting (drag)" } });
}

void ToneChart::paintPlot (juce::Graphics& g, juce::Rectangle<float>)
{
    const auto& m = *model;
    const auto accent = accentFor (m);
    const auto l = layout();
    const auto a = l.curves;
    const auto range = axisRange();
    const auto lo = decayLoHz, hi = decayHiHz;
    const auto octave = a.getWidth() / std::log2 (hi / lo);

    // The hovered or dragged band's column.
    const auto active = dragging >= 0 ? dragging : hovered;
    if (active >= 0)
    {
        const auto x = logX (knobHz (active), lo, hi, a);
        g.setColour (accent.withAlpha (0.07f));
        g.fillRoundedRectangle (juce::Rectangle<float> (x - 0.5f * octave, a.getY(), octave, a.getHeight()), 4.0f);
    }

    // Grid: every octave, and every 6 dB (or 12 when the axis is wide), 0 dB stronger.
    drawFrequencyGrid (g, a, lo, hi, { 63.0f, 125.0f, 250.0f, 500.0f, 1000.0f, 2000.0f, 4000.0f, 8000.0f, 16000.0f });
    const auto step = range > 18.0f || a.getHeight() < 120.0f ? 12.0f : 6.0f;
    g.setFont (font (11.5f));
    for (auto v = -std::floor (range / step) * step; v <= range + 1e-3f; v += step)
    {
        const auto y = linY (v, -range, range, a);
        const auto zero = std::abs (v) < 1e-3f;
        g.setColour (zero ? colours::gridStrong : colours::grid);
        g.drawHorizontalLine (juce::roundToInt (y), a.getX(), a.getRight());
        g.setColour (colours::muted);
        g.drawText (zero ? juce::String ("0 dB")
                         : (v > 0.0f ? juce::String ("+") : juce::String::fromUTF8 ("\xe2\x88\x92")) + juce::String (juce::roundToInt (std::abs (v))),
                    juce::Rectangle<float> (a.getX() - axisLeft - 2.0f, y - 7.0f, axisLeft - 4.0f, 14.0f), juce::Justification::centredRight);
    }

    const auto at = [&] (int band, float db) {
        return juce::Point<float> (logX (knobHz (band), lo, hi, a), linY (juce::jlimit (-range, range, db), -range, range, a));
    };
    std::array<juce::Point<float>, 9> point {};
    for (int k = 0; k < 9; ++k)
        point[static_cast<size_t> (k)] = at (k, pointDb (k));

    g.saveState();
    g.reduceClipRegion (a.expanded (10.0f).toNearestInt());

    // The match as a dashed line once the setting differs from it.
    bool edited = false;
    for (int k = 0; k < 9; ++k)
        edited = edited || std::abs (m.engine.toneDbAtMatch[static_cast<size_t> (k)] - pointDb (k)) > 1e-3f;
    if (edited)
    {
        juce::Path ghost;
        for (int k = 0; k < 9; ++k)
        {
            const auto pt = at (k, m.engine.toneDbAtMatch[static_cast<size_t> (k)]);
            k == 0 ? ghost.startNewSubPath (pt) : ghost.lineTo (pt);
        }
        strokeCurve (g, ghost, colours::muted.withAlpha (0.8f), 1.4f, true);
    }

    // The setting: a line through the points, filled towards 0 dB.
    juce::Path line;
    for (size_t k = 0; k < 9; ++k)
        k == 0 ? line.startNewSubPath (point[k]) : line.lineTo (point[k]);
    auto fill = line;
    const auto zeroY = linY (0.0f, -range, range, a);
    fill.lineTo (point[8].x, zeroY);
    fill.lineTo (point[0].x, zeroY);
    fill.closeSubPath();
    g.setColour (accent.withAlpha (0.12f));
    g.fillPath (fill);
    strokeCurve (g, line, accent, 2.4f, false, true);

    // Where each point would bring its octave to the reference's level.
    for (int k = 0; k < 9; ++k)
    {
        const auto target = m.toneForReferenceDb[static_cast<size_t> (k)];
        if (! std::isfinite (target))
            continue;
        const auto p = at (k, target);
        g.setColour (colours::ink);
        g.drawEllipse (p.x - 5.0f, p.y - 5.0f, 10.0f, 10.0f, 1.7f);
    }

    // The points, the active one larger and filled.
    for (int k = 0; k < 9; ++k)
    {
        const auto p = point[static_cast<size_t> (k)];
        const auto on = k == active;
        const auto r = on ? 8.5f : 7.0f;
        g.setColour (colours::screen);
        g.fillEllipse (p.x - r, p.y - r, 2.0f * r, 2.0f * r);
        g.setColour (on ? accent : accent.withAlpha (0.35f));
        g.fillEllipse (p.x - r, p.y - r, 2.0f * r, 2.0f * r);
        g.setColour (on ? colours::ink : accent);
        g.drawEllipse (p.x - r + 1.0f, p.y - r + 1.0f, 2.0f * r - 2.0f, 2.0f * r - 2.0f, 2.0f);
    }
    g.restoreState();

    // How much louder (red) or quieter (blue) than the reference each octave is.
    g.setFont (font (11.5f));
    g.setColour (colours::muted);
    g.drawText ("vs ref.", juce::Rectangle<float> (l.strip.getX() - axisLeft - 2.0f, l.strip.getY(), axisLeft - 4.0f, l.strip.getHeight()),
                juce::Justification::centredRight);
    const auto cellW = juce::jmin (52.0f, 0.9f * octave);
    for (int k = 0; k < 9; ++k)
    {
        const auto d = m.toneVsReferenceDb[static_cast<size_t> (k)];
        const auto x = logX (knobHz (k), lo, hi, a);
        const auto cell = juce::Rectangle<float> (x - 0.5f * cellW, l.strip.getY(), cellW, l.strip.getHeight()).reduced (0.0f, 3.0f);
        if (! std::isfinite (d))
        {
            g.setColour (colours::faint);
            g.drawText (juce::String::fromUTF8 ("\xe2\x80\x93"), cell, juce::Justification::centred);
            continue;
        }
        const auto c = d >= 0.0f ? colours::longer : colours::shorter;
        g.setColour (c.withAlpha (juce::jlimit (0.14f, 0.8f, std::abs (d) / 8.0f)));
        g.fillRoundedRectangle (cell, 4.0f);
        g.setColour (colours::ink);
        g.drawText (levelText (d), cell, juce::Justification::centred);
    }

    // The value of the hovered or dragged band, in a bubble above its point.
    if (active >= 0)
    {
        const auto value = levelText (pointDb (active));
        const auto label = bandName (active);
        const auto fv = font (14.0f, Weight::semibold), fl = font (12.5f);
        const auto w = textWidth (fv, value) + textWidth (fl, label) + 30.0f;
        const auto pt = point[static_cast<size_t> (active)];
        auto bubble = juce::Rectangle<float> (w, 26.0f).withCentre ({ pt.x, pt.y - 26.0f });
        if (bubble.getY() < a.getY() - 4.0f)
            bubble.setY (pt.y + 14.0f);
        bubble.setX (juce::jlimit (a.getX(), a.getRight() - w, bubble.getX()));
        g.setColour (juce::Colour (0xf21a1b1e));
        g.fillRoundedRectangle (bubble, 4.0f);
        g.setColour (accent.withAlpha (0.8f));
        g.drawRoundedRectangle (bubble.reduced (0.5f), 4.0f, 1.0f);
        auto inner = bubble.reduced (10.0f, 0.0f);
        g.setColour (colours::muted);
        g.setFont (fl);
        g.drawText (label, inner.removeFromLeft (textWidth (fl, label) + 8.0f), juce::Justification::centredLeft);
        g.setColour (colours::ink);
        g.setFont (fv);
        g.drawText (value, inner, juce::Justification::centredLeft);
    }
}

// ------------------------------------------------------------------------------------------- decay per band

namespace
{
constexpr float bandDbLo = -70.0f;     // each band's panel spans -70..0 dB
constexpr float bandGap = 6.0f;        // between the panels
constexpr float selectedWeight = 3.0f; // the selected panel is this many times as wide as the others

/** The time (s) a curve sampled every 1 ms reaches `db`, or NaN if it never does. */
float timeAt (const std::vector<float>& curve, float db)
{
    for (size_t i = 0; i < curve.size(); ++i)
        if (std::isfinite (curve[i]) && curve[i] <= db)
            return 0.001f * static_cast<float> (i);
    return std::numeric_limits<float>::quiet_NaN();
}

juce::String decayText (const char* who, bool t30, float seconds)
{
    return juce::String (who) + (t30 ? " T30 " : " T20 ") + (std::isfinite (seconds) ? secondsText (seconds) : juce::String ("n/a"));
}
} // namespace

BandDecayChart::BandDecayChart() : ChartPanel ("Decay per band", tuneViewTabs(), 1)
{
    axisBottom = 0.0f;
}

void BandDecayChart::selectBand (int band)
{
    if (band == selected || ! juce::isPositiveAndBelow (band, 8))
        return;
    selected = band;
    repaint();
}

bool BandDecayChart::hasReference() const
{
    if (model == nullptr)
        return false;
    for (const auto& b : model->bandDecay)
        if (! b.referenceDb.empty())
            return true;
    return false;
}

float BandDecayChart::bandSeconds (int band) const
{
    // Long enough for the slower of the two to fall about 70 dB (1.15 x its decay time), so both curves run corner
    // to corner; without a decay time, until the curves reach -60 dB or end.
    const auto k = static_cast<size_t> (band);
    auto longest = 0.0f;
    for (const auto v : { model->decayReference[k], model->decayMeasured[k] })
        if (std::isfinite (v))
            longest = juce::jmax (longest, 1.15f * v);
    if (longest <= 0.0f)
        for (const auto* c : { &model->bandDecay[k].referenceDb, &model->bandDecay[k].matchDb })
        {
            const auto t = timeAt (*c, -60.0f);
            longest = juce::jmax (longest, std::isfinite (t) ? t : 0.001f * static_cast<float> (c->size()));
        }
    return juce::jlimit (0.1f, 8.0f, longest);
}

juce::Rectangle<float> BandDecayChart::panelBounds (int band) const
{
    const auto a = screenArea().reduced (10.0f, 10.0f);
    const auto unit = (a.getWidth() - 7.0f * bandGap) / (7.0f + selectedWeight);
    auto x = a.getX();
    for (int k = 0; k < 8; ++k)
    {
        const auto w = k == selected ? selectedWeight * unit : unit;
        if (k == band)
            return { x, a.getY(), w, a.getHeight() };
        x += w + bandGap;
    }
    return {};
}

int BandDecayChart::panelAt (juce::Point<float> p) const
{
    for (int k = 0; k < 8; ++k)
        if (panelBounds (k).contains (p))
            return k;
    return -1;
}

juce::String BandDecayChart::getTooltip()
{
    if (model == nullptr)
        return {};
    const auto k = panelAt (getMouseXYRelative().toFloat());
    if (k < 0)
        return {};
    const auto reference = hasReference();
    auto text = bandName (k) + ": how this octave's energy fades, "
                + (reference ? juce::String ("the reference's (white) and the reverb's, ") : juce::String ("the reverb's, "))
                + "each from its own start. Its decay time is read from the slope between -5 and -35 dB (the shaded "
                  "band)";
    if (reference)
        text << ": where the reverb's curve is steeper the reverb rings shorter, where it is flatter it rings longer. "
                "Drag this octave's point in the decay chart above until the two slopes match; the curves follow as the "
                "reverb is rendered again.";
    else
        text << ". There is no reference impulse response to compare with (a voice recording or Listen).";
    if (k != selected)
        text << " Click to enlarge.";
    else
        text << " Dashed: the T30 regression lines.";
    return text;
}

void BandDecayChart::mouseMove (const juce::MouseEvent& e)
{
    ChartPanel::mouseMove (e);
    const auto k = panelAt (e.position);
    if (k != hovered)
    {
        hovered = k;
        if (e.position.y > titleHeight)
            setMouseCursor (k >= 0 && k != selected ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
        repaint();
    }
}

void BandDecayChart::mouseExit (const juce::MouseEvent& e)
{
    ChartPanel::mouseExit (e);
    if (hovered >= 0)
    {
        hovered = -1;
        repaint();
    }
}

void BandDecayChart::mouseDown (const juce::MouseEvent& e)
{
    if (const auto k = panelAt (e.position); k >= 0)
    {
        selectBand (k);
        setMouseCursor (juce::MouseCursor::NormalCursor);
        return;
    }
    ChartPanel::mouseDown (e);
}

void BandDecayChart::paintLegend (juce::Graphics& g, juce::Rectangle<float> area)
{
    const auto accent = accentFor (*model);
    if (! hasReference())
    {
        drawNote (g, area, "No reference impulse response: the reverb's decay alone");
        return;
    }
    drawLegend (g, area, { { LegendItem::Mark::line, colours::ink, "Reference" },
                           { LegendItem::Mark::line, accent, "Reverb" },
                           { LegendItem::Mark::dashed, colours::muted, "T30 fit" } });
}

void BandDecayChart::paintPlot (juce::Graphics& g, juce::Rectangle<float>)
{
    const auto& m = *model;
    bool any = false;
    for (const auto& b : m.bandDecay)
        any = any || ! b.matchDb.empty() || ! b.referenceDb.empty();
    if (! any)
    {
        drawEmpty (g, screenArea(), "Waiting for the analysis");
        return;
    }
    for (int k = 0; k < 8; ++k)
        paintBand (g, k, panelBounds (k), k == selected);
}

void BandDecayChart::paintBand (juce::Graphics& g, int band, juce::Rectangle<float> r, bool large)
{
    const auto& m = *model;
    const auto k = static_cast<size_t> (band);
    const auto& b = m.bandDecay[k];
    const auto accent = accentFor (m);
    const auto ref = m.decayReference[k], meas = m.decayMeasured[k];

    // The panel: a cell on the display, the selected one outlined in the accent.
    g.setColour (juce::Colours::white.withAlpha (band == hovered && ! large ? 0.045f : 0.025f));
    g.fillRoundedRectangle (r, 5.0f);
    g.setColour (large ? accent.withAlpha (0.55f) : juce::Colours::white.withAlpha (0.07f));
    g.drawRoundedRectangle (r.reduced (0.5f), 5.0f, 1.0f);

    // Its head: the octave, the values (selected only) and the chip.
    auto inner = r.reduced (8.0f, 6.0f);
    auto head = inner.removeFromTop (18.0f);
    const auto chip = head.removeFromRight (large ? 50.0f : juce::jmin (46.0f, 0.45f * head.getWidth())).reduced (0.0f, 1.0f);
    g.setFont (font (11.5f));
    drawPercentChip (g, chip, ref, meas);
    g.setColour (large ? colours::ink : colours::ink.withAlpha (0.8f));
    g.setFont (font (12.5f, Weight::semibold));
    const auto name = bandName (band);
    g.drawText (name, head, juce::Justification::centredLeft, false);
    if (large)
    {
        head.removeFromLeft (textWidth (font (12.5f, Weight::semibold), name) + 12.0f);
        g.setFont (font (12.0f));
        g.setColour (colours::muted);
        const auto values = (b.referenceDb.empty() ? juce::String() : decayText ("Ref.", b.referenceIsT30, ref) + "   ")
                            + decayText ("Reverb", b.matchIsT30, meas);
        g.drawText (values, head.withTrimmedRight (6.0f), juce::Justification::centredLeft, true);
    }
    inner.removeFromTop (4.0f);

    // The plot: dB labels and a time axis on the selected panel only.
    auto plot = inner;
    if (large)
    {
        plot.removeFromLeft (30.0f);
        plot.removeFromBottom (14.0f);
    }
    if (plot.getHeight() < 12.0f || plot.getWidth() < 12.0f)
        return;
    const auto seconds = bandSeconds (band);
    const auto x = [&] (float t) { return plot.getX() + plot.getWidth() * t / seconds; };
    const auto y = [&] (float db) { return linY (juce::jlimit (bandDbLo, 0.0f, db), bandDbLo, 0.0f, plot); };

    // Where its decay time is read: -5 to -35 dB for a T30, to -25 dB for a T20.
    const auto t30 = b.referenceDb.empty() ? b.matchIsT30 : b.referenceIsT30 || b.matchIsT30;
    g.setColour (juce::Colours::white.withAlpha (0.05f));
    g.fillRect (juce::Rectangle<float>::leftTopRightBottom (plot.getX(), y (-5.0f), plot.getRight(), y (t30 ? -35.0f : -25.0f)));
    g.setFont (font (10.5f));
    for (const auto db : { -20.0f, -40.0f, -60.0f })
    {
        g.setColour (colours::grid);
        g.drawHorizontalLine (juce::roundToInt (y (db)), plot.getX(), plot.getRight());
        if (large)
        {
            g.setColour (colours::muted);
            g.drawText (juce::String (juce::roundToInt (db)), juce::Rectangle<float> (plot.getX() - 30.0f, y (db) - 6.0f, 26.0f, 12.0f),
                        juce::Justification::centredRight);
        }
    }
    if (large)
    {
        g.setColour (colours::muted);
        g.drawText ("0 dB", juce::Rectangle<float> (plot.getX() - 34.0f, plot.getY() - 1.0f, 30.0f, 12.0f), juce::Justification::centredRight);
        g.drawText (t30 ? "T30 range" : "T20 range", juce::Rectangle<float> (plot.getRight() - 80.0f, y (-5.0f) + 1.0f, 76.0f, 12.0f),
                    juce::Justification::centredRight);
        // Time: a few ticks, as the decay chart's units.
        const auto step = seconds > 4.0f ? 1.0f : seconds > 2.0f ? 0.5f : seconds > 0.8f ? 0.25f : 0.1f;
        for (auto t = step; t < seconds - 0.25f * step; t += step)
        {
            g.setColour (colours::grid);
            g.drawVerticalLine (juce::roundToInt (x (t)), plot.getY(), plot.getBottom());
            g.setColour (colours::muted);
            g.drawText (secondsText (t), juce::Rectangle<float> (x (t) - 24.0f, plot.getBottom() + 2.0f, 48.0f, 12.0f), juce::Justification::centred);
        }
    }
    else
    {
        g.setColour (colours::faint);
        // The time it spans, in the top right corner (the curves start top left and end bottom right).
        g.drawText (secondsText (seconds), plot.withHeight (12.0f).translated (-2.0f, 2.0f), juce::Justification::topRight);
    }

    g.saveState();
    g.reduceClipRegion (plot.expanded (0.0f, 2.0f).toNearestInt());

    // Where the reference's curve stops at its noise floor.
    if (b.referenceFloorSec > 0.0f && b.referenceFloorSec < seconds)
    {
        juce::Path line;
        line.startNewSubPath (x (b.referenceFloorSec), plot.getY());
        line.lineTo (x (b.referenceFloorSec), plot.getBottom());
        strokeCurve (g, line, colours::muted.withAlpha (0.7f), 1.0f, true);
        if (large && x (b.referenceFloorSec) + 70.0f < plot.getRight())
        {
            g.setColour (colours::muted);
            g.drawText ("noise floor", juce::Rectangle<float> (x (b.referenceFloorSec) + 4.0f, plot.getY() + 2.0f, 70.0f, 12.0f),
                        juce::Justification::centredLeft);
        }
    }

    // The T30 regression lines, over the plot.
    if (large)
        for (const auto& [intercept, slope, colour] : { std::tuple { b.referenceIntercept, b.referenceSlope, colours::ink },
                                                        std::tuple { b.matchIntercept, b.matchSlope, accent } })
            if (std::isfinite (intercept) && std::isfinite (slope) && slope < 0.0f)
            {
                const auto end = juce::jmin (seconds, (bandDbLo - 5.0f - intercept) / slope);
                juce::Path line;
                line.startNewSubPath (x (0.0f), y (intercept));
                line.lineTo (x (end), linY (intercept + slope * end, bandDbLo, 0.0f, plot));
                strokeCurve (g, line, colour.withAlpha (0.55f), 1.1f, true);
            }

    // The curves, one point per millisecond (thinned to the panel's width).
    const auto points = static_cast<size_t> (std::ceil (1000.0f * seconds)) + 1;
    std::vector<float> times (juce::jmin (points, juce::jmax (b.referenceDb.size(), b.matchDb.size())));
    for (size_t i = 0; i < times.size(); ++i)
        times[i] = 0.001f * static_cast<float> (i);
    // Not clamped: the clip cuts a curve where it leaves the panel instead of running it along the bottom.
    const auto map = [&] (float t, float db) { return juce::Point<float> (x (t), linY (db, bandDbLo, 0.0f, plot)); };
    strokeCurve (g, curvePath (times, b.referenceDb, times.size(), map, plot.getWidth()), colours::ink, large ? 1.7f : 1.4f);
    strokeCurve (g, curvePath (times, b.matchDb, times.size(), map, plot.getWidth()), accent, large ? 2.0f : 1.5f, false, large);
    g.restoreState();
}

// ------------------------------------------------------------------------------------------- relief

namespace
{
constexpr float reliefRangeDb = 90.0f;     // the sequential map spans -90..0 dB re the maximum
constexpr float differenceRangeDb = 12.0f; // the difference map spans -12..+12 dB
constexpr int reliefRows = 192;            // log-spaced frequency rows in the cached image
} // namespace

ReliefChart::ReliefChart() : ChartPanel ("Energy decay relief", tuneViewTabs(), 2)
{
    setModes ({ "Reference", "Match", "Difference" }, 1);
    setTooltip ("Energy decay relief: how each frequency's energy fades over time (left to right), in dB re the loudest "
                "point. Reference: the measured room, cut at its noise floor. Match: the reverb. Difference: the reverb "
                "minus the reference, red where the reverb holds more energy (it rings longer or louder there), blue "
                "where it holds less.");
}

void ReliefChart::dataChanged()
{
    dirty = true;
    repaint();
}

bool ReliefChart::buildImage()
{
    dirty = false;
    image = {};
    const auto& m = *model;
    const auto frames = m.reliefFrames, bins = m.reliefBins;
    const auto cells = static_cast<size_t> (juce::jmax (0, frames * bins));
    if (frames <= 0 || bins <= 1 || m.reliefFrequencyHz.size() < static_cast<size_t> (bins) || m.reliefMatchDb.size() < cells)
        return false;
    const auto needsReference = activeMode != 1;
    if (needsReference && m.reliefReferenceDb.size() < cells)
        return false;

    // Colour tables: one lookup per pixel instead of an interpolation.
    static const auto sequential = [] {
        std::array<juce::PixelARGB, 256> t {};
        for (size_t i = 0; i < t.size(); ++i)
            t[i] = reliefColour (static_cast<float> (i) / 255.0f).getPixelARGB();
        return t;
    }();
    static const auto diverging = [] {
        std::array<juce::PixelARGB, 256> t {};
        for (size_t i = 0; i < t.size(); ++i)
            t[i] = differenceColour (static_cast<float> (i) / 127.5f - 1.0f).getPixelARGB();
        return t;
    }();
    const auto masked = colours::screen.getPixelARGB();

    // Each image row averages (in dB) the linear FFT bins inside its slice of the log frequency axis. The data are
    // frame-major, so the loop runs frame by frame to read memory in order.
    const auto fLo = m.reliefFrequencyHz.front(), fHi = m.reliefFrequencyHz.back();
    const auto rows = juce::jmin (reliefRows, bins);
    const auto& hz = m.reliefFrequencyHz;
    std::vector<std::pair<int, int>> range (static_cast<size_t> (rows));
    for (int row = 0; row < rows; ++row)
    {
        const auto top = fHi * std::pow (fLo / fHi, static_cast<float> (row) / static_cast<float> (rows));
        const auto bottom = fHi * std::pow (fLo / fHi, static_cast<float> (row + 1) / static_cast<float> (rows));
        const auto b0 = juce::jlimit (0, bins - 1, static_cast<int> (std::lower_bound (hz.begin(), hz.begin() + bins, bottom) - hz.begin()));
        const auto b1 = juce::jlimit (b0 + 1, bins, static_cast<int> (std::upper_bound (hz.begin(), hz.begin() + bins, top) - hz.begin()));
        range[static_cast<size_t> (row)] = { b0, b1 };
    }

    image = juce::Image (juce::Image::ARGB, frames, rows, false);
    juce::Image::BitmapData px (image, juce::Image::BitmapData::writeOnly);
    const auto* match = m.reliefMatchDb.data();
    const auto* reference = m.reliefReferenceDb.data();
    const auto difference = activeMode == 2;
    const auto* table = difference ? diverging.data() : sequential.data();
    for (int f = 0; f < frames; ++f)
    {
        const auto offset = static_cast<size_t> (f) * static_cast<size_t> (bins);
        for (int row = 0; row < rows; ++row)
        {
            const auto [b0, b1] = range[static_cast<size_t> (row)];
            float sum = 0.0f;
            int count = 0;
            for (auto i = offset + static_cast<size_t> (b0); i < offset + static_cast<size_t> (b1); ++i)
            {
                const auto v = activeMode == 0 ? reference[i] : difference ? match[i] - reference[i] : match[i];   // NaN where masked
                if (std::isfinite (v))
                {
                    sum += v;
                    ++count;
                }
            }
            auto* dst = reinterpret_cast<juce::PixelARGB*> (px.getPixelPointer (f, row));
            if (count == 0)
            {
                *dst = masked;
                continue;
            }
            const auto v = sum / static_cast<float> (count);
            const auto t = difference ? 0.5f + 0.5f * v / differenceRangeDb : (v + reliefRangeDb) / reliefRangeDb;
            *dst = table[juce::jlimit (0, 255, juce::roundToInt (255.0f * t))];
        }
    }
    return true;
}

void ReliefChart::paintLegend (juce::Graphics& g, juce::Rectangle<float> area)
{
    // A small colour bar with its range, right-aligned in the title row.
    const auto diff = activeMode == 2;
    const auto f = font (11.5f);
    const auto minus = juce::String::fromUTF8 ("\xe2\x88\x92");
    const auto left = minus + juce::String (juce::roundToInt (diff ? differenceRangeDb : reliefRangeDb));
    const auto right = diff ? "+" + juce::String (juce::roundToInt (differenceRangeDb)) + " dB" : juce::String ("0 dB");
    const auto barW = 64.0f;
    const auto total = textWidth (f, left) + textWidth (f, right) + barW + 12.0f;
    if (total > area.getWidth())
        return;
    auto r = area.withTrimmedLeft (area.getWidth() - total);
    g.setFont (f);
    g.setColour (colours::muted);
    g.drawText (left, r.removeFromLeft (textWidth (f, left) + 6.0f), juce::Justification::centredLeft);
    const auto bar = r.removeFromLeft (barW).withSizeKeepingCentre (barW, 8.0f);
    for (int i = 0; i < static_cast<int> (barW); ++i)
    {
        const auto t = static_cast<float> (i) / (barW - 1.0f);
        g.setColour (diff ? differenceColour (2.0f * t - 1.0f) : reliefColour (t));
        g.fillRect (bar.getX() + static_cast<float> (i), bar.getY(), 1.0f, bar.getHeight());
    }
    g.setColour (colours::muted);
    g.drawText (right, r.withTrimmedLeft (6.0f), juce::Justification::centredLeft);
}

void ReliefChart::paintPlot (juce::Graphics& g, juce::Rectangle<float> a)
{
    const auto& m = *model;
    if (dirty)
        buildImage();
    if (! image.isValid())
    {
        const auto noReference = activeMode != 1 && m.reliefFrames > 0 && m.reliefReferenceDb.empty();
        drawEmpty (g, a, noReference ? "No reference impulse response to compare with: choose Match to see the reverb's relief"
                                     : "Waiting for the analysis");
        return;
    }

    // Only the part of the decay that exists is shown; the image holds every frame and is stretched (bilinear) so
    // that its first `framesShown` columns fill the plot.
    const auto seconds = juce::jmin (m.displaySeconds, m.reliefSeconds);
    const auto framesShown = juce::jlimit (1.0f, static_cast<float> (image.getWidth()),
                                           static_cast<float> (m.reliefFrames) * seconds / m.reliefSeconds);
    g.saveState();
    g.reduceClipRegion (a.toNearestInt());
    g.setImageResamplingQuality (juce::Graphics::mediumResamplingQuality);
    g.drawImageTransformed (image, juce::AffineTransform::scale (a.getWidth() / framesShown, a.getHeight() / static_cast<float> (image.getHeight()))
                                       .translated (a.getX(), a.getY()));
    g.restoreState();

    const auto fLo = m.reliefFrequencyHz.front(), fHi = m.reliefFrequencyHz.back();
    g.setFont (font (11.5f));
    g.setColour (colours::muted);
    for (const auto hz : { 100.0f, 1000.0f, 10000.0f })
    {
        const auto y = a.getBottom() - a.getHeight() * std::log (hz / fLo) / std::log (fHi / fLo);
        g.drawText (hzLabel (hz), juce::Rectangle<float> (a.getX() - axisLeft - 2.0f, y - 7.0f, axisLeft - 4.0f, 14.0f),
                    juce::Justification::centredRight);
    }
    drawTimeAxis (g, a, seconds, false);
}

// ------------------------------------------------------------------------------------------- spectrum

SpectrumChart::SpectrumChart() : ChartPanel ("Spectrum, reflections and tail", tuneViewTabs(), 0)
{
    setTooltip ("The spectrum of everything after the direct sound (what the tone EQ colours), for the reference and the "
                "reverb, each re its own average level so their shapes compare. Red: the reverb is louder there; blue: "
                "quieter. The grid lines are the tone EQ's octaves.");
}

void SpectrumChart::paintLegend (juce::Graphics& g, juce::Rectangle<float> area)
{
    if (std::none_of (model->spectrumReferenceDb.begin(), model->spectrumReferenceDb.end(), [] (float v) { return std::isfinite (v); }))
    {
        drawNote (g, area, "No reference impulse response: the reverb's spectrum alone");
        return;
    }
    drawLegend (g, area, { { LegendItem::Mark::line, colours::ink, "Reference" },
                           { LegendItem::Mark::line, accentFor (*model), "Reverb" } });
}

void SpectrumChart::paintPlot (juce::Graphics& g, juce::Rectangle<float> a)
{
    const auto& m = *model;
    constexpr float lo = 20.0f, hi = 20000.0f, dbLo = -30.0f, dbHi = 15.0f;
    // Grid lines at the tone EQ's octaves, so a gap here points at the point to drag above.
    drawFrequencyGrid (g, a, lo, hi, { 63.0f, 125.0f, 250.0f, 500.0f, 1000.0f, 2000.0f, 4000.0f, 8000.0f, 16000.0f });
    drawValueGrid (g, a, dbLo, dbHi, 10.0f, " dB", 0);
    if (m.spectrumFrequencyHz.empty())
        return;
    const auto map = [&] (float hz, float db) { return juce::Point<float> (logX (hz, lo, hi, a), linY (juce::jlimit (dbLo, dbHi, db), dbLo, dbHi, a)); };
    // Drawn at about 1/6 octave (a 5-point mean of the 1/24-octave data): finer ripple is unreadable here.
    const auto smooth = [] (const std::vector<float>& v) {
        std::vector<float> out (v.size(), std::numeric_limits<float>::quiet_NaN());
        for (size_t i = 2; i + 2 < v.size(); ++i)
            out[i] = (v[i - 2] + v[i - 1] + v[i] + v[i + 1] + v[i + 2]) / 5.0f;
        return out;
    };
    const auto n = m.spectrumFrequencyHz.size();
    const auto reference = smooth (m.spectrumReferenceDb), reverb = smooth (m.spectrumMatchDb);
    g.saveState();
    g.reduceClipRegion (a.expanded (0.0f, 2.0f).toNearestInt());

    // The gap between the two, one strip per step: red where the reverb is louder, blue where it is quieter.
    juce::Path louder, quieter;
    for (size_t i = 0; i + 1 < n && i + 1 < reference.size() && i + 1 < reverb.size(); ++i)
    {
        const auto r0 = reference[i], r1 = reference[i + 1], v0 = reverb[i], v1 = reverb[i + 1];
        if (! std::isfinite (r0) || ! std::isfinite (r1) || ! std::isfinite (v0) || ! std::isfinite (v1))
            continue;
        const auto f0 = m.spectrumFrequencyHz[i], f1 = m.spectrumFrequencyHz[i + 1];
        auto& path = v0 + v1 >= r0 + r1 ? louder : quieter;
        path.startNewSubPath (map (f0, r0));
        path.lineTo (map (f1, r1));
        path.lineTo (map (f1, v1));
        path.lineTo (map (f0, v0));
        path.closeSubPath();
    }
    g.setColour (colours::longer.withAlpha (0.22f));
    g.fillPath (louder);
    g.setColour (colours::shorter.withAlpha (0.26f));
    g.fillPath (quieter);

    strokeCurve (g, curvePath (m.spectrumFrequencyHz, reference, n, map, 1e6f), colours::ink, 1.6f);
    strokeCurve (g, curvePath (m.spectrumFrequencyHz, reverb, n, map, 1e6f), accentFor (m), 1.8f, false, true);
    g.restoreState();
}

// ------------------------------------------------------------------------------------------- numbers

namespace
{
constexpr float listTitle = 40.0f, listHeader = 18.0f, listRow = 26.0f, listCaption = 52.0f;
} // namespace

int NumbersRow::listHeight (int count)
{
    return static_cast<int> (listTitle + listHeader + listRow * static_cast<float> (count) + 14.0f + listCaption);
}

void NumbersRow::setModel (const ViewModel* m)
{
    model = m;
    repaint();
}

void NumbersRow::setListLayout (bool l)
{
    if (list != l)
    {
        list = l;
        hovered = -1;
        repaint();
    }
}

juce::Rectangle<float> NumbersRow::cell (int index) const
{
    const auto n = model != nullptr ? static_cast<int> (model->numbers.size()) : 0;
    auto area = getLocalBounds().toFloat();
    if (list)
        return { area.getX() + 8.0f, listTitle + listHeader + listRow * static_cast<float> (index), area.getWidth() - 16.0f, listRow };
    area = area.reduced (8.0f, 4.0f);
    const auto w = area.getWidth() / static_cast<float> (juce::jmax (1, n));
    return area.withX (area.getX() + w * static_cast<float> (index)).withWidth (w);
}

int NumbersRow::cellAt (juce::Point<float> p) const
{
    if (model == nullptr)
        return -1;
    for (int i = 0; i < static_cast<int> (model->numbers.size()); ++i)
        if (cell (i).contains (p))
            return i;
    return -1;
}

juce::String NumbersRow::getTooltip()
{
    // The list explains the hovered number in its caption; the row needs a tooltip.
    if (list || model == nullptr || ! juce::isPositiveAndBelow (hovered, static_cast<int> (model->numbers.size())))
        return {};
    return model->numbers[static_cast<size_t> (hovered)].tooltip;
}

void NumbersRow::mouseMove (const juce::MouseEvent& e)
{
    const auto i = cellAt (e.position);
    if (i != hovered)
    {
        hovered = i;
        repaint();
    }
}

void NumbersRow::mouseExit (const juce::MouseEvent&)
{
    if (hovered >= 0)
    {
        hovered = -1;
        repaint();
    }
}

void NumbersRow::paint (juce::Graphics& g)
{
    g.fillAll (colours::background);
    auto bounds = getLocalBounds().toFloat();
    paintModule (g, bounds.withTrimmedBottom (1.0f), panelRadius);
    if (model == nullptr)
        return;
    const auto accent = accentFor (*model);
    const auto& numbers = model->numbers;

    if (list)
    {
        auto title = bounds.removeFromTop (listTitle).reduced (sidePad, 0.0f);
        paintSectionTitle (g, "ROOM NUMBERS", title, colours::ink.withAlpha (0.86f), false, 12.5f);
        if (numbers.empty())
        {
            drawEmpty (g, bounds, "Waiting for the analysis");
            return;
        }
        const auto rowsBottom = listTitle + listHeader + listRow * static_cast<float> (numbers.size());
        paintScreen (g, juce::Rectangle<float> (10.0f, listTitle - 2.0f, bounds.getWidth() - 20.0f, rowsBottom - listTitle + 8.0f));
        const auto colW = juce::jmin (96.0f, (bounds.getWidth() - 2.0f * sidePad) / 3.0f);
        const auto columns = [&] (juce::Rectangle<float> r) {
            r = r.reduced (8.0f, 0.0f);
            const auto refCol = r.removeFromRight (colW);
            const auto matchCol = r.removeFromRight (colW);
            return std::array<juce::Rectangle<float>, 3> { r, matchCol, refCol };
        };
        const auto head = columns (juce::Rectangle<float> (cell (0).getX(), listTitle + 2.0f, cell (0).getWidth(), listHeader));
        g.setFont (labelFont (10.5f));
        g.setColour (accent);
        g.drawText ("REVERB", head[1], juce::Justification::centredRight);
        g.setColour (colours::muted);
        g.drawText ("REFERENCE", head[2], juce::Justification::centredRight);

        for (int i = 0; i < static_cast<int> (numbers.size()); ++i)
        {
            const auto& n = numbers[static_cast<size_t> (i)];
            const auto r = cell (i);
            if (i == hovered)
            {
                g.setColour (accent.withAlpha (0.1f));
                g.fillRoundedRectangle (r.reduced (0.0f, 1.0f), 3.0f);
            }
            if (i > 0)
            {
                g.setColour (colours::grid);
                g.fillRect (r.withHeight (1.0f).reduced (6.0f, 0.0f));
            }
            const auto c = columns (r);
            g.setColour (i == hovered ? colours::ink : colours::muted);
            g.setFont (font (13.5f, Weight::semibold));
            g.drawText (n.label, c[0], juce::Justification::centredLeft);
            g.setColour (colours::ink);
            g.setFont (font (15.0f, Weight::semibold));
            g.drawText (n.match, c[1], juce::Justification::centredRight);
            g.setColour (colours::muted);
            g.setFont (font (13.5f));
            g.drawText (n.reference.isNotEmpty() ? n.reference : juce::String::fromUTF8 ("\xe2\x80\x93"), c[2], juce::Justification::centredRight);
        }

        // The caption explains the hovered number in plain words.
        const auto captionTop = rowsBottom + 14.0f;
        const auto caption = juce::Rectangle<float> (sidePad, captionTop, bounds.getWidth() - 2.0f * sidePad,
                                                     getLocalBounds().toFloat().getBottom() - captionTop - 6.0f);
        const auto text = juce::isPositiveAndBelow (hovered, static_cast<int> (numbers.size()))
                              ? numbers[static_cast<size_t> (hovered)].tooltip
                              : juce::String ("Point at a number to see what it means.");
        g.setColour (hovered >= 0 ? colours::ink.withAlpha (0.85f) : colours::faint);
        g.setFont (font (12.5f));
        g.drawFittedText (text, caption.toNearestInt(), juce::Justification::topLeft, 3, 1.0f);
        return;
    }

    if (numbers.empty())
        return;
    paintScreen (g, bounds.reduced (6.0f, 6.0f).withTrimmedBottom (1.0f));
    for (int i = 0; i < static_cast<int> (numbers.size()); ++i)
    {
        const auto& n = numbers[static_cast<size_t> (i)];
        const auto r = cell (i);
        if (i == hovered)
        {
            g.setColour (accent.withAlpha (0.1f));
            g.fillRoundedRectangle (r.reduced (2.0f, 4.0f), 3.0f);
        }
        juce::AttributedString s;
        s.append (n.label + "  ", font (13.0f, Weight::semibold), colours::muted);
        s.append (n.match, font (15.0f, Weight::semibold), colours::ink);
        if (n.reference.isNotEmpty())
            s.append ("  (" + n.reference + ")", font (13.0f), colours::muted);
        s.setJustification (juce::Justification::centred);
        s.setWordWrap (juce::AttributedString::none);
        s.draw (g, r);
    }
}
} // namespace roommatch::ui
