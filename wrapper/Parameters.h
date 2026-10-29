#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "engines/fdn_b/Controls.hpp"

namespace roommatch::plugin
{
/** The host-automatable parameters: the engineer's 16 controls and the Direct-mode switch, all relative to the
    match (fdnb::Controls), so automation keeps its meaning after a re-match. The ids carry version 1: a parameter
    whose meaning changes gets a new id, never a new range under the old one. */
namespace param
{
inline constexpr const char* predelay = "predelay";
inline constexpr const char* decay = "decay";
inline constexpr const char* bassDecay = "bassDecay";
inline constexpr const char* trebleDecay = "trebleDecay";
inline constexpr const char* size = "size";
inline constexpr const char* diffusion = "diffusion";
inline constexpr const char* width = "width";
inline constexpr const char* directMode = "directMode";
inline constexpr const char* direct = "direct";
inline constexpr const char* early = "early";
inline constexpr const char* late = "late";
inline constexpr const char* low = "low";
inline constexpr const char* high = "high";
inline constexpr const char* lowCut = "lowCut";
inline constexpr const char* highCut = "highCut";
inline constexpr const char* mix = "mix";
inline constexpr const char* output = "output";
} // namespace param

juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

/** The controls as the parameters stand. Reads the parameters' atomics, so any thread may call it. */
fdnb::Controls readControls (const juce::AudioProcessorValueTreeState&);

/** A float parameter's value as text (the knob and the host show the same). */
juce::String formatValue (const juce::String& id, float value);

/** The value at which a control leaves the match unchanged (its default). */
float neutralValue (const juce::String& id);

/** True for the controls that act on the model's knobs, and so have a matched position to mark. */
bool comesFromMatch (const juce::String& id);
} // namespace roommatch::plugin
