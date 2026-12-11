#include "Controls.hpp"

#include <cmath>

#include "Theme.hpp"

namespace roommatch::ui
{
namespace
{
constexpr int knobSize = 50;
constexpr int cellWidth = 68;
constexpr int switchWidth = 96;
constexpr float buttonRadius = 6.0f;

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
        repaint();
    }
}

float PillButton::getIdealWidth() const
{
    return 28.0f + textWidth (font (13.5f, Weight::semibold), getButtonText()) + (dot.isTransparent() ? 0.0f : 14.0f)
           + (chevron ? 16.0f : 0.0f);
}

void PillButton::paintButton (juce::Graphics& g, bool highlighted, bool down)
{
    const auto r = getLocalBounds().toFloat().reduced (0.5f);
    const auto enabled = isEnabled();
    juce::Colour fill, border = juce::Colours::transparentBlack, textColour = colours::ink;

    if (live)
    {
        fill = colours::live.withAlpha (highlighted ? 0.24f : 0.16f);
        border = colours::live.withAlpha (0.75f);
    }
    else if (style == Style::primary)
    {
        fill = down ? accent.darker (0.15f) : highlighted ? accent.brighter (0.12f) : accent;
        textColour = colours::background;
    }
    else if (style == Style::secondary)
    {
        fill = down ? colours::raised : highlighted ? colours::hover : colours::raised;
        border = highlighted ? colours::gridStrong.brighter (0.3f) : colours::gridStrong;
    }
    else
    {
        fill = highlighted || down ? colours::raised : juce::Colours::transparentBlack;
        textColour = highlighted || getToggleState() ? colours::ink : colours::muted;
    }
    if (getToggleState() && style != Style::primary && ! live)
    {
        fill = accent.withAlpha (0.22f);
        border = accent.withAlpha (0.8f);
        textColour = colours::ink;
    }

    const auto alpha = enabled ? 1.0f : 0.4f;
    g.setColour (fill.withMultipliedAlpha (alpha));
    g.fillRoundedRectangle (r, buttonRadius);
    if (! border.isTransparent())
    {
        g.setColour (border.withMultipliedAlpha (alpha));
        g.drawRoundedRectangle (r, buttonRadius, 1.0f);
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
        g.setColour (dot.withMultipliedAlpha (alpha));
        g.fillEllipse (d.withSizeKeepingCentre (8.0f, 8.0f).withX (d.getX()));
    }
    if (chevron)
        drawChevron (g, area.removeFromRight (chevW).withTrimmedLeft (6.0f), textColour.withMultipliedAlpha (alpha * 0.8f));
    g.setColour (textColour.withMultipliedAlpha (alpha));
    g.setFont (f);
    g.drawText (label, area, juce::Justification::centredLeft, true);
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
    const auto f = style == Style::tabs ? font (14.5f, Weight::semibold) : font (13.0f, Weight::semibold);
    return textWidth (f, items[index]) + (style == Style::tabs ? 28.0f : 22.0f);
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
    {
        g.setColour (colours::background);
        g.fillRoundedRectangle (getLocalBounds().toFloat(), buttonRadius + 1.0f);
        g.setColour (colours::grid.brighter (0.2f));
        g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (0.5f), buttonRadius + 1.0f, 1.0f);
    }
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
                g.setColour (accent.withAlpha (canClick ? 0.26f : 0.12f));
                g.fillRoundedRectangle (r, buttonRadius - 1.0f);
                g.setColour (accent.withAlpha (canClick ? 0.6f : 0.25f));
                g.drawRoundedRectangle (r.reduced (0.5f), buttonRadius - 1.0f, 1.0f);
            }
            else if (hot)
            {
                g.setColour (colours::raised);
                g.fillRoundedRectangle (r, buttonRadius - 1.0f);
            }
            g.setFont (font (13.0f, on ? Weight::semibold : Weight::regular));
        }
        else
        {
            if (on)
            {
                g.setColour (accent);
                g.fillRoundedRectangle (r.reduced (12.0f, 0.0f).removeFromBottom (3.0f), 1.5f);
            }
            g.setFont (font (14.5f, Weight::semibold));
        }
        g.setColour (! canClick ? colours::faint : on || hot ? colours::ink : colours::muted);
        g.drawText (items[i], style == Style::tabs ? r.withTrimmedBottom (2.0f) : r, juce::Justification::centred, true);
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

