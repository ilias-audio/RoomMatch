#pragma once

#include <functional>
#include <memory>
#include <vector>

#include <juce_gui_basics/juce_gui_basics.h>

#include "Interaction.hpp"
#include "ViewModel.hpp"

namespace roommatch::ui
{
// ------------------------------------------------------------------------------------------- small widgets

/** A rounded button in the interface's style. Primary: filled with the accent (one per area). Secondary: an outlined
    well. Quiet: text only until hovered. Optionally a leading dot (the Listen button's red light) and a trailing
    chevron (a menu). */
class PillButton final : public juce::Button
{
public:
    enum class Style { primary, secondary, quiet };

    PillButton (const juce::String& buttonText, Style);

    void setStyle (Style);
    void setAccent (juce::Colour);
    void setDot (juce::Colour);                 // transparent: no dot
    void setChevron (bool);
    void setLive (bool);                        // outlined and tinted in the live colour (listening)
    float getIdealWidth() const;                // text, dot, chevron and padding (logical pixels)

    void paintButton (juce::Graphics&, bool highlighted, bool down) override;

private:
    Style style;
    juce::Colour accent, dot;
    bool chevron = false, live = false;
};

/** A row (or column) of mutually exclusive choices. The selected one is filled; disabled ones are drawn faint and
    ignore clicks. `tabs` draws page tabs instead: text with an accent bar under the selected one. */
class SegmentedControl final : public juce::Component, public juce::TooltipClient
{
public:
    enum class Style { pills, tabs };

    explicit SegmentedControl (juce::StringArray items, Style = Style::pills);

    void setSelected (int index);               // no callback
    int getSelected() const noexcept { return selected; }
    void setItemEnabled (int index, bool enabled);
    void setAccent (juce::Colour);
    void setVertical (bool);
    void setTooltips (juce::StringArray);       // one per item, shown on hover
    float getIdealWidth() const;                // horizontal layout (logical pixels)

    /** A click on an enabled item that is not already selected. */
    std::function<void (int index)> onChange;

    juce::String getTooltip() override;
    void paint (juce::Graphics&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;

private:
    juce::Rectangle<float> itemBounds (int index) const;
    int itemAt (juce::Point<float>) const;
    float itemWidth (int index) const;

    juce::StringArray items, tooltips;
    std::vector<bool> enabled;
    Style style;
    juce::Colour accent;
    int selected = 0, hovered = -1;
    bool vertical = false;
};

/** An on/off switch with its label. The state comes from the model (setToggleState); a click only reports it. */
class SwitchButton final : public juce::Button
{
public:
    explicit SwitchButton (const juce::String& label);
    void setAccent (juce::Colour);
    void paintButton (juce::Graphics&, bool highlighted, bool down) override;

private:
    juce::Colour accent;
};

/** A small round "i" that explains something on hover. */
class InfoDot final : public juce::Component, public juce::SettableTooltipClient
{
public:
    void paint (juce::Graphics&) override;
};

// ------------------------------------------------------------------------------------------- knob strip

/** The engineer's 16 controls in five groups, plus the Direct-mode switch. Each knob shows its name, the value the
    engine runs (the model's parameter text), a tooltip saying exactly what it does and, for controls that come from
    the match, a tick at the matched position. A knob that does nothing in the current Direct mode is dimmed. The knobs are juce::Sliders whose component IDs are the parameter ids: the editor attaches them to the
    host parameters and marks them with the property "attached"; an unattached slider (the snapshot tool) takes its
    range and value from the model instead. */
class KnobStrip final : public juce::Component
{
public:
    KnobStrip();

    /** Reads the knobs' texts, match ticks and (unattached sliders only) ranges and values, the accent, and the
        Direct-mode switch from the model. Repaints only what changed. */
    void setModel (const ViewModel&);

    juce::Slider* slider (const juce::String& id);
    juce::StringArray knobIds() const;

    /** The Direct-mode switch: ("directMode", 0 = Matched or 1 = From input, Gesture::single). */
    EditFn onEdit;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void setAccent (juce::Colour);
    /** One knob's value text and match tick (`match` in [0, 1], < 0 for none; its arc then starts at `origin`). */
    void setKnobDisplay (const juce::String& id, const juce::String& valueText, float match, float origin);

    struct Knob
    {
        juce::String id, label, value;
        std::unique_ptr<juce::Slider> slider;
        bool active = true;     // false: it does nothing in the current Direct mode, drawn dimmed
    };
    struct Group
    {
        juce::String title;
        std::vector<Knob> knobs;
        bool hasDirectSwitch = false;
        juce::Rectangle<int> area;
    };

    std::vector<Group> groups;
    SegmentedControl directMode { { "Matched", "From input" } };
    juce::Rectangle<int> directLabel;
    juce::Colour accent;
};
} // namespace roommatch::ui
