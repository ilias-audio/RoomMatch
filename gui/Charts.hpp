#pragma once

#include <array>

#include <juce_gui_basics/juce_gui_basics.h>

#include "Interaction.hpp"
#include "ViewModel.hpp"

namespace roommatch::ui
{
/** A dark panel with a title, optional clickable tabs, an optional second choice left of them (modes), a legend and
    a plot area; subclasses draw the plot. The model is owned by the caller (MainView), which repaints a chart only
    when its data changed. Message thread only. */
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

    /** A second, smaller choice drawn left of the tabs: what the current view shows (the relief's Reference, Match or
        Difference). */
    void setModes (juce::StringArray modes, int active);
    void setActiveMode (int index);
    int getActiveMode() const noexcept { return activeMode; }

    void paint (juce::Graphics&) final;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;

protected:
    virtual void paintPlot (juce::Graphics&, juce::Rectangle<float> area) = 0;
    /** The title row between the title and the tabs, for a legend (may be empty when the chart is narrow). */
    virtual void paintLegend (juce::Graphics&, juce::Rectangle<float> area);
    virtual void activeTabChanged() {}
    virtual void activeModeChanged() {}

    /** The display the plot and its axis labels sit on: below the title row. */
    juce::Rectangle<float> screenArea() const;
    /** Where the plot goes: on the display, inside the axis labels. */
    juce::Rectangle<float> plotArea() const;

    const ViewModel* model = nullptr;
    int activeTab = 0, activeMode = 0;
    float axisBottom = 22.0f;     // room under the plot for the x-axis labels

private:
    juce::Rectangle<float> tabBounds (int index) const;
    juce::Rectangle<float> modeBounds (int index) const;
    int tabAt (juce::Point<float>) const;
    int modeAt (juce::Point<float>) const;

    juce::String title;
    juce::StringArray tabs, modes;
    int hoveredTab = -1, hoveredMode = -1;
};

/** The Tune page's lower views, in the order of their tabs (each lower chart carries all three). */
juce::StringArray tuneViewTabs();

/** Decay time per octave. The nine decay bands (62.5 Hz .. 16 kHz) are handles: drag one up or down to set how long
    that octave rings (hold Shift for fine steps), double-click it to return it to the match. Also drawn: the
    reference's measured decay (rings), the reverb's measured decay (dots), the match as a dashed line once edited,
    and a strip of how much longer or shorter each octave rings than the reference. The y axis stays fixed during a
    drag. How to use the handles is the chart's tooltip. When the bands change other than by a drag here (a new
    match, the Decay knob, a reset) the line glides to its new place over about a fifth of a second. */
class DecayChart final : public ChartPanel, public juce::TooltipClient, private juce::Timer
{
public:
    DecayChart();

    juce::String getTooltip() override;

    /** ("decayBand0".."decayBand8", the band's factor, gesture). */
    EditFn onEdit;
    std::function<void (const juce::String& id)> onResetParameter;
    /** A press on a band's point (0..8), before any drag. */
    std::function<void (int band)> onBandPicked;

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
    float knobSeconds (int band) const; // the drag's value for the dragged band, else the glide's
    void setHovered (int);
    void timerCallback() override;

    int hovered = -1, dragging = -1;
    bool dragBegun = false, fine = false;
    std::array<float, 9> shown {};      // the drawn bands (s), gliding towards the model's
    bool hasShown = false;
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

/** The tone EQ, one point per octave (63 Hz .. 16 kHz) on the decay chart's frequency axis, so the two line up side
    by side. Drag a point up or down to lift or cut that octave of the early reflections and the tail (hold Shift for
    fine steps); double-click it to return it to the match. Also drawn: the match as a dashed line once edited, rings
    where each point would bring its octave to the reference's level (from the last render's spectra), and a strip of
    how much louder (red) or quieter (blue) than the reference each octave is. The y axis stays fixed during a drag. */
class ToneChart final : public ChartPanel, public juce::TooltipClient
{
public:
    ToneChart();

