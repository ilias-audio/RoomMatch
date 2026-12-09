#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "engines/fdn_b/Controls.hpp"

namespace roommatch::plugin
{
/** The host-automatable parameters: every continuous control of fdnb::controlSpecs() (the 16 macro controls of
    version 1, then the engine's per-band, per-line and early-reflection controls of version 2), all relative to the
    match, so automation keeps its meaning after a re-match; and three switches: Direct mode, Monitor (what the plugin
    plays: the measured reference, the match or the dry input) and Audition (what feeds it: the host's input or a
    built-in voice, drum loop or clicks). Ids never change meaning: a parameter whose meaning changes gets a new id. */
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
inline constexpr const char* monitor = "monitor";
inline constexpr const char* audition = "audition";
} // namespace param

/** Monitor choices, in the parameter's order. */
enum class Monitor { reference, match, dry };
/** Audition choices, in the parameter's order. */
enum class Audition { host, voice, drums, clicks };

juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

/** Everything the parameters say, read from their atomics. */
struct Settings
{
    fdnb::Controls controls;
    Monitor monitor = Monitor::match;
    Audition audition = Audition::host;
    bool operator== (const Settings&) const = default;
};

/** Reads the parameters through their atomics, looked up once: safe on any thread, the audio thread included. */
class ControlReader
{
public:
    explicit ControlReader (const juce::AudioProcessorValueTreeState&);
    fdnb::Controls read() const noexcept;
    Settings readAll() const noexcept;

private:
    std::vector<const std::atomic<float>*> raw;     // in the order of fdnb::controlSpecs()
    const std::atomic<float>* directMode = nullptr;
    const std::atomic<float>* monitor = nullptr;
    const std::atomic<float>* audition = nullptr;
};

/** The controls as the parameters stand (looks them up by id, which may allocate: not on the audio thread). */
fdnb::Controls readControls (const juce::AudioProcessorValueTreeState&);

/** A float parameter's value as the host shows it. */
juce::String formatValue (const juce::String& id, float value);

/** The value at which a control leaves the match unchanged (its default). */
float neutralValue (const juce::String& id);

/** True for the controls that act on the model's knobs, and so have a matched position to mark. */
bool comesFromMatch (const juce::String& id);
} // namespace roommatch::plugin
