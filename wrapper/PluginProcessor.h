#pragma once

#include <array>
#include <atomic>
#include <optional>
#include <vector>

#include <juce_audio_processors/juce_audio_processors.h>

#include "Match.h"
#include "Parameters.h"
#include "engines/fdn_b/Controls.hpp"
#include "engines/fdn_b/Params.hpp"
#include "engines/fdn_b/Processor.hpp"

/** Holds the match (the network's knobs and their fine-tuned correction), the engineer's controls as host
    parameters, and the real-time reverb. The engine is defined at 48 kHz and runs at the host's rate for now
    (resampling comes later). The match is message-thread state; parameter changes reach the engine from a 30 Hz
    timer, so automation works with the editor closed. */
class RoomMatchProcessor final : public juce::AudioProcessor, private juce::Timer
{
public:
    RoomMatchProcessor();
    ~RoomMatchProcessor() override;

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
    double getTailLengthSeconds() const override { return tailSeconds.load(); }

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
    void setFineTune (bool on);

    /** The knobs the controls act on: the fine-tuned set when Fine-tune applies, else the network's. */
    const roommatch::fdnb::Params& activeBase() const noexcept;

    /** Sends the controls and the active knob set to the engine when they changed (or always, with `force`). Not on
        the audio thread; the timer calls it, and so may a host-less tool after changing parameters. */
    void updateEngine (bool force = false);

    /** The rate the host runs at (0 before prepareToPlay). */
    double hostSampleRate() const noexcept { return hostRate.load(); }

private:
    void timerCallback() override { updateEngine(); }
    void updateCuts() noexcept;

    juce::AudioProcessorValueTreeState state;
    roommatch::plugin::ControlReader controls;
    roommatch::plugin::Match current;
    bool fineTune = true;

    roommatch::fdnb::Processor engine;
    juce::CriticalSection engineLock;            // updateEngine may run on the message thread and in prepareToPlay
    std::optional<roommatch::fdnb::Controls> sentControls;
    bool sentFineTune = false;
    int matchSerial = 0, sentMatch = -1;
    std::atomic<double> tailSeconds { 2.0 }, hostRate { 0.0 };

    // Audio thread.
    int blockSize = 0;
    std::vector<float> mono, wetL, wetR;
    juce::SmoothedValue<float> outputGain, wetGain, dryGain;
    std::array<juce::IIRFilter, 2> lowCut, highCut;
    float lowCutHz = 0.0f, highCutHz = 0.0f;     // the cuts' current corners, 0 when off

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RoomMatchProcessor)
};
