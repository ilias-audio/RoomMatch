#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "Interaction.hpp"
#include "ViewModel.hpp"

namespace roommatch::ui
{
/** A dark panel with a title, optional clickable tabs, a legend and a plot area; subclasses draw the plot. The model
    is owned by the caller (MainView), which repaints a chart only when its data changed. Message thread only. */
class ChartPanel : public juce::Component
{
public:
    ChartPanel (juce::String title, juce::StringArray tabs = {}, int activeTab = 0);

    /** The model to draw (alive while this chart shows it). Repaints. */
    void setModel (const ViewModel* m);
    void setActiveTab (int index);
    int getActiveTab() const noexcept { return activeTab; }

    /** A click on a tab (after the chart switched to it). */
    std::function<void (int index)> onTabChange;

    void paint (juce::Graphics&) final;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;

protected:
    virtual void paintPlot (juce::Graphics&, juce::Rectangle<float> area) = 0;
    /** The title row between the title and the tabs, for a legend (may be empty when the chart is narrow). */
    virtual void paintLegend (juce::Graphics&, juce::Rectangle<float> area);
    virtual void activeTabChanged() {}

    /** Where the plot goes: below the title row, inside the axis labels. */
    juce::Rectangle<float> plotArea() const;

    const ViewModel* model = nullptr;
    int activeTab = 0;
    float axisBottom = 22.0f;     // room under the plot for the x-axis labels

private:
    juce::Rectangle<float> tabBounds (int index) const;
    int tabAt (juce::Point<float>) const;

    juce::String title;
    juce::StringArray tabs;
    int hoveredTab = -1;
};

/** Decay time per octave. The nine decay bands (62.5 Hz .. 16 kHz) are handles: drag one up or down to set how long
    that octave rings (hold Shift for fine steps), double-click it to return it to the match. Also drawn: the
    reference's measured decay (rings), the reverb's measured decay (dots), the match as a dashed line once edited,
    and a strip of how much longer or shorter each octave rings than the reference. The y axis stays fixed during a
    drag. */
class DecayChart final : public ChartPanel
{
public:
    DecayChart();

    /** A one-line hint under the plot (on the Room page, where the chart is large). */
    void setShowHint (bool);

    /** ("decayBand0".."decayBand8", the band's factor, gesture). */
    EditFn onEdit;
    std::function<void (const juce::String& id)> onResetParameter;

    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;

private:
    struct Layout
    {
        juce::Rectangle<float> curves, strip, hint;
    };

    void paintPlot (juce::Graphics&, juce::Rectangle<float>) override;
    void paintLegend (juce::Graphics&, juce::Rectangle<float>) override;
    Layout layout() const;
    float axisTop() const;              // seconds at the top of the plot; frozen while dragging
    int bandAt (juce::Point<float>) const;
    float knobSeconds (int band) const; // the drag's value for the dragged band, else the model's
    void setHovered (int);

    int hovered = -1, dragging = -1;
    bool dragBegun = false, fine = false, showHint = false;
    float frozenTop = 1.0f;
    float startFactor = 1.0f, startSeconds = 1.0f, lastFactor = 1.0f, dragSeconds = 1.0f;
    float anchorY = 0.0f, anchorSeconds = 1.0f;
};

/** Broadband energy decay curves: the reference (with its noise floor) and the matched reverb. Tabs: the whole
    curve, or its first 100 ms. */
class EnergyChart final : public ChartPanel
{
public:
    EnergyChart();

private:
    void paintPlot (juce::Graphics&, juce::Rectangle<float>) override;
    void paintLegend (juce::Graphics&, juce::Rectangle<float>) override;
};

/** Energy decay relief as a heatmap, time across, frequency up (log). Tabs: the reference, the match, or their
    difference (match minus reference, dB). The heatmap is cached as a small image (one column per 10 ms frame, 192
    log-spaced frequency rows) rebuilt only when the data or the tab change, and stretched to the plot when drawn. */
class ReliefChart final : public ChartPanel
{
public:
    ReliefChart();

    /** New relief data in the model: the cached image is rebuilt at the next paint. */
    void dataChanged();

private:
    void paintPlot (juce::Graphics&, juce::Rectangle<float>) override;
    void paintLegend (juce::Graphics&, juce::Rectangle<float>) override;
    void activeTabChanged() override { dataChanged(); }
    bool buildImage();

    juce::Image image;
    bool dirty = true;
};

/** 1/24-octave power response of the reference and the matched reverb, re 1 kHz (drawn at about 1/6 octave). */
class SpectrumChart final : public ChartPanel
{
public:
    SpectrumChart();

private:
    void paintPlot (juce::Graphics&, juce::Rectangle<float>) override;
    void paintLegend (juce::Graphics&, juce::Rectangle<float>) override;
};

/** The room numbers: each value of the matched reverb with the reference's. As a row (the Analysis page; hover for
    a tooltip explaining each) or as a titled list whose caption explains the hovered number (the Room page). */
class NumbersRow final : public juce::Component, public juce::TooltipClient
{
public:
    void setModel (const ViewModel* m);
    void setListLayout (bool list);

    juce::String getTooltip() override;
    void paint (juce::Graphics&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;

    /** The height the list layout needs for `count` numbers (logical pixels). */
    static int listHeight (int count);

private:
    juce::Rectangle<float> cell (int index) const;
    int cellAt (juce::Point<float>) const;

    const ViewModel* model = nullptr;
    bool list = false;
    int hovered = -1;
};
} // namespace roommatch::ui
