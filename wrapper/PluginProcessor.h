#pragma once

#include <array>
#include <atomic>
#include <optional>
#include <vector>

#include <juce_audio_processors/juce_audio_processors.h>

#include "Handover.h"
#include "Match.h"
#include "Matcher.h"
#include "Parameters.h"
#include "dsp/StreamingFir.hpp"
#include "engines/fdn_b/Controls.hpp"
#include "engines/fdn_b/Params.hpp"
#include "engines/fdn_b/Processor.hpp"

/** Holds the match (the network's knobs and their fine-tuned correction), the controls as host parameters, and what
    the plugin plays:
    - Monitor Match: the real-time reverb; Reference: the measured impulse response by convolution (or, for a
      recording, the recording itself); Dry: the input. Switching cross-fades over 20 ms, and the reference convolver
      runs all the time, so a switch is heard at once with its tail.
    - Audition: the host's input, or a built-in dry voice, drum loop or clicks (for a demo without a source).
    - Listen: the host's input is captured and matched as a recording every 4 s while it plays, so the reverb converges
      on the room the input was recorded in (up to a minute of audio, the network using up to eight 4 s windows).

    The engine is defined at 48 kHz and runs at the host's rate (resampling comes later). Parameter changes reach the
    engine from its own thread at 60 Hz, so the message thread never waits for a filter design, and automation works
    with the editor closed. */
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
    bool fineTuneSwitch() const noexcept { return fineTune.load(); }
    bool fineTuneActive() const noexcept { return fineTune.load() && current.fineTuned.has_value(); }
    void setFineTune (bool on);

    /** The knobs the controls act on: the fine-tuned set when Fine-tune applies, else the network's. */
    const roommatch::fdnb::Params& activeBase() const noexcept;

    /** Sends the controls and the active knob set to the engine when they changed (or always, with `force`). Not on
        the audio thread; the engine thread calls it at 60 Hz, and so may a host-less tool after changing parameters. */
    void updateEngine (bool force = false);

    /** The rate the host runs at (0 before prepareToPlay). */
    double hostSampleRate() const noexcept { return hostRate.load(); }

    /** Matches a file on the matcher's thread, as the kind the Match as switch shows; the knobs change when it is
        done. Message thread. */
    void matchFile (const juce::File&);
    /** The same, on the calling thread (the headless tool); false with the reason in matchStatus() on failure. */
    bool matchFileNow (const juce::File&);

    /** The Match as switch: whether files are matched as impulse responses (else as reverberant speech). It follows
        whatever is loaded (a file, an example, Listen, a session); setting it matches the last file again as that
        kind, unless that file is already loaded as it (`matchAgain` false: only the switch, for the headless tool,
        which matches by hand). Message thread. */
    bool matchAsImpulseResponse() const noexcept { return asImpulseResponse.load(); }
    void setMatchAsImpulseResponse (bool, bool matchAgain = true);
    /** When the last file looked like the other kind than it was matched as: the question to ask, and the kind to
        offer (true: impulse response). Empty otherwise. Message thread. */
    const juce::String& kindQuestion() const noexcept { return question; }
    bool kindOfferedIsImpulseResponse() const noexcept { return offerImpulseResponse; }
    /** Loads built-in example `index` of roommatch::plugin::exampleNames(). Message thread. */
    void loadExample (int index);
    bool matching() const noexcept { return matcher.busy(); }
    /** What the last match attempt says (its error, empty after a success), and a counter that moves whenever the
        match or this status changes. Message thread. */
    const juce::String& matchStatus() const noexcept { return status; }
    int matchVersion() const noexcept { return version.load(); }

    /** Listen: match the room of the live input as it plays. Message thread. */
    void setListening (bool on);
    bool isListening() const noexcept { return listening.load(); }
    double listenSeconds() const noexcept;           // input captured since Listen started
    /** Runs the live match on what was captured, on the calling thread (the headless tool). */
    bool listenMatchNow();

    /** Whether Monitor Reference has something to play: the measured IR, or the matched recording. */
    bool referencePlayable() const noexcept { return current.reference != nullptr || current.recording != nullptr; }

    /** Peak levels in dBFS (decaying), for the meters. */
    float inputPeakDb() const noexcept { return inPeak.load(); }
    float outputPeakDb() const noexcept { return outPeak.load(); }

private:
    struct Clip
    {
        std::vector<float> samples;   // at the host's rate, mono
        std::size_t position = 0;     // audio thread
    };

    class EngineThread final : public juce::Thread
    {
    public:
        explicit EngineThread (RoomMatchProcessor& p) : juce::Thread ("Engine"), owner (p) {}
        void run() override;

    private:
        RoomMatchProcessor& owner;
    };

    void matched (const roommatch::plugin::Matcher::Outcome&);
    void setMatch (roommatch::plugin::Match);
    void timerCallback() override;
    void updateCuts (const roommatch::fdnb::Controls&) noexcept;
    void publishRecording();
    void prepareAuditionClips (double rate);
    void launchListenMatch();
    float nextAudition (roommatch::plugin::Audition, float hostMono) noexcept;

    juce::AudioProcessorValueTreeState state;
    roommatch::plugin::ControlReader controls;
    roommatch::plugin::Match current;
    std::atomic<bool> fineTune { true };

    roommatch::fdnb::Processor engine;
    roommatch::dsp::StreamingFir referenceFir;            // the input convolved with the measured IR
    juce::CriticalSection engineLock;                     // serialises updateEngine, prepareToPlay, setMatch, the reference
    std::optional<roommatch::fdnb::Controls> sentControls;
    bool sentFineTune = false;
    int matchSerial = 0, sentMatch = -1;
    std::atomic<double> tailSeconds { 2.0 }, hostRate { 0.0 };

    juce::String status;
    std::atomic<int> version { 0 };   // setStateInformation may run on a host thread

    // The Match as switch (setStateInformation may set it on a host thread) and its question (message thread).
    std::atomic<bool> asImpulseResponse { true };
    juce::File lastFile;                                   // the last file asked for, matched or not
    juce::String question;
    bool offerImpulseResponse = false;

    // Listening (message thread, except the FIFO's writer and the flag).
    std::atomic<bool> listening { false };
    juce::AbstractFifo captureFifo { 1 << 18 };            // ~5 s at 48 kHz between drains
    std::vector<float> captureRing = std::vector<float> (1 << 18);
    std::vector<float> captured;                           // the input since Listen started, at the host's rate
    double capturedRate = 48000.0;
    std::size_t launchedAt = 0;                            // captured samples when the last live match started
    bool liveMatchPending = false;

    // Audio thread.
    int blockSize = 0;
    std::vector<float> mono, source, wetL, wetR, refOut;
    juce::SmoothedValue<float> outputGain, wetGain, dryGain, monitorRef, monitorMatch, monitorDry;
    std::array<juce::IIRFilter, 2> lowCut, highCut;
    float lowCutHz = 0.0f, highCutHz = 0.0f;     // the cuts' current corners, 0 when off
    Clip voice, drums;                           // audition clips at the host's rate (made in prepareToPlay)
    int clickCountdown = 0, clickPeriod = 96000;
    roommatch::plugin::Handover<Clip> recordingClip;   // Monitor Reference for a recording
    std::atomic<float> inPeak { -100.0f }, outPeak { -100.0f };
    float inPeakHold = 0.0f, outPeakHold = 0.0f;

    std::shared_ptr<const std::vector<float>> voice48k, drums48k;   // decoded once, at 48 kHz

    roommatch::plugin::Matcher matcher;            // its callback uses everything above
    EngineThread engineThread { *this };           // last: stopped first

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RoomMatchProcessor)
};
