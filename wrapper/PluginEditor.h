#pragma once

#include <optional>

#include <juce_audio_processors/juce_audio_processors.h>

#include "GraphWorker.h"
#include "MainView.hpp"
#include "Parameters.h"
#include "engines/fdn_b/Controls.hpp"

class RoomMatchProcessor;

/** The interface around the processor: every control bound to its host parameter, the engine drawn as it runs, and
    graphs of the reverb the controls describe. Edits reach the view model at once (the decay handles, delay bars and
    knob texts follow the mouse); the measured graphs arrive from a worker thread. The window takes any size from
    960 x 620 to 2560 x 1600, and the view lays itself out for it. */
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

    /** Brings the controls and graphs up to date on the calling thread (the headless snapshot tool). */
    void updateNow();
    roommatch::ui::MainView& mainView() noexcept { return view; }

private:
    void timerCallback() override;
    /** Texts, the engine view and the card from the current parameters; asks the worker for graphs when anything
        that changes the sound changed (or always, with `force`). The meters and the Listen state are updated on
        every call. */
    void refresh (bool force, bool requestGraphs = true);
    void showGraphs (const roommatch::plugin::GraphWorker::Result&);
    void edit (const juce::String& id, float value, roommatch::ui::Gesture);
    void resetParameter (const juce::String& id);
    void resetToMatch();
    void chooseFile();
    juce::String statusLeft() const;
    juce::String statusRight() const;

    RoomMatchProcessor& owner;
    roommatch::plugin::ControlReader reader;
    roommatch::ui::MainView view;
    std::vector<std::unique_ptr<juce::SliderParameterAttachment>> attachments;
    roommatch::ui::ViewModel model;
    roommatch::fdnb::Params effective;
    std::optional<roommatch::plugin::Settings> shownSettings;
    bool shownFineTune = false, shownListening = false;
    double shownRate = -1.0;
    int shownVersion = -1;
    bool dragging = false;
    std::unique_ptr<juce::FileChooser> chooser;
    int requested = 0;
    double graphMs = 0.0;
    roommatch::plugin::GraphWorker worker;     // last: stopped before anything its callback touches

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RoomMatchEditor)
};
