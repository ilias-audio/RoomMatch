#pragma once

#include <functional>

#include <juce_core/juce_core.h>

namespace roommatch::ui
{
/** Where an edit is in its gesture, so the host records one undo step and one automation pass per drag. A click
    that sets a value at once (a switch, a menu, a double-click reset) is `single`. */
enum class Gesture { begin, drag, end, single };

/** How the interface changes a host parameter it draws itself (a handle on a graph, a bar, a switch): the parameter
    id, its new value in the parameter's own units (ViewModel::Param; a choice's index) and the gesture. Plain
    juce::Sliders do not use this: give them the parameter id as their component ID and the editor attaches them. */
using EditFn = std::function<void (const juce::String& id, float value, Gesture)>;

/** The interface's pages, in the header's order: Match (match a file or the room you are in), Tune (correct the
    match by hand: decay and tone per octave, over a view that shows what is off) and Engine (inside the reverb). */
enum class Page { match, tune, engine };

/** The Tune page's lower view, in the order of its tabs: the spectrum (for the tone EQ), the energy decay of each
    octave (for the decay points) or the energy decay relief (both at once). */
enum class TuneView { spectrum, bands, relief };
} // namespace roommatch::ui
