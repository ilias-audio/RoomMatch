#pragma once

#include <memory>
#include <optional>
#include <vector>

#include <juce_core/juce_core.h>
#include <nlohmann/json.hpp>

#include "engines/fdn_b/Params.hpp"

namespace roommatch::plugin
{
/** What a match produced: the network's knobs, the Fine-tune's correction of them (impulse responses only), and
    the reference that the graphs and the Monitor compare against. */
struct Match
{
    juce::String name, fileName, credit, path;
    bool impulseResponse = true;
    fdnb::Params network;
    std::optional<fdnb::Params> fineTuned;
    std::shared_ptr<const std::vector<double>> reference;     // 48 kHz, unit energy over its first 4 s; none for a
                                                              // recording (or a session whose file is gone)
    std::shared_ptr<const std::vector<float>> recording;      // a recording as heard (48 kHz mono, peak -6 dBFS): what
                                                              // Monitor Reference plays for a match without an IR
    bool live = false;                                        // matched from the live input (Listen)
    // The reference card: the loaded file's 10 ms envelope (dB re its loudest frame) and the 4 s windows the network
    // heard (start, seconds).
    std::vector<float> cardEnvelopeDb;
    float cardSeconds = 0.0f;
    std::vector<float> cardWindowsSec;
    juce::StringArray notices;                                // plain-language warnings about this match
    double networkMs = 0.0, fineTuneMs = 0.0;
};

/** The card's envelope: 10 ms RMS of `x` (48 kHz) in dB re its loudest frame. */
std::vector<float> envelopeDb (const std::vector<double>& x);

/** Knobs in the model bundle's JSON layout (golden data, examples, presets): the "params" object, plus the band
    edge kept beside it. Throws std::exception on a missing or malformed field. */
fdnb::Params paramsFromJson (const nlohmann::json& params, double edgeHz);
nlohmann::json paramsToJson (const fdnb::Params&);

/** The built-in examples: pre-matched rooms embedded in the binary (credits in assets/examples/CREDITS.md), with any
    notices their match had. */
juce::StringArray exampleNames();
std::optional<Match> loadExample (const juce::String& name);
} // namespace roommatch::plugin
