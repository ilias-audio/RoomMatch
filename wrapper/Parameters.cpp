#include "Parameters.h"

#include <cmath>

#include "GraphData.hpp"

namespace roommatch::plugin
{
namespace
{
using Range = juce::NormalisableRange<float>;
using fdnb::ControlSpec;

juce::String idOf (const ControlSpec& s) { return juce::String (s.id.data(), s.id.size()); }

/** The control's range. Values within 1e-5 of the travel from the neutral value snap to it: the host's 0..1
    round trip is inexact in float (0 dB on -30..+12 comes back as -1.9e-6 dB), and the controls leave the match
    unchanged only at exactly neutral values. */
Range rangeFor (const ControlSpec& s)
{
    const auto spec = s;
    const auto lo = static_cast<float> (s.lo), hi = static_cast<float> (s.hi), neutral = static_cast<float> (s.neutral);
    return { lo, hi,
             [spec] (float, float, float x) { return static_cast<float> (fdnb::controlFrom01 (spec, x)); },
             [spec] (float, float, float v) { return static_cast<float> (fdnb::controlTo01 (spec, v)); },
             [spec, neutral] (float a, float b, float v) {
                 v = juce::jlimit (a, b, v);
                 return std::abs (fdnb::controlTo01 (spec, v) - fdnb::controlTo01 (spec, neutral)) < 1e-5 ? neutral : v;
             } };
}

const ControlSpec* find (const juce::String& id)
{
    const auto index = fdnb::controlIndex (id.toStdString());
    return index >= 0 ? &fdnb::controlSpecs()[static_cast<std::size_t> (index)] : nullptr;
}
} // namespace

juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    for (const auto& s : fdnb::controlSpecs())
    {
        const auto id = idOf (s);
        if (id == param::direct)     // the switch sits with the levels, before Direct
            layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { param::directMode, 1 },
                                                                      "Direct mode",
                                                                      juce::StringArray { "Matched", "From input" }, 0));
        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { id, s.version }, juce::String (s.name.data(), s.name.size()), rangeFor (s),
            static_cast<float> (s.neutral),
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (
                [id] (float v, int) { return formatValue (id, v); })));
    }
    // Listening switches, last: what the plugin plays and what feeds it.
    layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { param::monitor, 2 }, "Monitor",
                                                              juce::StringArray { "Reference", "Match", "Dry" }, 1));
    layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { param::audition, 2 }, "Audition",
                                                              juce::StringArray { "Input", "Voice", "Drums", "Clicks" }, 0));
    return layout;
}

ControlReader::ControlReader (const juce::AudioProcessorValueTreeState& state)
{
    for (const auto& s : fdnb::controlSpecs())
        raw.push_back (state.getRawParameterValue (idOf (s)));
    directMode = state.getRawParameterValue (param::directMode);
    monitor = state.getRawParameterValue (param::monitor);
    audition = state.getRawParameterValue (param::audition);
}

fdnb::Controls ControlReader::read() const noexcept
{
    fdnb::Controls c;
    for (std::size_t i = 0; i < raw.size(); ++i)
        if (raw[i] != nullptr)
            fdnb::setControl (c, i, static_cast<double> (raw[i]->load()));
    c.directMatched = directMode == nullptr || directMode->load() < 0.5f;
    return c;
}

Settings ControlReader::readAll() const noexcept
{
    Settings s;
    s.controls = read();
    s.monitor = static_cast<Monitor> (juce::jlimit (0, 2, monitor != nullptr ? juce::roundToInt (monitor->load()) : 1));
    s.audition = static_cast<Audition> (juce::jlimit (0, 3, audition != nullptr ? juce::roundToInt (audition->load()) : 0));
    return s;
}

fdnb::Controls readControls (const juce::AudioProcessorValueTreeState& state)
{
    return ControlReader (state).read();
}

juce::String formatValue (const juce::String& id, float v)
{
    return ui::formatControl (id, static_cast<double> (v));
}

float neutralValue (const juce::String& id)
{
    const auto* s = find (id);
    return s != nullptr ? static_cast<float> (s->neutral) : 0.0f;
}

bool comesFromMatch (const juce::String& id)
{
    const auto* s = find (id);
    return s != nullptr && s->fromMatch;
}
} // namespace roommatch::plugin
