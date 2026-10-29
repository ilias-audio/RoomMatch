#pragma once

#include <optional>

#include <juce_audio_processors/juce_audio_processors.h>

#include "GraphWorker.h"
#include "MainView.hpp"
#include "engines/fdn_b/Controls.hpp"

class RoomMatchProcessor;

/** The interface around the processor: knobs bound to the host parameters, and graphs of the reverb the controls
    describe. The decay knob line follows a knob at once; the measured graphs arrive from a worker thread. */
class RoomMatchEditor final : public juce::AudioProcessorEditor, public juce::FileDragAndDropTarget, private juce::Timer
{
public:
    explicit RoomMatchEditor (RoomMatchProcessor&);
    ~RoomMatchEditor() override;

    void resized() override;
    void paintOverChildren (juce::Graphics&) override;

    // A file dropped anywhere on the window is matched.
    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void fileDragEnter (const juce::StringArray&, int, int) override;
    void fileDragExit (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int, int) override;

    /** Brings the knobs and graphs up to date on the calling thread (the headless snapshot tool). */
    void updateNow();

private:
    void timerCallback() override;
    /** Knob texts, the decay knob line and the card from the current controls; asks the worker for graphs when
        anything changed (or always, with `force`). Returns whether it did. */
    bool refresh (bool force, bool requestGraphs = true);
    void showGraphs (const roommatch::plugin::GraphWorker::Result&);
    void resetToMatch();
    void chooseFile();
    juce::String statusLeft() const;
    juce::String statusRight() const;

    RoomMatchProcessor& owner;
    roommatch::ui::MainView view;
    std::vector<std::unique_ptr<juce::SliderParameterAttachment>> knobAttachments;
    std::unique_ptr<juce::ParameterAttachment> directModeAttachment;
    roommatch::ui::ViewModel model;
    roommatch::fdnb::Params effective;
    std::optional<roommatch::fdnb::Controls> shownControls;
    bool shownFineTune = false;
    double shownRate = -1.0;
    int shownVersion = -1;
    bool dragging = false;
    std::unique_ptr<juce::FileChooser> chooser;
    int requested = 0;
    double graphMs = 0.0;
    roommatch::plugin::GraphWorker worker;     // last: stopped before anything its callback touches

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RoomMatchEditor)
};
