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

/** A key in the interface's style. Primary: lit in the accent (one per area). Secondary: a plain key. Quiet: text
    only until hovered. Optionally a leading indicator light (the Listen button's, lit and pulsing while live) and a
    trailing chevron (a menu). */
class PillButton final : public juce::Button, private juce::Timer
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
    void timerCallback() override;

    Style style;
    juce::Colour accent, dot;
    bool chevron = false, live = false;
    float pulse = 0.0f;         // the live light's phase (0..1), advanced at 30 Hz while live
};

/** A row (or column) of mutually exclusive choices: keys in a recessed tray, the selected one raised with a lit strip;
    disabled ones are drawn faint and ignore clicks. `tabs` draws page tabs instead: capitals with a lit bar under the
    selected one. */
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

/** An on/off latching key with an indicator light and its label. The state comes from the model (setToggleState); a
    click only reports it. */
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

/** A rotary control for a host parameter (its component ID is the parameter id). Drag up or right to raise it; hold
    Shift for fine steps (a fifth of the travel; pressing or releasing Shift mid-drag continues from where the knob
    is, so it never jumps). A double-click returns it to the match (the attachment sets that value). Its parent is
    repainted around it when the mouse enters, leaves, presses or releases it, so a label or readout drawn there can
    follow the hover and the drag. */
class Knob final : public juce::Slider
{
public:
    Knob();

    void mouseEnter (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

private:
    void repaintAround();
    void anchorAt (juce::Point<float>, bool fineSteps);

    juce::Point<float> anchor;
    double anchorProportion = 0.0;
    bool fine = false, dragging = false;
};

// ------------------------------------------------------------------------------------------- knob strip

/** The engineer's 16 controls in five groups, plus the Direct-mode switch. Each knob shows its name, the value the
    engine runs (the model's parameter text) on a small readout, lit while the knob is touched, a tooltip saying
    exactly what it does and, for controls that come from the match, a marker at the matched position. Decay, Size and
    Mix, which shape the room most, are drawn larger. A knob that does nothing in the current Direct mode is dimmed. The knobs are juce::Sliders whose component IDs are the parameter ids: the editor attaches them to the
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
        bool hero = false;      // one of the three that shape the room most (Decay, Size, Mix): a larger knob
    };
    struct Group
    {
        juce::String title;
        std::vector<Knob> knobs;
        bool hasDirectSwitch = false;
        juce::Rectangle<int> area;
    };

    int readoutTop = 0;         // the readouts' common top edge (logical pixels)
    std::vector<Group> groups;
    SegmentedControl directMode { { "Matched", "From input" } };
    juce::Rectangle<int> directLabel;
    juce::Colour accent;
};
} // namespace roommatch::ui
