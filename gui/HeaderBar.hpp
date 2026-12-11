#pragma once

#include <functional>

#include <juce_gui_basics/juce_gui_basics.h>

#include "Controls.hpp"
#include "Interaction.hpp"
#include "ViewModel.hpp"

namespace roommatch::ui
{
/** The output peak meter: a row of lights over -60..0 dBFS (green, amber above -12 dB, red above -3 dB) with
    meter ballistics (the bar falls at 24 dB/s) and a peak light held for 1.5 s, and the held peak in dB. Fed at the
    editor's 30 Hz; repaints only when a light or the reading changes. */
class PeakMeter final : public juce::Component, public juce::SettableTooltipClient
{
public:
    PeakMeter();
    void setLevel (float dbfs);
    void paint (juce::Graphics&) override;

private:
    static constexpr int segments = 24;
    float barDb = -60.0f, holdDb = -60.0f;
    double lastMs = 0.0, holdMs = 0.0;
    int shownLit = -1, shownHold = -1, shownText = 1000;
};

/** The header, one row: the brand (the mark and the name), the page tabs, Reset to match, Monitor (what you hear),
    Audition (what feeds the reverb), the Listen button (its light breathes while listening), the output meter and the
    Learn button. Message thread only. */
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
    SegmentedControl tabs { { "Match", "Tune", "Engine" }, SegmentedControl::Style::tabs };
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
