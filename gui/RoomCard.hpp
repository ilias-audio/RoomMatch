#pragma once

#include <functional>

#include <juce_gui_basics/juce_gui_basics.h>

#include "Controls.hpp"
#include "ViewModel.hpp"

namespace roommatch::ui
{
/** The Room page's left card: the loaded file (its name, what it was detected as, its envelope with the windows the
    network heard), "Match a file...", the Examples menu, the Fine-tune switch (impulse responses with a fine-tuned
    set only), what was done and how long it took, "Reset all to match", the colour key and the notices. Message
    thread only. */
class RoomCard final : public juce::Component
{
public:
    RoomCard();

    /** The model to draw (owned by the caller, alive while this card shows it). Lays out and repaints. */
    void setModel (const ViewModel*);

    std::function<void()> onMatchButton, onResetToMatch;
    std::function<void (int index)> onExample;
    std::function<void (bool on)> onFineTuneChange;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void showExamples();

    const ViewModel* model = nullptr;
    PillButton matchButton { juce::String::fromUTF8 ("Match a file\xe2\x80\xa6"), PillButton::Style::primary };
    PillButton examplesButton { "Examples", PillButton::Style::secondary };
    PillButton resetButton { "Reset all to match", PillButton::Style::secondary };
    SwitchButton fineTune { "Fine-tune" };
    InfoDot fineTuneInfo;
    juce::Rectangle<int> titleArea, fileArea, envelopeArea, infoArea, noteArea, legendArea, noticesArea;
};
} // namespace roommatch::ui
