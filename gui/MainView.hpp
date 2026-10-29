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
    KnobStrip& knobs() noexcept { return knobStrip; }

    void paint (juce::Graphics&) override;
    void resized() override;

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
};
} // namespace roommatch::ui
