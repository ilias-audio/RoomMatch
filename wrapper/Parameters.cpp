#include "Parameters.h"

#include <cmath>

namespace roommatch::plugin
{
namespace
{
using Range = juce::NormalisableRange<float>;

enum class Scale { linear, log, square };

struct Spec
{
    const char* id;
    const char* name;
    float lo, hi, neutral;
    Scale scale;
    bool fromMatch;     // acts on the model's knobs, so it has a matched position
};

// Ranges and neutral values follow fdnb::Controls. Log scales put x2 and x0.5 symmetric about x1; the square
// scale gives pre-delay more travel at short times. The cuts are off at their open ends.
constexpr Spec specs[] {
    { param::predelay, "Pre-delay", 0.0f, 250.0f, 0.0f, Scale::square, false },
    { param::decay, "Decay", 0.25f, 4.0f, 1.0f, Scale::log, true },
    { param::bassDecay, "Bass decay", 0.5f, 2.0f, 1.0f, Scale::log, true },
    { param::trebleDecay, "Treble decay", 0.25f, 2.0f, 1.0f, Scale::log, true },
    { param::size, "Size", 0.5f, 2.0f, 1.0f, Scale::log, true },
    { param::diffusion, "Diffusion", -100.0f, 100.0f, 0.0f, Scale::linear, true },
    { param::width, "Width", 0.0f, 100.0f, 0.0f, Scale::linear, false },
    { param::direct, "Direct", -30.0f, 12.0f, 0.0f, Scale::linear, true },
    { param::early, "Early", -30.0f, 12.0f, 0.0f, Scale::linear, true },
    { param::late, "Late", -30.0f, 12.0f, 0.0f, Scale::linear, true },
    { param::low, "Low", -12.0f, 12.0f, 0.0f, Scale::linear, true },
    { param::high, "High", -12.0f, 12.0f, 0.0f, Scale::linear, true },
    { param::lowCut, "Low cut", 20.0f, 1000.0f, 20.0f, Scale::log, false },
    { param::highCut, "High cut", 1000.0f, 20000.0f, 20000.0f, Scale::log, false },
    { param::mix, "Mix", 0.0f, 100.0f, 100.0f, Scale::linear, false },
    { param::output, "Output", -24.0f, 12.0f, 0.0f, Scale::linear, false },
};

const Spec* find (const juce::String& id)
{
    for (const auto& s : specs)
        if (id == s.id)
            return &s;
    return nullptr;
}

float to0to1 (Scale scale, float a, float b, float v)
{
    switch (scale)
    {
        case Scale::log: return std::log (v / a) / std::log (b / a);
        case Scale::square: return std::sqrt ((v - a) / (b - a));
        case Scale::linear: break;
    }
    return (v - a) / (b - a);
}

float from0to1 (Scale scale, float a, float b, float x)
{
    switch (scale)
    {
        case Scale::log: return a * std::pow (b / a, x);
        case Scale::square: return a + (b - a) * x * x;
        case Scale::linear: break;
    }
    return a + (b - a) * x;
}

/** The control's range. Values within 1e-5 of the travel from the neutral value snap to it: the host's 0..1
    round trip is inexact in float (0 dB on -30..+12 comes back as -1.9e-6 dB), and the controls leave the match
    unchanged only at exactly neutral values. */
Range rangeFor (const Spec& s)
{
    const auto scale = s.scale;
    const auto neutral = s.neutral;
    return { s.lo, s.hi,
             [scale] (float a, float b, float x) { return from0to1 (scale, a, b, x); },
             [scale] (float a, float b, float v) { return to0to1 (scale, a, b, v); },
             [scale, neutral] (float a, float b, float v) {
                 v = juce::jlimit (a, b, v);
                 return std::abs (to0to1 (scale, a, b, v) - to0to1 (scale, a, b, neutral)) < 1e-5f ? neutral : v;
             } };
}

constexpr float lowCutOff = 20.0f, highCutOff = 20000.0f;

juce::String signedDb (float v)
{
    if (std::abs (v) < 0.05f)
        return "0.0 dB";
    return (v > 0.0f ? "+" : "") + juce::String (v, 1) + " dB";
}

juce::String hertz (float v)
{
    return v < 1000.0f ? juce::String (juce::roundToInt (v)) + " Hz" : juce::String (v / 1000.0f, 1) + " kHz";
}
} // namespace

juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    for (const auto& s : specs)
    {
        if (juce::String (s.id) == param::direct)     // the switch sits with the levels, before Direct
            layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { param::directMode, 1 },
                                                                      "Direct mode",
                                                                      juce::StringArray { "Matched", "From input" }, 0));
        const juce::String id (s.id);
        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { s.id, 1 }, s.name, rangeFor (s), s.neutral,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (
                [id] (float v, int) { return formatValue (id, v); })));
    }
    return layout;
}

fdnb::Controls readControls (const juce::AudioProcessorValueTreeState& state)
{
    return ControlReader (state).read();
}

ControlReader::ControlReader (const juce::AudioProcessorValueTreeState& state)
{
    for (const auto* id : param::all)
        raw.push_back (state.getRawParameterValue (id));
}

fdnb::Controls ControlReader::read() const noexcept
{
    const auto v = [this] (const char* id) {
        for (std::size_t k = 0; k < std::size (param::all); ++k)
            if (param::all[k] == id)     // the same constants: comparing the pointers is enough
                return static_cast<double> (raw[k]->load());
        return 0.0;
    };
    fdnb::Controls c;
    c.predelayMs = v (param::predelay);
    c.decay = v (param::decay);
    c.bassDecay = v (param::bassDecay);
    c.trebleDecay = v (param::trebleDecay);
    c.size = v (param::size);
    c.diffusion = v (param::diffusion) / 100.0;
    c.width = v (param::width) / 100.0;
    c.directMatched = v (param::directMode) < 0.5;
    c.directDb = v (param::direct);
    c.earlyDb = v (param::early);
    c.lateDb = v (param::late);
    c.lowDb = v (param::low);
    c.highDb = v (param::high);
    c.lowCutHz = v (param::lowCut) <= lowCutOff ? 0.0 : v (param::lowCut);
    c.highCutHz = v (param::highCut) >= highCutOff ? 0.0 : v (param::highCut);
    c.mix = v (param::mix) / 100.0;
    c.outputDb = v (param::output);
    return c;
}

juce::String formatValue (const juce::String& id, float v)
{
    if (id == param::predelay)
        return juce::String (juce::roundToInt (v)) + " ms";
    if (id == param::decay || id == param::bassDecay || id == param::trebleDecay)
        return juce::String::fromUTF8 ("\xc3\x97") + juce::String (v, 2);
    if (id == param::size)
        return juce::String (juce::roundToInt (100.0f * v)) + " %";
    if (id == param::diffusion)
    {
        const auto r = juce::roundToInt (v);
        return (r > 0 ? "+" : "") + juce::String (r) + " %";
    }
    if (id == param::width || id == param::mix)
        return juce::String (juce::roundToInt (v)) + " %";
    if (id == param::lowCut)
        return v <= lowCutOff ? "Off" : hertz (v);
    if (id == param::highCut)
        return v >= highCutOff ? "Off" : hertz (v);
    return signedDb (v);
}

float neutralValue (const juce::String& id)
{
    const auto* s = find (id);
    return s != nullptr ? s->neutral : 0.0f;
}

bool comesFromMatch (const juce::String& id)
{
    const auto* s = find (id);
    return s != nullptr && s->fromMatch;
}
} // namespace roommatch::plugin
