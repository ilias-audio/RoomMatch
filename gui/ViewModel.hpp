#pragma once

#include <array>
#include <map>
#include <vector>

#include <juce_core/juce_core.h>

namespace roommatch::ui
{
/** Everything the interface draws, as plain data. The plugin fills it from the engine and the analysis; the
    snapshot tools fill it from files. The view never computes acoustics itself. */
struct ViewModel
{
    enum class Source { impulseResponse, recording };            // what the match came from
    enum class Monitor { reference, match, dry };                // what the plugin plays (host parameter "monitor")
    enum class Audition { host, voice, drums, clicks };          // what feeds it (host parameter "audition")

    // ------------------------------------------------------------------------------------------- parameters

    /** A host parameter as it stands, in its own units (x factors, dB, ms, Hz, %, degrees; a choice's index).
        `text` is the most useful reading of it, often the effective value it gives (the per-band decay controls
        read in seconds, the delay lines in ms), not the factor. */
    struct Param
    {
        juce::String name, text;
        juce::String tooltip;       // what the control does exactly, its matched value and the trim on it
        float value = 0.0f, lo = 0.0f, hi = 1.0f, neutral = 0.0f;
        bool logScale = false;
        bool fromMatch = false;     // has a matched position (its neutral value) to mark
        bool active = true;         // false: it does nothing in the current Direct mode (drawn dimmed)
    };
    std::map<juce::String, Param> params;     // by parameter id (wrapper/Parameters.h, core ControlSpecs)
    bool editedFromMatch = false;             // a control that comes from the match is off it (Reset to match)

    const Param* param (const juce::String& id) const
    {
        const auto it = params.find (id);
        return it != params.end() ? &it->second : nullptr;
    }

    // ------------------------------------------------------------------------------------------- header

    juce::String fileName = "No file loaded";
    Source source = Source::impulseResponse;
    Monitor monitor = Monitor::match;
    Audition audition = Audition::host;
    bool referencePlayable = false;        // Monitor Reference has something to play (an IR or a recording)
    juce::String voiceName = "Voice F";
    juce::String outputText = "0.0 dB";     // the Output control
    float inputPeakDb = -100.0f, outputPeakDb = -100.0f;   // meters, dBFS, decaying peaks

    // Listening to the live input (the host's track, or the microphone in the standalone app) to match its room.
    bool listening = false;
    float listenSeconds = 0.0f;            // audio heard so far
    int listenWindows = 0;                 // 4 s windows of speech the network has used
    juce::String listenText;               // e.g. "Listening: 12 s heard, 2 windows of speech"

    // Built-in example rooms (the card's Examples menu) and which one is loaded (-1: a file or a live match).
    juce::StringArray examples;
    int exampleIndex = -1;

    // ------------------------------------------------------------------------------------------- reference card

    // The loaded file's envelope (dB, evenly spaced over `cardSeconds`) and, for recordings, the 4 s windows used
    // (start seconds).
    std::vector<float> cardEnvelopeDb;
    float cardSeconds = 4.0f;
    std::vector<float> cardWindowsSec;
    juce::String cardNote;              // e.g. "Fine-tuned in 0.41 s"
    juce::String cardInfo;              // e.g. "48 kHz  4.0 s  mono  full bandwidth"
    bool fineTuneOn = true;             // impulse responses only
    bool fineTuneAvailable = false;     // the match has a fine-tuned set (impulse responses)
    juce::StringArray notices;          // plain-language warnings

    // The Match as switch: how files are matched (it follows what is loaded), whether impulse response can be chosen
    // (not while listening), and the question to ask when the last file looked like the other kind.
    bool matchAsImpulseResponse = true;
    bool impulseResponseChoosable = true;
    juce::String kindQuestion;               // empty: nothing to ask
    bool kindOfferIsImpulseResponse = false; // what the question's button matches the file as

    // ------------------------------------------------------------------------------------------- graphs

