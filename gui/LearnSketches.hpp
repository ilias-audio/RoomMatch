#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace roommatch::ui
{
/** A small explanatory drawing for a step of the Learn panel (0-based), fitted into `area`. Pictures of ideas only,
    not data: nothing here is measured or computed from the match. */
void drawLearnSketch (juce::Graphics&, int step, juce::Rectangle<float> area, juce::Colour accent);
} // namespace roommatch::ui
