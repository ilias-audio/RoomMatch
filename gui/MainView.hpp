#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "Charts.hpp"
#include "Controls.hpp"
#include "Theme.hpp"
#include "ViewModel.hpp"

namespace roommatch::ui
{
/** The whole interface at 1280 x 800 (it scales): header, reference card, four graphs, the numbers row, the
    knob strip and the status bar. */
class MainView final : public juce::Component
{
public:
    static constexpr int defaultWidth = 1280, defaultHeight = 800;

    MainView();
    ~MainView() override;

    void setModel (const ViewModel&);
    const ViewModel& getModel() const noexcept { return model; }
    KnobStrip& knobs() noexcept { return knobStrip; }

    /** The card's Fine-tune switch (impulse responses only) and its Reset button. */
    std::function<void (bool on)> onFineTuneChange;
    std::function<void()> onResetToMatch;
    std::function<void()> onMatchButton;          // the card's button: choose a file to match

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;

private:
    void paintHeader (juce::Graphics&, juce::Rectangle<float>);
    void paintCard (juce::Graphics&, juce::Rectangle<float>);
    void paintStatus (juce::Graphics&, juce::Rectangle<float>);

    LookAndFeel lookAndFeel;
    ViewModel model;
    DecayChart decay;
    EnergyChart energy;
    ReliefChart relief;
    SpectrumChart spectrum;
    NumbersRow numbers;
    KnobStrip knobStrip;
    juce::Rectangle<int> headerArea, cardArea, statusArea;
    juce::Rectangle<float> fineTuneHit, resetHit, matchHit;     // laid out by paintCard
};
} // namespace roommatch::ui