    // Time shown by the energy decay and relief graphs: the part of the decay that exists,
    // clamp(1.25 x the longest decay + 0.2, 1, 8) s.
    float displaySeconds = 4.0f;

    // Decay per octave (seconds). Knobs at the 9 decay bands (62.5 Hz .. 16 kHz); measured values at the
    // 8 analysis octaves (63 Hz .. 8 kHz); NaN = not measured / not valid.
    std::array<float, 9> decayKnob {};
    std::array<float, 8> decayMeasured {};
    std::array<float, 8> decayReference {};
    std::array<float, 9> decayKnobAtMatch {};   // the match ghost (equal to decayKnob at match)

    // Energy decay: broadband curves in dB re their start, on a shared time axis (seconds).
    std::vector<float> edcTimeSec, edcReferenceDb, edcMatchDb;
    float noiseFloorSec = -1.0f;        // reference's noise-floor intersection, < 0 if none

    // Energy decay relief: dB re maximum, `reliefFrames` x `reliefBins`, bins on a log axis from
    // reliefFrequencyHz.front() to .back().
    int reliefFrames = 0, reliefBins = 0;
    float reliefSeconds = 4.0f;
    std::vector<float> reliefFrequencyHz, reliefMatchDb, reliefReferenceDb;

    // Spectrum: 1/24-octave power in dB re 1 kHz.
    std::vector<float> spectrumFrequencyHz, spectrumReferenceDb, spectrumMatchDb;

    // Numbers row: label, match value, reference value (already formatted), and a plain-words explanation.
    struct Number { juce::String label, match, reference, tooltip; };
    std::vector<Number> numbers;

    // Impulse responses as heard: the match (and the reference, when there is one), each normalised to its own
    // peak. `irWave*`: the first 200 ms, sample by sample at 48 kHz. `irEnvelope*Db`: 1 ms RMS in dB re the
    // response's loudest millisecond, over the whole response (4 s).
    std::vector<float> irWave, irReferenceWave;
    std::vector<float> irEnvelopeDb, irReferenceEnvelopeDb;

    // Each part's energy as heard (core fdnb::partEnergies: after its own filters, the tone EQ and the output EQ) for
    // a click at 0 dB, from the last render, with the gains it was rendered with; energies < 0 until a render has come
    // back. The Direct, Early and Late readouts scale them by the gains now, so they follow their knobs at once.
    struct PartLevels
    {
        double direct = -1.0, early = -1.0, late = -1.0;
        double directGain = 0.0, earlyLevelDb = 0.0, lateGainSq = 0.0;
    } partLevels;

    // ------------------------------------------------------------------------------------------- the engine

    /** The reverb as the engine runs it now (after every control), for the Engine page. Values the GUI only draws. */
    struct Engine
    {
        std::array<float, 8> delayMs {}, delayMsAtMatch {};          // each line's length
        std::array<float, 8> inGainDb {}, outGainDb {};              // each line's input and output gain (dB re 1)
        std::array<float, 3> angleDeg {}, angleDegAtMatch {};        // the mixing angles: 0 = no mixing, 45 = full
        std::array<std::array<float, 8>, 8> matrix {};               // the 8 x 8 mixing matrix (entries -1..1)
        std::array<std::array<float, 9>, 8> lossDbPerPass {};        // dB lost per trip round each line, per band
        std::array<float, 9> toneDb {}, toneDbAtMatch {};            // the tone EQ's 9 octave sections (dB)
        float directDb = 0.0f;                                       // direct sound gain (dB re 1)
        float predelayMs = 0.0f;                                     // the model's pre-delay plus the control's
        float earlyOnsetMs = 0.0f, earlyLengthMs = 0.0f, earlyLevelDb = 0.0f;
        float roomVolumeM3 = 0.0f;                                   // sets how fast the echo density grows
        float size = 1.0f;
        float modesPerHz = 0.0f;        // modal density of the loop: the lines' total length in seconds
    } engine;

    // ------------------------------------------------------------------------------------------- status bar

    juce::String statusLeft, statusRight;
};
} // namespace roommatch::ui
