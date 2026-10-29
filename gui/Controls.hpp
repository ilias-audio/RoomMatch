#pragma once

#include <functional>
#include <memory>
#include <vector>

#include <juce_gui_basics/juce_gui_basics.h>

namespace roommatch::ui
{
/** The engineer's 16 controls in five groups, plus the Direct-mode switch. Each knob shows its name, its
    value in plain units and, for controls that come from the match, a tick at the matched position. */
class KnobStrip final : public juce::Component
{
public:
    KnobStrip();

    void setAccent (juce::Colour);
    /** position and match in [0, 1]; match < 0 means the control has no matched value, and its arc then starts
        at `origin` (its off end). */
    void setKnob (const juce::String& id, float position, const juce::String& valueText, float match = -1.0f,
                  float origin = 0.0f);
    /** As setKnob, leaving the slider's value alone (when a parameter attachment owns it). */
    void setKnobDisplay (const juce::String& id, const juce::String& valueText, float match = -1.0f, float origin = 0.0f);
    void setDirectMatched (bool matched);
    juce::Slider* slider (const juce::String& id);
    juce::StringArray knobIds() const;

    /** Called when the Direct-mode switch is clicked: true for Matched, false for From input. */
    std::function<void (bool matched)> onDirectModeChange;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;

private:
    struct Knob
    {
        juce::String id, label, value;
        std::unique_ptr<juce::Slider> slider;
    };
    struct Group
    {
        juce::String title;
        std::vector<Knob> knobs;
        bool hasDirectSwitch = false;
        juce::Rectangle<int> area;
    };

    std::vector<Group> groups;
    bool directMatched = true;
    juce::Rectangle<int> directSwitch;
    juce::Colour accent;
};
} // namespace roommatch::ui
