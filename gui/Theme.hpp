#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "ViewModel.hpp"

namespace roommatch::ui
{
/** A hardware unit in graphite: modules on a dark chassis, graphs on recessed displays, values lit in the accent of
    the source (ice blue for an impulse response, amber for a recording). Warm greys on the faceplate, cool greys on
    the displays. Chosen for contrast on a projector as much as on a monitor. */
namespace colours
{
inline const juce::Colour background { 0xff0e0f11 };    // the chassis behind the modules, and cut-outs
inline const juce::Colour headerBar { 0xff141518 };     // the header and status strips
inline const juce::Colour panel { 0xff1d1e21 };         // a module's faceplate
inline const juce::Colour raised { 0xff2b2d31 };        // a key (button) on the faceplate
inline const juce::Colour hover { 0xff36383d };         // a hovered key or row
inline const juce::Colour screen { 0xff090a0c };        // a display's glass
inline const juce::Colour grid { 0xff1a2026 };          // grid lines on a display
inline const juce::Colour gridStrong { 0xff2b333b };    // axes, outlines, tracks
inline const juce::Colour ink { 0xfff2efe9 };           // values and names
inline const juce::Colour muted { 0xffa29f98 };         // labels printed on the faceplate
inline const juce::Colour faint { 0xff67655f };         // disabled text, minor labels
inline const juce::Colour fromIr { 0xff55d5ea };        // the network working from an impulse response
inline const juce::Colour fromRecording { 0xffffb33f }; // the network working from a recording
inline const juce::Colour direct { 0xff3b2f0d };
inline const juce::Colour early { 0xff0e2d34 };
inline const juce::Colour late { 0xff171c22 };
inline const juce::Colour longer { 0xffff5c50 };        // rings too long
inline const juce::Colour shorter { 0xff3f8cff };       // decays too fast
inline const juce::Colour live { 0xffff4b4b };          // listening to the live input
inline const juce::Colour notice { 0xffffb33f };        // the stripe beside a notice
inline const juce::Colour meterLow { 0xff5fd38a };      // output meter below -12 dBFS
} // namespace colours

/** The interface's spacing unit (logical pixels): every gap is a multiple of it. */
inline constexpr int spacing = 8;

enum class Weight { regular, semibold, bold };

/** A font from the embedded Source Sans 3 family. */
juce::Font font (float height, Weight weight = Weight::regular);

/** The faceplate's printed labels: semibold, tracked; pass the text in capitals. */
juce::Font labelFont (float height = 11.0f);

/** The width of `text` in `f` (logical pixels). */
float textWidth (const juce::Font& f, const juce::String& text);

/** The accent of the current match: ice blue for an impulse response, amber for a recording. */
juce::Colour accentFor (const ViewModel&);

/** Sequential colour map (the energy decay relief, the delay lines' losses): the display's black -> deep blue -> teal -> ice blue -> amber
    -> cream, lightness rising steadily. `t` in [0, 1]. */
juce::Colour reliefColour (float t);

/** Diverging colour map for a difference in dB: blue (below) through the display's colour (equal) to red (above).
    `t` in [-1, 1]. */
juce::Colour differenceColour (float t);

// ------------------------------------------------------------------------------------------- hardware parts

/** A module: a faceplate raised a little off the chassis, with a machined edge (light above, dark below). */
void paintModule (juce::Graphics&, juce::Rectangle<float>, float radius = 6.0f);

/** A display recessed into the faceplate: dark glass, a lip that catches the light below, a shadow inside the top. */
void paintScreen (juce::Graphics&, juce::Rectangle<float>, float radius = 4.0f);

/** A recessed tray for a row of keys (segmented controls) or a readout. */
void paintTray (juce::Graphics&, juce::Rectangle<float>, float radius = 5.0f);

/** A key: a moulded cap with a highlight on its top edge. `lit` (0..1) tints it with `tint` (a selected or primary
    key). */
void paintKey (juce::Graphics&, juce::Rectangle<float>, float radius, bool highlighted, bool down,
               juce::Colour tint = juce::Colours::transparentBlack, float lit = 0.0f);

/** An indicator light: a dim lens when off, glowing in `colour` as `level` rises to 1. */
void paintLed (juce::Graphics&, juce::Point<float> centre, float radius, juce::Colour colour, float level);

/** A section label printed on the faceplate, in capitals, optionally followed by a hairline to the right edge of
    `row`. Returns the label's right edge. */
float paintSectionTitle (juce::Graphics&, const juce::String& text, juce::Rectangle<float> row,
                         juce::Colour colour = colours::muted, bool rule = true, float size = 11.5f);

/** `c` moved towards white by `amount` (0..1): an even lift, unlike Colour::brighter on dark colours. */
juce::Colour lift (juce::Colour c, float amount);

/** A trace on a display with a soft glow under it. */
void strokeGlow (juce::Graphics&, const juce::Path&, juce::Colour, float width, float glow = 1.0f);

/** The brand mark: eight delay lines as nodes on a ring, cross-coupled through the mixing matrix. */
void paintLogo (juce::Graphics&, juce::Rectangle<float>, juce::Colour accent);

class LookAndFeel final : public juce::LookAndFeel_V4
{
public:
    LookAndFeel();

    juce::Typeface::Ptr getTypefaceForFont (const juce::Font&) override;

    /** A machined knob in a lit value ring, with the match marker: slider properties "match" (0..1 position),
        "origin" (where the value arc starts when there is no match) and "accent" (colour). Brighter when hovered,
        the pointer lit while dragged. */
    void drawRotarySlider (juce::Graphics&, int x, int y, int width, int height, float sliderPos,
                           float rotaryStartAngle, float rotaryEndAngle, juce::Slider&) override;

    juce::Rectangle<int> getTooltipBounds (const juce::String& tipText, juce::Point<int> screenPos,
                                           juce::Rectangle<int> parentArea) override;
    void drawTooltip (juce::Graphics&, const juce::String& text, int width, int height) override;

    juce::Font getPopupMenuFont() override;
    void drawPopupMenuBackground (juce::Graphics&, int width, int height) override;
};
} // namespace roommatch::ui
