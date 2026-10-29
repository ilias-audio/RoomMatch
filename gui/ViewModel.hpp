#pragma once

#include <array>
#include <vector>

#include <juce_core/juce_core.h>

namespace roommatch::ui
{
/** Everything the interface draws, as plain data. The plugin fills it from the engine and the analysis; the
    snapshot tool fills it from files. The view never computes acoustics itself. */
struct ViewModel
{
    enum class Source { impulseResponse, recording };
    enum class Monitor { reference, match, dry };

    // Header
    juce::String fileName = "No file loaded";
    Source source = Source::impulseResponse;
    Monitor monitor = Monitor::match;
    juce::String voiceName = "Voice F";
    juce::String outputText = "0.0 dB";     // the Output control

    // Reference card: the loaded file's envelope (dB, evenly spaced over `cardSeconds`) and, for recordings,
    // the 4 s windows used (start seconds).
    std::vector<float> cardEnvelopeDb;
    float cardSeconds = 4.0f;
    std::vector<float> cardWindowsSec;
    juce::String cardNote;              // e.g. "Fine-tuned in 0.41 s"
    juce::String cardInfo;              // e.g. "48 kHz  4.0 s  mono  full bandwidth"
    bool fineTuneOn = true;             // impulse responses only
    juce::StringArray notices;          // plain-language warnings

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

    // Numbers row: label, match value, reference value (already formatted).
    struct Number { juce::String label, match, reference, tooltip; };
    std::vector<Number> numbers;

    // Status bar
    juce::String statusLeft, statusRight;
};
} // namespace roommatch::ui
