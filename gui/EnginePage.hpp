#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "EngineBlocks.hpp"
#include "Interaction.hpp"
#include "ViewModel.hpp"

namespace roommatch::ui
{
/** "Inside the reverb": the feedback delay network drawn from the values the engine runs, every part of it editable.
    Signal flow from the input to the output: the direct sound, the early reflections, the eight delay lines (their
    lengths as bars to drag, input and output gains, the loss per trip in each octave), the mixing matrix (8 x 8,
    and its three angles), the tone EQ (nine octave points to drag), and the impulse response this makes, live.
    It draws a ViewModel and reports edits; it never computes acoustics. Message thread only. */
class EnginePage final : public juce::Component
{
public:
    EnginePage();
    ~EnginePage() override;

    /** The model to draw (owned by the caller, alive while this page shows it). Cheap to call at 30 Hz: each part
        repaints only when what it draws has changed. */
    void setModel (const ViewModel*);

    /** Edits of the parameters it draws itself (bars, points). Its juce::Sliders carry parameter ids as component IDs. */
    EditFn onEdit;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    const ViewModel* model = nullptr;

    engine::KnobBlock directBlock, earlyBlock;
    engine::DelayLinesBlock linesBlock;
    engine::MatrixBlock matrixBlock;
    engine::ToneBlock toneBlock;
    engine::ImpulseBlock impulseBlock;
    int laidOutDirectHeight = 0, laidOutEarlyHeight = 0;     // to lay out again when an info line wraps differently

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (EnginePage)
};
} // namespace roommatch::ui
