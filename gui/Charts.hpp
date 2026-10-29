#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "ViewModel.hpp"

namespace roommatch::ui
{
/** A dark panel with a title, tab labels and a plot area; subclasses draw the plot. */
class ChartPanel : public juce::Component
{
public:
    ChartPanel (juce::String title, juce::StringArray tabs = {}, int activeTab = 0);

    void setModel (const ViewModel* m) { model = m; repaint(); }
    void setActiveTab (int index) { activeTab = index; repaint(); }

    void paint (juce::Graphics&) final;

protected:
    virtual void paintPlot (juce::Graphics&, juce::Rectangle<float> area) = 0;

    const ViewModel* model = nullptr;
    int activeTab = 0;

private:
    juce::String title;
    juce::StringArray tabs;
};

/** Decay time per octave: the reference's measured T30 (dots), the knob curve (line), the reverb's measured
    T30 (filled dots) and a strip of how much longer or shorter each band rings than the reference. */
class DecayChart final : public ChartPanel
{
public:
    DecayChart();

private:
    void paintPlot (juce::Graphics&, juce::Rectangle<float>) override;
};

/** Broadband energy decay curves: the reference (with its noise floor) and the matched reverb. */
class EnergyChart final : public ChartPanel
{
public:
    EnergyChart();

private:
    void paintPlot (juce::Graphics&, juce::Rectangle<float>) override;
};

/** Energy decay relief as a heatmap, time across, frequency up (log). */
class ReliefChart final : public ChartPanel
{
public:
    ReliefChart();

private:
    void paintPlot (juce::Graphics&, juce::Rectangle<float>) override;
    juce::Image image;
};

/** 1/24-octave power response of the reference and the matched reverb, re 1 kHz. */
class SpectrumChart final : public ChartPanel
{
public:
    SpectrumChart();

private:
    void paintPlot (juce::Graphics&, juce::Rectangle<float>) override;
};

/** The numbers row: each value of the matched reverb with the reference's in brackets. */
class NumbersRow final : public juce::Component
{
public:
    void setModel (const ViewModel* m) { model = m; repaint(); }
    void paint (juce::Graphics&) override;

private:
    const ViewModel* model = nullptr;
};
} // namespace roommatch::ui