    juce::String getTooltip() override;

    /** ("toneBand0".."toneBand8", the band's trim in dB, gesture); a double-click sends its neutral value as single. */
    EditFn onEdit;

    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;

private:
    struct Layout
    {
        juce::Rectangle<float> curves, strip;
    };

    void paintPlot (juce::Graphics&, juce::Rectangle<float>) override;
    void paintLegend (juce::Graphics&, juce::Rectangle<float>) override;
    Layout layout() const;
    float axisRange() const;            // dB at the top of the plot (the bottom is its negative); frozen while dragging
    int bandAt (juce::Point<float>) const;
    int chipAt (juce::Point<float>) const;
    float pointDb (int band) const;     // the drag's value for the dragged band, else the model's
    void setHovered (int);

    int hovered = -1, dragging = -1;
    bool dragBegun = false, fine = false;
    float frozenRange = 15.0f;
    float startTrim = 0.0f, lastTrim = 0.0f, startDb = 0.0f;
    float anchorY = 0.0f, anchorTrim = 0.0f;
};

/** Energy decay per analysis octave (63 Hz .. 8 kHz), to see why an octave's decay is off: one panel per octave in
    the decay chart's order, each with the reference's decay curve (white) over the reverb's (the accent), the -5 to
    -35 dB range its T30 is read from, where the reference's curve stops at its noise floor, and the decay chart's chip
    of how much longer or shorter the reverb rings. The selected octave (a click on its panel, or on its point in the
    decay chart) is drawn wider, with axes, both T30 regression lines and their values. The curves come from the same
    analysis as the decay chart's values, and follow its points as the reverb is rendered again. Without a reference
    (a voice recording, Listen) the reverb's curves are drawn alone. */
class BandDecayChart final : public ChartPanel, public juce::TooltipClient
{
public:
    BandDecayChart();

    /** Draws `band` (0..7) wide; other values are ignored. */
    void selectBand (int band);
    int getSelectedBand() const noexcept { return selected; }

    juce::String getTooltip() override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;

private:
    void paintPlot (juce::Graphics&, juce::Rectangle<float>) override;
    void paintLegend (juce::Graphics&, juce::Rectangle<float>) override;
    juce::Rectangle<float> panelBounds (int band) const;
    int panelAt (juce::Point<float>) const;
    void paintBand (juce::Graphics&, int band, juce::Rectangle<float>, bool large);
    float bandSeconds (int band) const;   // the time a band's panel spans
    bool hasReference() const;

    int selected = 4, hovered = -1;
};

/** The energy decay relief: how each frequency's energy fades over time, in dB re the map's maximum. Modes: the
    reference (cut at its noise floor), the matched reverb, or their difference (red where the reverb holds more). */
class ReliefChart final : public ChartPanel, public juce::SettableTooltipClient
{
public:
    ReliefChart();

    /** New relief data in the model: the cached image is rebuilt at the next paint. */
    void dataChanged();

private:
    void paintPlot (juce::Graphics&, juce::Rectangle<float>) override;
    void paintLegend (juce::Graphics&, juce::Rectangle<float>) override;
    void activeModeChanged() override { dataChanged(); }
    bool buildImage();

    juce::Image image;
    bool dirty = true;
};

/** 1/24-octave power response of the reflections and tail (after the direct sound) of the reference and the matched
    reverb, each re its mean level over the tone EQ's octaves (drawn at about 1/6 octave), with the gap between them
    shaded: red where the reverb is louder, blue where it is quieter. */
class SpectrumChart final : public ChartPanel, public juce::SettableTooltipClient
{
public:
    SpectrumChart();

private:
    void paintPlot (juce::Graphics&, juce::Rectangle<float>) override;
    void paintLegend (juce::Graphics&, juce::Rectangle<float>) override;
};

/** The room numbers: each value of the matched reverb with the reference's. As a row (the Tune page; hover for a
    tooltip explaining each) or as a titled list whose caption explains the hovered number (the Match page). */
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
