#pragma once

#include <functional>

#include <juce_gui_basics/juce_gui_basics.h>

#include "ViewModel.hpp"

namespace roommatch::ui
{
/** Room details, over the graphs: the view model's tables of text (the file, the room the reverb models, decay per
    octave, the acoustic numbers) in two columns, and a button to close it. */
class RoomDetails final : public juce::Component
{
public:
    void setModel (const ViewModel* m)
    {
        model = m;
        repaint();
    }

    std::function<void()> onClose;

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;

private:
    const ViewModel* model = nullptr;
    juce::Rectangle<float> closeHit;
};
} // namespace roommatch::ui
