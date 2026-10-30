#pragma once

#include <array>

#include <juce_gui_basics/juce_gui_basics.h>

#include "Charts.hpp"
#include "Controls.hpp"
#include "RoomDetails.hpp"
#include "Theme.hpp"
#include "ViewModel.hpp"

namespace roommatch::ui
{
/** The whole interface at 1280 x 800 (it scales): header, reference card, four graphs, the numbers row, the
    knob strip and the status bar. Room details opens over the graphs. */
class MainView final : public juce::Component, public juce::TooltipClient
{
public:
    static constexpr int defaultWidth = 1280, defaultHeight = 800;

    MainView();
    ~MainView() override;

    void setModel (const ViewModel&);
    /** Only the listening state: repaints the header and the card, not the graphs. */
    void setTransport (const ViewModel::Transport&);
    const ViewModel& getModel() const noexcept { return model; }
    KnobStrip& knobs() noexcept { return knobStrip; }

    void showDetails (bool);
    bool detailsShown() const noexcept { return details.isVisible(); }

    /** The card's Fine-tune switch (impulse responses only) and its Reset button. */
    std::function<void (bool on)> onFineTuneChange;
    std::function<void()> onResetToMatch;
    std::function<void()> onMatchButton;          // the card's button: choose a file to match
    std::function<void()> onPlayFile;             // the card's play button: the loaded file, or stop it

    // The header. Menus open from the screen area given (the view may be scaled).
    std::function<void (ViewModel::Monitor)> onMonitorChange;
    std::function<void()> onSourcePlay;                          // the source chip's play / stop button
    std::function<void (juce::Rectangle<int>)> onSourceMenu;     // the rest of it: what to play
    std::function<void (juce::Rectangle<int>)> onKindMenu;       // the file's chip: match it as the other kind

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    juce::String getTooltip() override;

private:
    void paintHeader (juce::Graphics&, juce::Rectangle<float>);
    void paintCard (juce::Graphics&, juce::Rectangle<float>);
    void paintStatus (juce::Graphics&, juce::Rectangle<float>);
    juce::Rectangle<int> screenArea (juce::Rectangle<float>) const;

    LookAndFeel lookAndFeel;
    ViewModel model;
    DecayChart decay;
    EnergyChart energy;
    ReliefChart relief;
    SpectrumChart spectrum;
    NumbersRow numbers;
    KnobStrip knobStrip;
    RoomDetails details;
    juce::Rectangle<int> headerArea, cardArea, statusArea;
    // Laid out by paintHeader and paintCard.
    std::array<juce::Rectangle<float>, 3> monitorHit;
    juce::Rectangle<float> kindHit, sourcePlayHit, sourceMenuHit, outputHit;
    juce::Rectangle<float> fineTuneHit, fineTuneInfoHit, resetHit, matchHit, detailsHit, playFileHit;
};
} // namespace roommatch::ui
