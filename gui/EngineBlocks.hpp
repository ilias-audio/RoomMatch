#pragma once

#include <array>
#include <memory>
#include <vector>

#include <juce_gui_basics/juce_gui_basics.h>

#include "Interaction.hpp"
#include "ViewModel.hpp"

namespace roommatch::ui::engine
{
/** A rotary knob for a host parameter, in the shared look and feel (its arc runs from the match tick). */
std::unique_ptr<juce::Slider> makeKnob (const juce::String& parameterId);

/** Brings a parameter slider up to date with the model. When no host attachment owns it (no "attached" property, as
    in the snapshot tool) its range and value are set from the model; an attached slider's are never touched. Sets the
    properties the look and feels draw: "match" (0..1 position of the neutral value, for controls from the match),
    "origin", "accent" and "text" (the parameter's reading). Returns true when something visible changed. */
bool updateSlider (juce::Slider&, const ViewModel&);

/** The small horizontal gain sliders of the delay lines: a pill with the value printed inside, filled from the match
    to the value, with a tick at the match. */
class PillLookAndFeel final : public juce::LookAndFeel_V4
{
public:
    void drawLinearSlider (juce::Graphics&, int x, int y, int width, int height, float sliderPos, float minSliderPos,
                           float maxSliderPos, juce::Slider::SliderStyle, juce::Slider&) override;
    int getSliderThumbRadius (juce::Slider&) override { return 4; }
};

/** A module with a short title; the plain sentence that explains it is the title's tooltip. Subclasses lay out and
    draw what is below. Hover tooltips (set by subclasses as the mouse moves) explain what is under the mouse. */
class Block : public juce::Component, public juce::SettableTooltipClient
{
public:
    Block (juce::String title, juce::String caption);

    /** Height of the title row (the same at any width). */
    int headerHeight (int width) const;
    /** Over the title row: the block's explanation; elsewhere what the subclass set for the spot under the mouse. */
    juce::String getTooltip() override;

    void setModel (const ViewModel*);
    void paint (juce::Graphics&) final;
    void resized() final;

protected:
    /** Called by setModel; return true to repaint (the model is set and not null). */
    virtual bool update() { return true; }
    virtual void layout (juce::Rectangle<int>) {}
    virtual void paintContent (juce::Graphics&) {}
    /** The title row's free space to the right of the title (tabs, legends). */
    virtual void paintTitleRow (juce::Graphics&, juce::Rectangle<float>) {}

    juce::Rectangle<float> titleRow() const { return titleArea; }

    const ViewModel* model = nullptr;
    juce::Colour accent;

private:
    juce::String title, caption;
    juce::Rectangle<float> titleArea;
};

/** A row of knobs, each with its name above and its reading below, and an optional line of plain text under them. */
class KnobBlock : public Block
{
public:
    struct Spec
    {
        juce::String id, label;
    };
    KnobBlock (juce::String title, juce::String caption, std::vector<Spec>);

    /** The text under the knobs (empty for none). */
    std::function<juce::String (const ViewModel&)> info;
    /** An optional drawing in the space left under the text (only when there is room for it). */
    std::function<void (juce::Graphics&, juce::Rectangle<float>, const ViewModel&, juce::Colour accent)> extra;

    /** Height this block wants at `width`. */
    int preferredHeight (int width) const;

protected:
    bool update() override;
    void layout (juce::Rectangle<int>) override;
    void paintContent (juce::Graphics&) override;

    struct Knob
    {
        juce::String id, label;
        std::unique_ptr<juce::Slider> slider;
    };
    std::vector<Knob> knobs;
    juce::String infoText;
    juce::Rectangle<float> infoArea, extraArea;
    bool showInfo = true;

private:
    float infoHeight (float width) const;
    mutable juce::String measuredInfo;
    mutable float measuredWidth = -1.0f, measuredHeight = 0.0f;
};

/** The eight delay lines: per line an input gain, a bar as long as the line (drag it), the reading, the loss per trip in
    each octave and an output gain, on a shared millisecond axis. */
class DelayLinesBlock final : public Block
{
public:
    DelayLinesBlock();
    ~DelayLinesBlock() override;

