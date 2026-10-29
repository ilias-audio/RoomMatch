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
    juce::String name, fileName, credit;
    bool impulseResponse = true;
    fdnb::Params network;
    std::optional<fdnb::Params> fineTuned;
    std::shared_ptr<const std::vector<double>> reference;     // 48 kHz, unit energy over its first 4 s
};

/** Knobs in the model bundle's JSON layout (golden data, examples, presets): the "params" object, plus the band
    edge kept beside it. Throws std::exception on a missing or malformed field. */
fdnb::Params paramsFromJson (const nlohmann::json& params, double edgeHz);
nlohmann::json paramsToJson (const fdnb::Params&);

/** The built-in examples: pre-matched rooms embedded in the binary (credits in assets/examples/CREDITS.md). */
juce::StringArray exampleNames();
std::optional<Match> loadExample (const juce::String& name);
} // namespace roommatch::plugin