void SwitchButton::paintButton (juce::Graphics& g, bool highlighted, bool)
{
    auto r = getLocalBounds().toFloat();
    const auto on = getToggleState();
    const auto track = r.removeFromLeft (34.0f).withSizeKeepingCentre (32.0f, 18.0f);
    g.setColour (on ? accent : highlighted ? colours::hover.brighter (0.2f) : colours::gridStrong);
    g.fillRoundedRectangle (track, 9.0f);
    g.setColour (colours::ink);
    g.fillEllipse (on ? track.getRight() - 16.0f : track.getX() + 2.0f, track.getY() + 2.0f, 14.0f, 14.0f);
    r.removeFromLeft (8.0f);
    g.setFont (font (14.0f, on ? Weight::semibold : Weight::regular));
    g.setColour (on || highlighted ? colours::ink : colours::muted);
    g.drawText (getButtonText(), r, juce::Justification::centredLeft, true);
}

// ------------------------------------------------------------------------------------------- InfoDot

void InfoDot::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat().withSizeKeepingCentre (15.0f, 15.0f);
    g.setColour (isMouseOver() ? colours::ink : colours::muted);
    g.drawEllipse (r.reduced (0.6f), 1.2f);
    g.setFont (font (11.0f, Weight::bold));
    g.drawText ("i", r, juce::Justification::centred);
}

// ------------------------------------------------------------------------------------------- KnobStrip

KnobStrip::KnobStrip() : accent (colours::fromIr)
{
    const auto make = [] (juce::String id, juce::String label) {
        Knob k { std::move (id), std::move (label), {}, std::make_unique<juce::Slider>() };
        k.slider->setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        k.slider->setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
        k.slider->setRange (0.0, 1.0);
        k.slider->setComponentID (k.id);     // the editor attaches every slider whose ID is a parameter id
        k.slider->setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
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
            addAndMakeVisible (*k.slider);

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
                repaint (b.withY (b.getY() - 18).withHeight (b.getHeight() + 42).expanded (14, 0));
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
                    repaint (b.withY (b.getBottom()).withHeight (22).expanded (14, 0));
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
    int units = 0;
    for (const auto& g : groups)
        units += static_cast<int> (g.knobs.size()) * cellWidth + (g.hasDirectSwitch ? switchWidth : 0);
    const auto spare = juce::jmax (0, area.getWidth() - units) / static_cast<int> (groups.size());

    // Rows: group title, knob label, knob, value; the knobs sit centred in whatever height there is.
    const auto knobTop = juce::jmax (46, (getHeight() - knobSize) / 2 + 6);
    for (auto& g : groups)
    {
        const auto w = static_cast<int> (g.knobs.size()) * cellWidth + (g.hasDirectSwitch ? switchWidth : 0) + spare;
        g.area = area.removeFromLeft (w);
        auto inner = g.area.reduced (spare / 2, 0);
        if (g.hasDirectSwitch)
        {
            const auto sw = inner.removeFromLeft (switchWidth);
            directMode.setBounds (sw.getX() + 8, knobTop - 2, switchWidth - 16, 54);
            directLabel = { sw.getX(), knobTop - 18, switchWidth, 16 };
        }
        for (auto& k : g.knobs)
        {
            const auto cell = inner.removeFromLeft (cellWidth);
            k.slider->setBounds (cell.getCentreX() - knobSize / 2, knobTop, knobSize, knobSize);
        }
    }
}

void KnobStrip::paint (juce::Graphics& g)
{
    g.setColour (colours::panel);
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 8.0f);

    const auto titleFont = font (11.5f, Weight::semibold).withExtraKerningFactor (0.08f);
    for (size_t gi = 0; gi < groups.size(); ++gi)
    {
        const auto& grp = groups[gi];
        if (gi > 0)
        {
            g.setColour (colours::grid.brighter (0.15f));
            g.drawVerticalLine (grp.area.getX(), 14.0f, static_cast<float> (getHeight() - 14));
        }
        g.setColour (colours::muted);
        g.setFont (titleFont);
        g.drawText (grp.title, grp.area.withHeight (28).reduced (14, 0), juce::Justification::bottomLeft);

        if (grp.hasDirectSwitch)
        {
            g.setColour (colours::muted);
            g.setFont (font (12.5f));
            g.drawText ("Direct mode", directLabel, juce::Justification::centred);
        }

        for (const auto& k : grp.knobs)
        {
            const auto b = k.slider->getBounds();
            g.setColour (k.active ? colours::muted : colours::faint);
            g.setFont (font (12.5f));
            g.drawText (k.label, b.withY (b.getY() - 18).withHeight (16).expanded (12, 0), juce::Justification::centred);
            g.setColour (k.active ? colours::ink : colours::faint);
            g.setFont (font (13.0f, Weight::semibold));
            g.drawText (k.value, b.withY (b.getBottom() + 2).withHeight (18).expanded (12, 0), juce::Justification::centred);
        }
    }
}
} // namespace roommatch::ui
