#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "Match.h"
#include "engines/fdn_b/Params.hpp"

/** Holds the match (the network's knobs and their fine-tuned correction) and the engineer's controls as host
    parameters. Audio still passes straight through: the real-time reverb engine connects next. The match is
    message-thread state for now; the engine will get its own hand-over to the audio thread. */
class RoomMatchProcessor final : public juce::AudioProcessor
{
public:
    RoomMatchProcessor();
    ~RoomMatchProcessor() override = default;

    void prepareToPlay (double sampleRate, int maximumExpectedSamplesPerBlock) override;
    void releaseResources() override {}

    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;

    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return RM_PRODUCT_NAME; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    juce::AudioProcessorValueTreeState& parameters() noexcept { return state; }
    const roommatch::plugin::Match& match() const noexcept { return current; }

    /** The Fine-tune switch, and whether it applies: impulse responses with a fine-tuned set only. */
    bool fineTuneSwitch() const noexcept { return fineTune; }
    bool fineTuneActive() const noexcept { return fineTune && current.fineTuned.has_value(); }
    void setFineTune (bool on) noexcept { fineTune = on; }

    /** The knobs the controls act on: the fine-tuned set when Fine-tune applies, else the network's. */
    const roommatch::fdnb::Params& activeBase() const noexcept;

private:
    juce::AudioProcessorValueTreeState state;
    roommatch::plugin::Match current;
    bool fineTune = true;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RoomMatchProcessor)
};
