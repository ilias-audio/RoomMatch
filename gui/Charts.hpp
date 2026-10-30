#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "ViewModel.hpp"

namespace roommatch::ui
{
/** A dark panel with a title, tab labels and a plot area; subclasses draw the plot. Clicking a tab label shows
    that tab. */
class ChartPanel : public juce::Component
{
public:
    ChartPanel (juce::String title, juce::StringArray tabs = {}, int activeTab = 0);

    void setModel (const ViewModel* m) { model = m; repaint(); }
    void setActiveTab (int index) { activeTab = index; repaint(); }
    int getActiveTab() const noexcept { return activeTab; }
    /** Where tab `index` is drawn and clicked, in this component's coordinates (empty if there is none). */
    juce::Rectangle<float> tabBounds (int index) const;

    void paint (juce::Graphics&) final;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;

protected:
    virtual void paintPlot (juce::Graphics&, juce::Rectangle<float> area) = 0;
    /** A short line in place of a plot that has no data (e.g. no reference to compare with). */
    void paintNote (juce::Graphics&, juce::Rectangle<float> area, const juce::String& text) const;

    const ViewModel* model = nullptr;
    int activeTab = 0;

private:
    int tabAt (juce::Point<float>) const;

    juce::String title;
    juce::StringArray tabs;
    std::vector<juce::Rectangle<float>> tabAreas;     // laid out by resized, right-aligned in the title row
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

/** Broadband energy decay curves: the reference (with its noise floor) and the matched reverb; or, on the second
    tab, the energy of their first 100 ms in 1 ms frames (the direct sound and the first reflections). */
class EnergyChart final : public ChartPanel
{
public:
    EnergyChart();

private:
    void paintPlot (juce::Graphics&, juce::Rectangle<float>) override;
    void paintFirst100ms (juce::Graphics&, juce::Rectangle<float>);
};

/** Energy decay relief as a heatmap, time across, frequency up (log): the reference's, the match's, or the match's
    minus the reference's. */
class ReliefChart final : public ChartPanel
{
public:
    ReliefChart();

private:
    void paintPlot (juce::Graphics&, juce::Rectangle<float>) override;
    juce::Image image;
};

/** 1/24-octave power response of the reference and the matched reverb, re 1 kHz; or, on the other tabs, the
    third-octave levels of their direct sound, early reflections or late reverb. */
class SpectrumChart final : public ChartPanel
{
public:
    SpectrumChart();

private:
    void paintPlot (juce::Graphics&, juce::Rectangle<float>) override;
};

/** The numbers row: each value of the matched reverb with the reference's in brackets; hovering one says what it
    measures. */
class NumbersRow final : public juce::Component, public juce::TooltipClient
{
public:
    void setModel (const ViewModel* m) { model = m; repaint(); }
    void paint (juce::Graphics&) override;
    juce::String getTooltip() override;

private:
    const ViewModel* model = nullptr;
};
} // namespace roommatch::ui
