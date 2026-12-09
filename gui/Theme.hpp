#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "ViewModel.hpp"

namespace roommatch::ui
{
/** The public website's dark tokens (derived from the project's brand colours). */
namespace colours
{
inline const juce::Colour background { 0xff0a1120 };
inline const juce::Colour headerBar { 0xff0d1627 };     // the header and status bars, a step above the background
inline const juce::Colour panel { 0xff132035 };
inline const juce::Colour raised { 0xff1a2a44 };        // buttons and wells on a panel
inline const juce::Colour hover { 0xff223553 };         // a hovered button or row
inline const juce::Colour grid { 0xff1a273e };
inline const juce::Colour gridStrong { 0xff26375a };
inline const juce::Colour ink { 0xffe8edf7 };
inline const juce::Colour muted { 0xff8894ae };
inline const juce::Colour faint { 0xff5d6987 };         // disabled text, minor labels
inline const juce::Colour fromIr { 0xff4fb4d0 };       // the network working from an impulse response
inline const juce::Colour fromRecording { 0xffe3c03b }; // the network working from a recording
inline const juce::Colour direct { 0xff4a3f10 };
inline const juce::Colour early { 0xff113744 };
inline const juce::Colour late { 0xff1a2843 };
inline const juce::Colour longer { 0xffe34948 };       // rings too long
inline const juce::Colour shorter { 0xff2a78d6 };      // decays too fast
inline const juce::Colour live { 0xffe5484d };         // listening to the live input
inline const juce::Colour notice { 0xffe3c03b };       // the stripe beside a notice
} // namespace colours

/** The interface's spacing unit (logical pixels): every gap is a multiple of it. */
inline constexpr int spacing = 8;

enum class Weight { regular, semibold, bold };

/** A font from the embedded Source Sans 3 family. */
juce::Font font (float height, Weight weight = Weight::regular);

/** The width of `text` in `f` (logical pixels). */
float textWidth (const juce::Font& f, const juce::String& text);

/** The accent of the current match: blue for an impulse response, yellow for a recording. */
juce::Colour accentFor (const ViewModel&);

/** Sequential colour map for the energy decay relief: dark navy -> QM blue -> turquoise -> yellow -> cream,
    lightness rising steadily. `t` in [0, 1]. */
juce::Colour reliefColour (float t);

/** Diverging colour map for a difference in dB: blue (below) through the panel colour (equal) to red (above).
    `t` in [-1, 1]. */
juce::Colour differenceColour (float t);

class LookAndFeel final : public juce::LookAndFeel_V4
{
public:
    LookAndFeel();

    juce::Typeface::Ptr getTypefaceForFont (const juce::Font&) override;

    /** Rotary knob with the match tick: slider properties "match" (0..1 position), "origin" (where the value arc
        starts when there is no match) and "accent" (colour). */
    void drawRotarySlider (juce::Graphics&, int x, int y, int width, int height, float sliderPos,
                           float rotaryStartAngle, float rotaryEndAngle, juce::Slider&) override;

    juce::Rectangle<int> getTooltipBounds (const juce::String& tipText, juce::Point<int> screenPos,
                                           juce::Rectangle<int> parentArea) override;
    void drawTooltip (juce::Graphics&, const juce::String& text, int width, int height) override;

    juce::Font getPopupMenuFont() override;
    void drawPopupMenuBackground (juce::Graphics&, int width, int height) override;
};
} // namespace roommatch::ui
