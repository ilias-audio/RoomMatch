#pragma once

#include <functional>

#include <juce_gui_basics/juce_gui_basics.h>

#include "Controls.hpp"
#include "ViewModel.hpp"

namespace roommatch::ui
{
/** The Match page's left card: the loaded file (its name, its envelope with the windows the network heard), the Match
    as switch (impulse response or reverberant speech), "Match a file...", the Examples menu, the Fine-tune switch
    (impulse responses with a fine-tuned set only), the question when a file looked like the other kind, what was done
    and how long it took, and the notices. The file, its envelope and its length sit on a small display. Message
    thread only. */
class RoomCard final : public juce::Component
{
public:
    RoomCard();

    /** The model to draw (owned by the caller, alive while this card shows it). Lays out and repaints. */
    void setModel (const ViewModel*);

    std::function<void()> onMatchButton;
    std::function<void (int index)> onExample;
    std::function<void (bool on)> onFineTuneChange;
    /** The Match as switch, or the question's button: match files (and the last one again) as this kind. */
    std::function<void (bool impulseResponse)> onMatchAsChange;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void showExamples();

    const ViewModel* model = nullptr;
    PillButton matchButton { juce::String::fromUTF8 ("Match a file\xe2\x80\xa6"), PillButton::Style::primary };
    PillButton examplesButton { "Examples", PillButton::Style::secondary };
    SwitchButton fineTune { "Fine-tune" };
    InfoDot fineTuneInfo;
    SegmentedControl matchAs { { "Impulse response", "Reverberant speech" } };
    PillButton questionButton { "Match as speech", PillButton::Style::secondary };
    juce::TextLayout questionText;
    juce::Rectangle<int> titleArea, screenArea, fileArea, envelopeArea, infoArea, matchAsLabelArea, questionArea, noteArea,
        noticesArea;
};
} // namespace roommatch::ui
