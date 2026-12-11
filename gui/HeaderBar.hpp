#pragma once

#include <functional>

#include <juce_gui_basics/juce_gui_basics.h>

#include "Controls.hpp"
#include "Interaction.hpp"
#include "ViewModel.hpp"

namespace roommatch::ui
{
/** The output peak meter: a short bar over -60..0 dBFS and the peak in dB. Repaints only when the drawn level moves
    (half-dB steps). */
class PeakMeter final : public juce::Component, public juce::SettableTooltipClient
{
public:
    PeakMeter();
    void setLevel (float dbfs);
    void paint (juce::Graphics&) override;

private:
    float shownDb = -1000.0f;
};

/** The header, one row: the wordmark, the page tabs, Reset to match, Monitor (what you hear), Audition (what feeds
    the reverb), the Listen button, the output meter and the Learn button. Message thread only. */
class HeaderBar final : public juce::Component
{
public:
    HeaderBar();

    /** Reads the switches, the listening state and the meter from the model; repaints only what changed. */
    void setModel (const ViewModel&);
    void setPage (Page);
    void setLearnOpen (bool);

    std::function<void (Page)> onPage;
    EditFn onEdit;                         // ("monitor", 0..2) and ("audition", 0..3), Gesture::single
    std::function<void()> onListen, onLearn, onResetToMatch;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    SegmentedControl tabs { { "Room", "Engine", "Analysis" }, SegmentedControl::Style::tabs };
    SegmentedControl monitor { { "Reference", "Match", "Dry" } };
    SegmentedControl audition { { "Input", "Voice", "Drums", "Clicks" } };
    PillButton reset { "Reset to match", PillButton::Style::secondary };
    PillButton listen { "Listen", PillButton::Style::secondary };
    PillButton learn { "Learn", PillButton::Style::secondary };
    PeakMeter meter;
    juce::Rectangle<int> wordmark, monitorLabel, auditionLabel;
    juce::Colour accent;
    bool listening = false;
    juce::String listenText;
};
} // namespace roommatch::ui
