#include "Controls.hpp"

#include "Theme.hpp"

namespace roommatch::ui
{
namespace
{
constexpr int knobSize = 52;
constexpr int cellWidth = 66;
constexpr int switchWidth = 92;
} // namespace

KnobStrip::KnobStrip() : accent (colours::fromIr)
{
    const auto make = [] (juce::String id, juce::String label) {
        Knob k { std::move (id), std::move (label), {}, std::make_unique<juce::Slider>() };
        k.slider->setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        k.slider->setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
        k.slider->setRange (0.0, 1.0);
        return k;
    };

    groups.resize (5);
    groups[0].title = "TIME";
    groups[1].title = "SPACE";
    groups[2].title = "LEVELS";
    groups[3].title = "TONE";
    groups[4].title = "OUT";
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
}

void KnobStrip::setAccent (juce::Colour c)
{
    accent = c;
    for (auto& g : groups)
        for (auto& k : g.knobs)
        {
            k.slider->getProperties().set ("accent", c.toString());
            k.slider->repaint();
        }
}

void KnobStrip::setKnob (const juce::String& id, float position, const juce::String& valueText, float match, float origin)
{
    if (auto* s = slider (id))
        s->setValue (position, juce::dontSendNotification);
    setKnobDisplay (id, valueText, match, origin);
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
                k.value = valueText;
                if (match >= 0.0f)
                    props.set ("match", match);
                else
                    props.remove ("match");
                props.set ("origin", origin);
                k.slider->repaint();
                repaint();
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

void KnobStrip::setDirectMatched (bool matched)
{
    directMatched = matched;
    repaint();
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
    auto area = getLocalBounds().reduced (8, 0);
    int units = 0;
    for (const auto& g : groups)
        units += static_cast<int> (g.knobs.size()) * cellWidth + (g.hasDirectSwitch ? switchWidth : 0);
    const auto spare = juce::jmax (0, area.getWidth() - units) / static_cast<int> (groups.size());

    for (auto& g : groups)
    {
        const auto w = static_cast<int> (g.knobs.size()) * cellWidth + (g.hasDirectSwitch ? switchWidth : 0) + spare;
        g.area = area.removeFromLeft (w);
        auto inner = g.area.reduced (spare / 2, 0).withTrimmedTop (30);
        if (g.hasDirectSwitch)
        {
            inner.removeFromLeft (switchWidth);
            directSwitch = { g.area.getX() + 12, g.area.getY() + 50, switchWidth - 20, 46 };
        }
        for (auto& k : g.knobs)
        {
            auto cell = inner.removeFromLeft (cellWidth);
            k.slider->setBounds (cell.withTrimmedTop (18).withHeight (knobSize).withSizeKeepingCentre (knobSize, knobSize));
        }
    }
}

void KnobStrip::paint (juce::Graphics& g)
{
    g.setColour (colours::panel);
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 6.0f);

    for (size_t gi = 0; gi < groups.size(); ++gi)
    {
        const auto& grp = groups[gi];
        if (gi > 0)
        {
            g.setColour (colours::grid);
            g.drawVerticalLine (grp.area.getX(), 12.0f, static_cast<float> (getHeight() - 12));
        }
        g.setColour (colours::muted);
        g.setFont (font (12.0f, Weight::semibold));
        g.drawText (grp.title, grp.area.withHeight (28).reduced (12, 0), juce::Justification::bottomLeft);

        if (grp.hasDirectSwitch)
        {
            // Direct mode: Matched (the full matched room) or From input (the host's dry signal, with Mix).
            const auto sw = directSwitch.toFloat();
            g.setColour (colours::background);
            g.fillRoundedRectangle (sw, 5.0f);
            const auto half = sw.getHeight() / 2.0f;
            const auto on = directMatched ? sw.withHeight (half) : sw.withTrimmedTop (half);
            g.setColour (accent.withAlpha (0.25f));
            g.fillRoundedRectangle (on.reduced (2.0f), 4.0f);
            g.setFont (font (12.5f));
            g.setColour (directMatched ? colours::ink : colours::muted);
            g.drawText ("Matched", sw.withHeight (half), juce::Justification::centred);
            g.setColour (directMatched ? colours::muted : colours::ink);
            g.drawText ("From input", sw.withTrimmedTop (half), juce::Justification::centred);
            g.setColour (colours::muted);
            g.setFont (font (11.5f));
            g.drawText ("Direct mode", sw.translated (0.0f, -20.0f).withHeight (18.0f), juce::Justification::centred);
        }

        for (const auto& k : grp.knobs)
        {
            const auto b = k.slider->getBounds();
            g.setColour (colours::muted);
            g.setFont (font (12.0f));
            g.drawText (k.label, b.withY (b.getY() - 18).withHeight (16).expanded (10, 0), juce::Justification::centred);
            g.setColour (colours::ink);
            g.setFont (font (13.0f, Weight::semibold));
            g.drawText (k.value, b.withY (b.getBottom() + 2).withHeight (18).expanded (10, 0), juce::Justification::centred);
        }
    }
}

void KnobStrip::mouseDown (const juce::MouseEvent& e)
{
    if (directSwitch.contains (e.getPosition()) && onDirectModeChange != nullptr)
        onDirectModeChange (e.getPosition().y < directSwitch.getCentreY());
}
} // namespace roommatch::ui
