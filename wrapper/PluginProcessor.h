#pragma once

#include <array>
#include <atomic>
#include <optional>
#include <vector>

#include <juce_audio_processors/juce_audio_processors.h>

#include "Match.h"
#include "Matcher.h"
#include "Parameters.h"
#include "Sources.h"
#include "audition/Player.hpp"
#include "audition/ReferenceRoom.hpp"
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
    const juce::String getProgramName (int) override { return "Default"; }   // the VST3 validator wants a name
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

    /** Matches a file on the matcher's thread; the knobs change when it is done. `kind` overrides the detector's
        impulse-response / recording guess. Message thread. */
    void matchFile (const juce::File&, std::optional<roommatch::conditioning::Kind> kind = std::nullopt);
    /** The same, on the calling thread (the headless tool); false with the reason in matchStatus() on failure. */
    bool matchFileNow (const juce::File&, std::optional<roommatch::conditioning::Kind> kind = std::nullopt);
    bool matching() const noexcept { return matcher.busy(); }
    /** What the last match attempt says (its error, empty after a success), and a counter that moves whenever the
        match or this status changes. Message thread. */
    const juce::String& matchStatus() const noexcept { return status; }
    int matchVersion() const noexcept { return version.load(); }

    // Listening, while the editor is open. None of it is saved or automatable: closing the editor stops the sounds
    // and returns the Monitor to Match, so a session never plays a drum loop or bypasses the reverb unseen.

    /** What the output carries: the reverb (Match: the plugin's normal output), the input through the impulse
        response the reverb was matched to (Reference), or the input alone (Dry). Output applies to all three;
        changes cross-fade over 20 ms. Message thread. */
    enum class Monitor { reference, match, dry };
    void setMonitor (Monitor);
    Monitor monitor() const noexcept { return static_cast<Monitor> (monitorChoice.load()); }
    /** Reference needs an impulse response loaded in this session: not a recording, nor a session recalled
        without its file. */
    bool canMonitorReference() const noexcept { return current.impulseResponse && current.audio != nullptr; }

    /** The editor opened or closed. While it is open the reference convolution runs, so switching to Reference
        hears a tail already built; closing it stops the sounds and returns the Monitor to Match. Message thread. */
    void setListening (bool);

    /** A sound played through the plugin in place of its input: a built-in clip, or a file decoded on a worker
        thread (it starts playing when ready). Message thread. */
    void chooseSource (const juce::String& builtInName);
    void chooseSource (const juce::File&);
    /** As chooseSource with a file, on the calling thread (the headless tool); false on failure. */
    bool chooseSourceNow (const juce::File&);
    void playSource (bool on);
    bool sourcePlaying() const noexcept { return source.playing(); }
    const juce::String& sourceName() const noexcept { return sourceLabel; }
    /** Why the last file could not be used (empty after a success), and files chosen this session, newest first. */
    const juce::String& sourceError() const noexcept { return sourceProblem; }
    const juce::StringArray& recentSources() const noexcept { return recentFiles; }
    bool loadingSource() const noexcept { return loader.busy(); }

    /** The loaded file itself, once, straight to the output (the card's play button), and where it plays. */
    void playFile (bool on);
    bool filePlaying() const noexcept { return preview.playing(); }
    double fileSeconds() const noexcept { return preview.seconds(); }
    bool canPlayFile() const noexcept { return current.audio != nullptr; }

private:
    void matched (const roommatch::plugin::Matcher::Outcome&);
    void setMatch (roommatch::plugin::Match);
    void timerCallback() override;
    void updateCuts() noexcept;
    void setSource (const juce::String& label, std::unique_ptr<const roommatch::audition::Clip>);
    void sourceLoaded (roommatch::plugin::SourceLoader::Outcome);
    /** The match's audio to the card's player and the reference room. Under engineLock. */
    void listenTo (const roommatch::plugin::Match&);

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

    juce::String status;
    std::atomic<int> version { 0 };   // setStateInformation may run on a host thread

    // Listening: the source player, the card's player and the reference room hand their data to the audio thread
    // through atomics (core/audition); the message thread collects what the audio thread has finished with.
    roommatch::audition::Player source, preview;
    roommatch::audition::ReferenceRoom room;
    std::atomic<int> monitorChoice { static_cast<int> (Monitor::match) };
    std::atomic<bool> listening { false };
    juce::String sourceLabel, sourceProblem;
    juce::StringArray recentFiles;

    // Audio thread.
    int blockSize = 0;
    std::vector<float> mono, wetL, wetR;
    std::vector<float> sourceL, sourceR, sourceFade, fileL, fileR, fileFade, referenceOut;
    juce::SmoothedValue<float> outputGain, wetGain, dryGain;
    juce::SmoothedValue<float> toMatch, toReference, toDry;     // the Monitor's cross-fade
    bool roomRunning = false;
    std::array<juce::IIRFilter, 2> lowCut, highCut;
    float lowCutHz = 0.0f, highCutHz = 0.0f;     // the cuts' current corners, 0 when off

    roommatch::plugin::SourceLoader loader;        // its callback and the matcher's use everything above
    roommatch::plugin::Matcher matcher;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RoomMatchProcessor)
};
