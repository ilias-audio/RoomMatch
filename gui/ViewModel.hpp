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
    bool kindChosen = false;            // the engineer overrode the impulse-response / recording guess
    bool kindCanChange = false;         // the file can be matched again as the other kind (it was loaded, not built in)
    juce::String outputText = "0.0 dB";     // the Output control

    // Listening: the Monitor switch and the source chip in the header, the card's player. The editor refreshes it
    // at 30 Hz on its own (MainView::setTransport), so a moving playhead never redraws the graphs.
    struct Transport
    {
        Monitor monitor = Monitor::match;
        bool referenceAvailable = true;     // an impulse response loaded in this session
        juce::String sourceName = "Drums";  // what plays through the plugin in place of its input
        bool sourcePlaying = false, sourceLoading = false;
        bool canPlayFile = false, filePlaying = false;
        float fileSeconds = 0.0f;           // the card's playhead, while the file plays
    };
    Transport transport;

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

    // The graphs' other tabs.
    // Energy decay, First 100 ms: the mean power of each 1 ms frame (frame j covers j .. j + 1 ms) in dB re the
    // reference's loudest frame (the match's own without a reference), floored 60 dB below it. The reference's is
    // empty without a reference.
    std::vector<float> earlyReferenceDb, earlyMatchDb;
    // Relief, Difference: the match's relief minus the reference's, dB, averaged over 1/6 octave in each frame, in
    // the same layout as reliefMatchDb; NaN where either is masked, empty without a reference.
    std::vector<float> reliefDifferenceDb;
    // Spectrum, Direct / Early / Late: third-octave levels in the windows of the colour comparison, measured from
    // each response's own peak: direct -0.5 .. 2.5 ms (bands from 400 Hz), early 2.5 .. 50 ms (from 100 Hz), late
    // 50 ms to the reference's noise floor (from 63 Hz). dB re the window's own 1 kHz band, so every window reads
    // on the Whole tab's axis; NaN for a window too short to measure, or without a reference.
    struct SpectrumWindow
    {
        std::vector<float> frequencyHz, referenceDb, matchDb;
    };
    std::array<SpectrumWindow, 3> spectrumWindows;   // direct, early, late

    // Numbers row: label, match value, reference value (already formatted).
    struct Number { juce::String label, match, reference, tooltip; };
    std::vector<Number> numbers;

    // Room details: tables the editor formats and the view only lays out. A table without column titles is a list
    // of label and value.
    struct Table
    {
        juce::String title;
        juce::StringArray columns;
        std::vector<juce::StringArray> rows;
        juce::String note;
    };
    std::vector<Table> details;

    // Status bar
    juce::String statusLeft, statusRight;
};
} // namespace roommatch::ui