    EditFn onEdit;

    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;

private:
    bool update() override;
    void layout (juce::Rectangle<int>) override;
    void paintContent (juce::Graphics&) override;
    void paintTitleRow (juce::Graphics&, juce::Rectangle<float>) override;

    int lineAt (juce::Point<float>) const;
    float msToX (float ms) const;
    void updateAxis();

    PillLookAndFeel pillLookAndFeel;
    std::array<std::unique_ptr<juce::Slider>, 8> inSliders, outSliders;

    ViewModel::Engine shown {};
    juce::StringArray delayTexts;
    std::array<bool, 8> edited {};
    float axisMs = 80.0f;

    // Laid out by layout().
    juce::Rectangle<float> headerArea, rowsArea, axisArea, footerArea;
    float numberX = 0.0f, trackX = 0.0f, trackW = 0.0f, valueX = 0.0f, lossX = 0.0f, cellW = 0.0f, rowH = 0.0f;
    float inX = 0.0f, outX = 0.0f, pillW = 0.0f;

    int hoverLine = -1, dragLine = -1;
    bool dragBegun = false;
    float dragStartX = 0.0f, dragStartMs = 0.0f, dragStartValue = 1.0f, dragValue = 1.0f;
};

/** The 8 x 8 mixing matrix as a heatmap, with the three angles that build it. */
class MatrixBlock final : public Block
{
public:
    MatrixBlock();

    int preferredHeight (int width) const;

    void mouseMove (const juce::MouseEvent&) override;

private:
    bool update() override;
    void layout (juce::Rectangle<int>) override;
    void paintContent (juce::Graphics&) override;

    struct Knob
    {
        juce::String id, label;
        std::unique_ptr<juce::Slider> slider;
    };
    std::array<Knob, 3> knobs;
    std::array<std::array<float, 8>, 8> matrix {};
    juce::Rectangle<float> heatArea, legendArea;
};

/** The tone EQ: nine octave points to drag up and down, the match as a dashed ghost. */
class ToneBlock final : public Block
{
public:
    ToneBlock();

    EditFn onEdit;

    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;

private:
    bool update() override;
    void layout (juce::Rectangle<int>) override;
    void paintContent (juce::Graphics&) override;

    int bandAt (juce::Point<float>) const;
    juce::Point<float> pointFor (int band, float db) const;

    std::array<float, 9> tone {}, toneAtMatch {};
    juce::Rectangle<float> plot;
    int hoverBand = -1, dragBand = -1;
    bool dragBegun = false;
    float dragStartY = 0.0f, dragStartValue = 0.0f, dragValue = 0.0f;
};

/** The reverb's impulse response as heard: the first 200 ms sample by sample, or the whole decay in dB, with the
    reference when there is one, and the direct sound, early reflections and late reverb shaded. */
class ImpulseBlock final : public Block
{
public:
    ImpulseBlock();

    void mouseMove (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;

private:
    bool update() override;
    void layout (juce::Rectangle<int>) override;
    void paintContent (juce::Graphics&) override;
    void paintTitleRow (juce::Graphics&, juce::Rectangle<float>) override;

    void paintRegions (juce::Graphics&, float x0Ms, float spanMs);
    void paintWave (juce::Graphics&);
    void paintEnvelope (juce::Graphics&);

    int view = 0;     // 0: the first 200 ms, 1: the whole response
    std::array<juce::Rectangle<float>, 2> tabAreas;
    juce::Rectangle<float> plot;

    // What was last drawn, to repaint only on change.
    std::vector<float> wave, referenceWave, envelopeDb, referenceEnvelopeDb;
    float directMs = 0.0f, earlyStartMs = 0.0f, earlyEndMs = 0.0f, displaySeconds = 4.0f;
};
} // namespace roommatch::ui::engine
