#include "Controls.hpp"

#include <cmath>

#include "Theme.hpp"

namespace roommatch::ui
{
namespace
{
constexpr int knobSize = 54, heroKnobSize = 64;
constexpr int cellWidth = 66, heroCellWidth = 82;
constexpr int switchWidth = 100;
constexpr float buttonRadius = 4.0f;
constexpr int readoutHeight = 19;

void drawChevron (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c)
{
    const auto centre = r.getCentre();
    juce::Path p;
    p.startNewSubPath (centre.x - 4.0f, centre.y - 2.0f);
    p.lineTo (centre.x, centre.y + 2.0f);
    p.lineTo (centre.x + 4.0f, centre.y - 2.0f);
    g.setColour (c);
    g.strokePath (p, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}
} // namespace

// ------------------------------------------------------------------------------------------- PillButton

PillButton::PillButton (const juce::String& buttonText, Style s)
    : juce::Button (buttonText), style (s), accent (colours::fromIr), dot (juce::Colours::transparentBlack)
{
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
}

void PillButton::setStyle (Style s)
{
    if (style != s)
    {
        style = s;
        repaint();
    }
}

void PillButton::setAccent (juce::Colour c)
{
    if (accent != c)
    {
        accent = c;
        repaint();
    }
}

void PillButton::setDot (juce::Colour c)
{
    if (dot != c)
    {
        dot = c;
        repaint();
    }
}

void PillButton::setChevron (bool on)
{
    chevron = on;
    repaint();
}

void PillButton::setLive (bool on)
{
    if (live != on)
    {
        live = on;
        pulse = 0.0f;
        if (live)
            startTimerHz (30);
        else
            stopTimer();
        repaint();
    }
}

void PillButton::timerCallback()
{
    // About one breath every 1.6 s.
    pulse = std::fmod (pulse + 1.0f / 48.0f, 1.0f);
    repaint();
}

float PillButton::getIdealWidth() const
{
    return 28.0f + textWidth (font (13.5f, Weight::semibold), getButtonText()) + (dot.isTransparent() ? 0.0f : 14.0f)
           + (chevron ? 16.0f : 0.0f);
}

void PillButton::paintButton (juce::Graphics& g, bool highlighted, bool down)
{
    const auto r = getLocalBounds().toFloat().reduced (0.5f, 1.0f).withTrimmedBottom (1.0f);
    const auto enabled = isEnabled();
    if (! enabled)
        g.beginTransparencyLayer (0.4f);

    const auto toggled = getToggleState() && style != Style::primary && ! live;
    juce::Colour textColour = colours::ink;
    if (style == Style::primary)
    {
        paintKey (g, r, buttonRadius, highlighted, down, accent, 1.0f);
        textColour = colours::background;
    }
    else if (style == Style::secondary || live || toggled || highlighted || down)
    {
        paintKey (g, r, buttonRadius, highlighted, down, live ? colours::live : accent, live ? 0.22f : toggled ? 0.2f : 0.0f);
        if (style == Style::quiet && ! highlighted && ! toggled)
            textColour = colours::muted;
    }
    else
    {
        textColour = colours::muted;
    }

    // Content centred when it fits, else from the left with the text elided.
    const auto f = font (13.5f, Weight::semibold);
    const auto label = getButtonText();
    const auto dotW = dot.isTransparent() ? 0.0f : 14.0f, chevW = chevron ? 16.0f : 0.0f;
    const auto content = dotW + textWidth (f, label) + chevW;
    auto area = r.reduced (12.0f, 0.0f);
    if (content < area.getWidth())
        area = area.withSizeKeepingCentre (content, area.getHeight());
    if (dotW > 0.0f)
    {
        const auto d = area.removeFromLeft (dotW);
        const auto breath = 0.5f + 0.5f * std::cos (juce::MathConstants<float>::twoPi * pulse);
        const auto level = live ? 0.55f + 0.45f * breath : dot == colours::muted ? 0.0f : 1.0f;
        paintLed (g, { d.getX() + 4.0f, d.getCentreY() }, 3.6f, live ? colours::live : dot, level);
    }
    if (chevron)
        drawChevron (g, area.removeFromRight (chevW).withTrimmedLeft (6.0f), textColour.withMultipliedAlpha (0.8f));
    g.setColour (textColour);
    g.setFont (f);
    g.drawText (label, area, juce::Justification::centredLeft, true);

    if (! enabled)
        g.endTransparencyLayer();
}

// ------------------------------------------------------------------------------------------- SegmentedControl

SegmentedControl::SegmentedControl (juce::StringArray it, Style s)
    : items (std::move (it)), enabled (static_cast<size_t> (items.size()), true), style (s), accent (colours::fromIr)
{
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
}

void SegmentedControl::setSelected (int index)
{
    if (selected != index)
    {
        selected = index;
        repaint();
    }
}

void SegmentedControl::setItemEnabled (int index, bool on)
{
    if (juce::isPositiveAndBelow (index, items.size()) && enabled[static_cast<size_t> (index)] != on)
    {
        enabled[static_cast<size_t> (index)] = on;
        repaint();
    }
}

void SegmentedControl::setAccent (juce::Colour c)
{
    if (accent != c)
    {
        accent = c;
        repaint();
    }
}

void SegmentedControl::setVertical (bool v)
{
    vertical = v;
    repaint();
}

void SegmentedControl::setTooltips (juce::StringArray t)
{
    tooltips = std::move (t);
}

float SegmentedControl::itemWidth (int index) const
{
    if (style == Style::tabs)
        return textWidth (labelFont (13.0f), items[index].toUpperCase()) + 30.0f;
    return textWidth (font (13.0f, Weight::semibold), items[index]) + 22.0f;
}

float SegmentedControl::getIdealWidth() const
{
    float w = style == Style::pills ? 4.0f : 0.0f;
    for (int i = 0; i < items.size(); ++i)
        w += itemWidth (i);
    return w;
}

juce::Rectangle<float> SegmentedControl::itemBounds (int index) const
{
    auto r = getLocalBounds().toFloat();
    if (style == Style::pills)
        r = r.reduced (2.0f);
    if (vertical)
    {
        const auto h = r.getHeight() / static_cast<float> (juce::jmax (1, items.size()));
        return r.withY (r.getY() + h * static_cast<float> (index)).withHeight (h);
    }
    // Widths in proportion to each item's text, filling the bounds.
    const auto scale = r.getWidth() / juce::jmax (1.0f, getIdealWidth() - (style == Style::pills ? 4.0f : 0.0f));
    auto x = r.getX();
    for (int i = 0; i < index; ++i)
        x += itemWidth (i) * scale;
    return r.withX (x).withWidth (itemWidth (index) * scale);
}

int SegmentedControl::itemAt (juce::Point<float> p) const
{
    for (int i = 0; i < items.size(); ++i)
        if (itemBounds (i).contains (p))
            return i;
    return -1;
}

juce::String SegmentedControl::getTooltip()
{
    return juce::isPositiveAndBelow (hovered, tooltips.size()) ? tooltips[hovered] : juce::String();
}

void SegmentedControl::paint (juce::Graphics& g)
{
    if (style == Style::pills)
        paintTray (g, getLocalBounds().toFloat(), buttonRadius + 1.0f);
    for (int i = 0; i < items.size(); ++i)
    {
        const auto r = itemBounds (i);
        const bool on = i == selected;
        const bool canClick = enabled[static_cast<size_t> (i)];
        const auto hot = i == hovered && canClick && ! on;
        if (style == Style::pills)
        {
            if (on)
            {
                const auto key = r.reduced (1.0f);
                paintKey (g, key, buttonRadius - 1.0f, false, false, accent, canClick ? 0.12f : 0.0f);
                // The lit strip along the key's lower edge.
                const auto strip = key.reduced (juce::jmin (10.0f, 0.2f * key.getWidth()), 0.0f).removeFromBottom (2.0f).translated (0.0f, -2.0f);
                g.setColour (accent.withAlpha (canClick ? 0.35f : 0.15f));
                g.fillRoundedRectangle (strip.expanded (2.0f, 1.5f), 2.0f);
                g.setColour (accent.withAlpha (canClick ? 1.0f : 0.4f));
                g.fillRoundedRectangle (strip, 1.0f);
            }
            else if (hot)
            {
                g.setColour (juce::Colours::white.withAlpha (0.05f));
                g.fillRoundedRectangle (r.reduced (1.0f), buttonRadius - 1.0f);
            }
            g.setFont (font (13.0f, Weight::semibold));
            g.setColour (! canClick ? colours::faint : on ? colours::ink : hot ? colours::ink.withAlpha (0.9f) : colours::muted);
            g.drawText (items[i], r.withTrimmedBottom (on ? 2.0f : 0.0f), juce::Justification::centred, true);
        }
        else
        {
            if (on)
            {
                const auto bar = r.reduced (14.0f, 0.0f).removeFromBottom (3.0f);
                g.setColour (accent.withAlpha (0.3f));
                g.fillRoundedRectangle (bar.expanded (3.0f, 2.0f), 3.0f);
                g.setColour (accent);
                g.fillRoundedRectangle (bar, 1.5f);
            }
            g.setFont (labelFont (13.0f));
            g.setColour (! canClick ? colours::faint : on ? colours::ink : hot ? colours::ink.withAlpha (0.85f) : colours::muted);
            g.drawText (items[i].toUpperCase(), r.withTrimmedBottom (2.0f), juce::Justification::centred, true);
        }
    }
}

void SegmentedControl::mouseMove (const juce::MouseEvent& e)
{
    const auto i = itemAt (e.position);
    if (i != hovered)
    {
        hovered = i;
        repaint();
    }
}

void SegmentedControl::mouseExit (const juce::MouseEvent&)
{
    if (hovered >= 0)
    {
        hovered = -1;
        repaint();
    }
}

void SegmentedControl::mouseDown (const juce::MouseEvent& e)
{
    const auto i = itemAt (e.position);
    if (i < 0 || i == selected || ! enabled[static_cast<size_t> (i)])
        return;
    // Shown at once; the model confirms (or corrects) it at its next update.
    selected = i;
    repaint();
    if (onChange != nullptr)
        onChange (i);
}

// ------------------------------------------------------------------------------------------- SwitchButton

SwitchButton::SwitchButton (const juce::String& label) : juce::Button (label), accent (colours::fromIr)
{
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
}

void SwitchButton::setAccent (juce::Colour c)
{
    accent = c;
    repaint();
}

void SwitchButton::paintButton (juce::Graphics& g, bool highlighted, bool down)
{
    const auto on = getToggleState();
    const auto f = font (14.0f, Weight::semibold);
    auto r = getLocalBounds().toFloat().reduced (0.5f, 1.0f).withTrimmedBottom (1.0f);
    r = r.withWidth (juce::jmin (r.getWidth(), 36.0f + textWidth (f, getButtonText())));
    paintKey (g, r, buttonRadius, highlighted, down, accent, on ? 0.12f : 0.0f);
    paintLed (g, { r.getX() + 14.0f, r.getCentreY() }, 4.0f, accent, on ? 1.0f : 0.0f);
    g.setFont (f);
    g.setColour (on || highlighted ? colours::ink : colours::muted);
    g.drawText (getButtonText(), r.withTrimmedLeft (26.0f), juce::Justification::centredLeft, true);
}

// ------------------------------------------------------------------------------------------- InfoDot

void InfoDot::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat().withSizeKeepingCentre (15.0f, 15.0f);
    g.setColour (isMouseOver() ? colours::ink : colours::faint);
    g.drawEllipse (r.reduced (0.6f), 1.2f);
    g.setFont (font (11.0f, Weight::bold));
    g.drawText ("i", r, juce::Justification::centred);
}

// ------------------------------------------------------------------------------------------- Knob

Knob::Knob() : juce::Slider (juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox)
{
    setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
}

void Knob::repaintAround()
{
    if (auto* parent = getParentComponent())
        parent->repaint (getBounds().expanded (18, 28));
}

void Knob::anchorAt (juce::Point<float> p, bool fineSteps)
{
    anchor = p;
    anchorProportion = valueToProportionOfLength (getValue());
    fine = fineSteps;
}

void Knob::mouseEnter (const juce::MouseEvent& e)
{
    juce::Slider::mouseEnter (e);
    repaintAround();
}

void Knob::mouseExit (const juce::MouseEvent& e)
{
    juce::Slider::mouseExit (e);
    repaintAround();
}

void Knob::mouseDown (const juce::MouseEvent& e)
{
    // The slider begins the host gesture (and handles a double-click or the popup menu); the drag is ours.
    juce::Slider::mouseDown (e);
    dragging = isEnabled() && ! e.mods.isPopupMenu() && getMaximum() > getMinimum();
    anchorAt (e.position, e.mods.isShiftDown());
    repaintAround();
}

void Knob::mouseDrag (const juce::MouseEvent& e)
{
    if (! dragging)
        return;
    if (e.mods.isShiftDown() != fine)
        anchorAt (e.position, e.mods.isShiftDown());
    // Up or right raises it: 220 px for the whole travel, 1100 px with Shift.
    const auto moved = static_cast<double> ((e.position.x - anchor.x) + (anchor.y - e.position.y));
    const auto proportion = juce::jlimit (0.0, 1.0, anchorProportion + moved / (fine ? 1100.0 : 220.0));
    setValue (proportionOfLengthToValue (proportion), juce::sendNotificationSync);
}

void Knob::mouseUp (const juce::MouseEvent& e)
{
    juce::Slider::mouseUp (e);
    dragging = false;
    repaintAround();
}

// ------------------------------------------------------------------------------------------- KnobStrip

KnobStrip::KnobStrip() : accent (colours::fromIr)
{
    const auto make = [] (juce::String id, juce::String label) {
        Knob k { std::move (id), std::move (label), {}, std::make_unique<ui::Knob>() };
        k.slider->setRange (0.0, 1.0);
        k.slider->setComponentID (k.id);     // the editor attaches every slider whose ID is a parameter id
        return k;
    };

    groups.resize (5);
    groups[0].title = "TIME";
    groups[1].title = "SPACE";
    groups[2].title = "LEVELS";
    groups[3].title = "TONE";
    groups[4].title = "OUTPUT";
    groups[0].knobs.push_back (make ("predelay", "Pre-delay"));
    groups[0].knobs.push_back (make ("decay", "Decay"));
    groups[0].knobs.push_back (make ("bassDecay", "Bass decay"));
    groups[0].knobs.push_back (make ("trebleDecay", "Treble decay"));
    groups[1].knobs.push_back (make ("size", "Size"));
    groups[1].knobs.push_back (make ("diffusion", "Diffusion"));
    groups[1].knobs.push_back (make ("width", "Width"));
    groups[2].hasDirectSwitch = true;
    groups[2].knobs.push_back (make ("direct", "Direct"));
    groups[2].knobs.push_back (make ("early", "Early"));
    groups[2].knobs.push_back (make ("late", "Late"));
    groups[3].knobs.push_back (make ("low", "Low"));
    groups[3].knobs.push_back (make ("high", "High"));
    groups[3].knobs.push_back (make ("lowCut", "Low cut"));
    groups[3].knobs.push_back (make ("highCut", "High cut"));
    groups[4].knobs.push_back (make ("mix", "Mix"));
    groups[4].knobs.push_back (make ("output", "Output"));

    for (auto& g : groups)
        for (auto& k : g.knobs)
        {
            k.hero = k.id == "decay" || k.id == "size" || k.id == "mix";
            addAndMakeVisible (*k.slider);
        }

    directMode.setVertical (true);
    directMode.setTooltips ({ "The direct sound as the matched room has it.",
                              "The direct sound is your dry input: Mix then sets the balance." });
    directMode.onChange = [this] (int index) {
        if (onEdit != nullptr)
            onEdit ("directMode", static_cast<float> (index), Gesture::single);
    };
    addAndMakeVisible (directMode);
}

void KnobStrip::setModel (const ViewModel& m)
{
    setAccent (accentFor (m));
    for (auto& g : groups)
        for (auto& k : g.knobs)
        {
            const auto* p = m.param (k.id);
            if (p == nullptr)
                continue;
            auto& s = *k.slider;

            // The host owns an attached slider's range and value; only the snapshot tool's sliders are set here.
            if (! s.getProperties().contains ("attached"))
            {
                // Pre-delay's host range is square law (more travel at short times); the model only flags log.
                const auto scale = p->logScale ? juce::String ("log") : k.id == "predelay" ? juce::String ("square") : juce::String ("linear");
                const auto key = juce::String (p->lo) + "|" + juce::String (p->hi) + "|" + scale;
                if (s.getProperties()["range"].toString() != key && p->hi > p->lo)
                {
                    juce::NormalisableRange<double> range (p->lo, p->hi);
                    if (scale == "log" && p->lo > 0.0f)
                        range = { p->lo, p->hi,
                                  [] (double a, double b, double x) { return a * std::pow (b / a, x); },
                                  [] (double a, double b, double v) { return std::log (v / a) / std::log (b / a); } };
                    else if (scale == "square")
                        range = { p->lo, p->hi,
                                  [] (double a, double b, double x) { return a + (b - a) * x * x; },
                                  [] (double a, double b, double v) { return std::sqrt (juce::jmax (0.0, (v - a) / (b - a))); } };
                    s.setNormalisableRange (range);
                    s.getProperties().set ("range", key);
                }
                s.setValue (p->value, juce::dontSendNotification);
            }

            // The match tick sits at the neutral value of a control that comes from the match. The others' arcs
            // start at their off end (high cut at the top, output at 0 dB, mix at 0 %).
            const auto neutral = static_cast<float> (s.valueToProportionOfLength (p->neutral));
            const auto match = p->fromMatch ? neutral : -1.0f;
            const auto origin = p->fromMatch || k.id == "mix" ? 0.0f : juce::jlimit (0.0f, 1.0f, neutral);
            setKnobDisplay (k.id, p->text, match, origin);
            if (s.getTooltip() != p->tooltip)
                s.setTooltip (p->tooltip);
            if (k.active != p->active)
            {
                k.active = p->active;
                s.setAlpha (k.active ? 1.0f : 0.35f);
                const auto b = s.getBounds();
                repaint (b.withY (directLabel.getY()).withBottom (readoutTop + readoutHeight + 2).expanded (16, 0));
            }
        }

    if (const auto* p = m.param ("directMode"))
        directMode.setSelected (p->value >= 0.5f ? 1 : 0);
}

void KnobStrip::setAccent (juce::Colour c)
{
    if (accent == c)
        return;
    accent = c;
    directMode.setAccent (c);
    for (auto& g : groups)
        for (auto& k : g.knobs)
        {
            k.slider->getProperties().set ("accent", c.toString());
            k.slider->repaint();
        }
}

void KnobStrip::setKnobDisplay (const juce::String& id, const juce::String& valueText, float match, float origin)
{
    for (auto& g : groups)
        for (auto& k : g.knobs)
            if (k.id == id)
            {
                auto& props = k.slider->getProperties();
                const auto changed = k.value != valueText || ! props.contains ("origin")
                                     || ! juce::exactlyEqual (static_cast<float> (props["origin"]), origin)
                                     || (match >= 0.0f) != props.contains ("match")
                                     || (match >= 0.0f && ! juce::exactlyEqual (static_cast<float> (props["match"]), match));
                if (! changed)
                    return;
                const auto textChanged = k.value != valueText;
                k.value = valueText;
                if (match >= 0.0f)
                    props.set ("match", match);
                else
                    props.remove ("match");
                props.set ("origin", origin);
                k.slider->repaint();
                if (textChanged)
                {
                    const auto b = k.slider->getBounds();
                    repaint (b.withY (readoutTop - 2).withHeight (readoutHeight + 4).expanded (16, 0));
                }
                return;
            }
}

juce::StringArray KnobStrip::knobIds() const
{
    juce::StringArray ids;
    for (const auto& g : groups)
        for (const auto& k : g.knobs)
            ids.add (k.id);
    return ids;
}

juce::Slider* KnobStrip::slider (const juce::String& id)
{
    for (auto& g : groups)
        for (auto& k : g.knobs)
            if (k.id == id)
                return k.slider.get();
    return nullptr;
}

void KnobStrip::resized()
{
    auto area = getLocalBounds().reduced (spacing, 0);
    const auto groupUnits = [] (const Group& g) {
        int w = g.hasDirectSwitch ? switchWidth : 0;
        for (const auto& k : g.knobs)
            w += k.hero ? heroCellWidth : cellWidth;
        return w;
    };
    int units = 0;
    for (const auto& g : groups)
        units += groupUnits (g);
    const auto spare = juce::jmax (0, area.getWidth() - units) / static_cast<int> (groups.size());

    // Rows: group title, knob label, knob, readout. Every knob shares one centre line and the readouts one top edge,
    // the three large ones included; the rows sit centred in whatever height there is.
    const auto knobTop = juce::jmax (48, (getHeight() - knobSize - readoutHeight) / 2 + 10);
    const auto centreY = knobTop + knobSize / 2;
    readoutTop = centreY + heroKnobSize / 2 + 3;
    for (auto& g : groups)
    {
        g.area = area.removeFromLeft (groupUnits (g) + spare);
        auto inner = g.area.reduced (spare / 2, 0);
        if (g.hasDirectSwitch)
        {
            const auto sw = inner.removeFromLeft (switchWidth);
            directMode.setBounds (sw.getX() + 8, knobTop + 1, switchWidth - 16, readoutTop + readoutHeight - knobTop - 1);
            directLabel = { sw.getX(), knobTop - 22, switchWidth, 16 };
        }
        for (auto& k : g.knobs)
        {
            const auto size = k.hero ? heroKnobSize : knobSize;
            const auto cell = inner.removeFromLeft (k.hero ? heroCellWidth : cellWidth);
            k.slider->setBounds (cell.getCentreX() - size / 2, centreY - size / 2, size, size);
        }
    }
}

void KnobStrip::paint (juce::Graphics& g)
{
    paintModule (g, getLocalBounds().toFloat());

    for (size_t gi = 0; gi < groups.size(); ++gi)
    {
        const auto& grp = groups[gi];
        if (gi > 0)
        {
            // An engraved line between the groups.
            const auto x = static_cast<float> (grp.area.getX());
            g.setColour (juce::Colours::black.withAlpha (0.55f));
            g.fillRect (juce::Rectangle<float> (x - 0.5f, 16.0f, 1.0f, static_cast<float> (getHeight() - 32)));
            g.setColour (juce::Colours::white.withAlpha (0.05f));
            g.fillRect (juce::Rectangle<float> (x + 0.5f, 16.0f, 1.0f, static_cast<float> (getHeight() - 32)));
        }
        paintSectionTitle (g, grp.title, grp.area.toFloat().withY (8.0f).withHeight (18.0f).reduced (14.0f, 0.0f));

        if (grp.hasDirectSwitch)
        {
            g.setColour (colours::muted);
            g.setFont (font (12.5f, Weight::semibold));
            g.drawText ("Direct mode", directLabel, juce::Justification::centred);
        }

        for (const auto& k : grp.knobs)
        {
            const auto b = k.slider->getBounds();
            const auto hot = k.active && k.slider->isMouseOverOrDragging();
            const auto labelTop = directLabel.getY();
            g.setColour (! k.active ? colours::faint : hot || k.hero ? colours::ink : colours::muted);
            g.setFont (font (k.hero ? 13.5f : 12.5f, Weight::semibold));
            g.drawText (k.label, juce::Rectangle<int> (b.getCentreX() - 40, labelTop, 80, 16), juce::Justification::centred);

            // The reading, on a small display under the knob; lit in the accent while the knob is touched.
            const auto w = k.hero ? 68.0f : 58.0f;
            const auto readout = juce::Rectangle<float> (static_cast<float> (b.getCentreX()) - w / 2.0f, static_cast<float> (readoutTop),
                                                         w, static_cast<float> (readoutHeight));
            paintTray (g, readout, 3.0f);
            g.setColour (! k.active ? colours::faint : hot ? accent : colours::ink);
            g.setFont (font (13.0f, Weight::semibold));
            g.drawText (k.value, readout.reduced (2.0f, 0.0f), juce::Justification::centred, true);
        }
    }
}
} // namespace roommatch::ui
