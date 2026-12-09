#pragma once

#include <functional>
#include <vector>

#include <juce_gui_basics/juce_gui_basics.h>

#include "Interaction.hpp"
#include "ViewModel.hpp"

namespace roommatch::ui
{
/** "What is reverb matching?": a guided tour in a few steps, drawn as a panel over the right-hand side of the window.
    Each step has a title, a few plain sentences, and optional "Try it" buttons that switch the page or set the
    Monitor and Audition switches, so a visitor hears what the step describes. Back / Next / Close. The text shrinks
    a little rather than clip when the panel is short. Message thread only. */
class LearnPanel final : public juce::Component
{
public:
    LearnPanel();
    ~LearnPanel() override;

    void setModel (const ViewModel*);

    static int numSteps();
    int getStep() const noexcept { return step; }
    void setStep (int);

    std::function<void()> onClose;
    std::function<void (Page)> onShowPage;   // a step shows the page it talks about
    EditFn onEdit;                           // a step's "Try it": e.g. monitor = Reference, audition = Clicks
    /** Optional: the last step's "Try it" starts or stops listening to the live input (hidden while not set). */
    std::function<void()> onListen;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

private:
    struct Try
    {
        juce::String label;
        std::function<void()> action;
        std::function<bool (const ViewModel&)> isOn;    // lit while the plugin is in the state the button sets
        std::function<bool()> available;                 // shown only when this is true (when set)
        juce::String group;                              // buttons of a group share a row, led by its name
    };
    struct Step
    {
        juce::String title;
        juce::StringArray paragraphs;     // *words between asterisks* are drawn in semibold
        std::vector<Try> tries;
    };

    void layoutStep();
    int hitAt (juce::Point<float>) const;     // -1 none, 0 close, 1 back, 2 next, 10 + i a "Try it" button

    void setMonitor (ViewModel::Monitor);
    void setAudition (ViewModel::Audition);

    const ViewModel* model = nullptr;
    int step = 0;
    std::vector<Step> steps;

    // Laid out by layoutStep().
    float bodySize = 15.0f, sketchHeight = 0.0f;
    juce::TextLayout titleLayout;
    std::vector<juce::TextLayout> paragraphLayouts;
    std::vector<juce::Rectangle<float>> paragraphAreas;
    juce::Rectangle<float> sketchArea, titleArea, tryLabelArea, closeArea, backArea, nextArea, progressArea;
    std::vector<juce::Rectangle<float>> tryAreas;
    std::vector<std::pair<juce::String, juce::Rectangle<float>>> groupLabels;
    std::vector<int> tryIndex;     // which Try each area shows (unavailable ones are skipped)
    int hover = -1, pressed = -1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LearnPanel)
};
} // namespace roommatch::ui
