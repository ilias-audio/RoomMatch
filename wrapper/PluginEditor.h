#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

class RoomMatchProcessor;

/** Smoke-build editor: shows what was built, so a screenshot of it is a useful bug report. */
class RoomMatchEditor final : public juce::AudioProcessorEditor
{
public:
    explicit RoomMatchEditor (RoomMatchProcessor&);

    void paint (juce::Graphics&) override;
    void resized() override {}

private:
    RoomMatchProcessor& processor;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RoomMatchEditor)
};
