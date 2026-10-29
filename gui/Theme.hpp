#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace roommatch::ui
{
/** The public website's dark tokens (derived from the project's brand colours). */
namespace colours
{
inline const juce::Colour background { 0xff0a1120 };
inline const juce::Colour panel { 0xff132035 };
inline const juce::Colour grid { 0xff1a273e };
inline const juce::Colour gridStrong { 0xff26375a };
inline const juce::Colour ink { 0xffe8edf7 };
inline const juce::Colour muted { 0xff8894ae };
inline const juce::Colour fromIr { 0xff4fb4d0 };       // the network working from an impulse response
inline const juce::Colour fromRecording { 0xffe3c03b }; // the network working from a recording
inline const juce::Colour direct { 0xff4a3f10 };
inline const juce::Colour early { 0xff113744 };
inline const juce::Colour late { 0xff1a2843 };
inline const juce::Colour longer { 0xffe34948 };       // rings too long
inline const juce::Colour shorter { 0xff2a78d6 };      // decays too fast
} // namespace colours

enum class Weight { regular, semibold, bold };

/** A font from the embedded Source Sans 3 family. */
juce::Font font (float height, Weight weight = Weight::regular);

/** Sequential colour map for the energy decay relief: dark navy -> QM blue -> turquoise -> yellow -> cream,
    lightness rising steadily. `t` in [0, 1]. */
juce::Colour reliefColour (float t);

class LookAndFeel final : public juce::LookAndFeel_V4
{
public:
    LookAndFeel();

    juce::Typeface::Ptr getTypefaceForFont (const juce::Font&) override;

    /** Rotary knob with the match tick: slider properties "match" (0..1 position) and "accent" (colour). */
    void drawRotarySlider (juce::Graphics&, int x, int y, int width, int height, float sliderPos,
                           float rotaryStartAngle, float rotaryEndAngle, juce::Slider&) override;
};
} // namespace roommatch::ui
