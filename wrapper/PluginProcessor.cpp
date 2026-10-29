#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "Parameters.h"

RoomMatchProcessor::RoomMatchProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      state (*this, nullptr, "Parameters", roommatch::plugin::createParameterLayout())
{
    // Until files can be loaded, the plugin opens on the first built-in example.
    if (const auto names = roommatch::plugin::exampleNames(); ! names.isEmpty())
        if (auto m = roommatch::plugin::loadExample (names[0]))
            current = std::move (*m);
}

void RoomMatchProcessor::prepareToPlay (double, int) {}

bool RoomMatchProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    // The reverb sums its input to mono, so mono or stereo in, mono or stereo out.
    const auto isMonoOrStereo = [] (const juce::AudioChannelSet& set)
    {
        return set == juce::AudioChannelSet::mono() || set == juce::AudioChannelSet::stereo();
    };

    return isMonoOrStereo (layouts.getMainInputChannelSet()) && isMonoOrStereo (layouts.getMainOutputChannelSet());
}

void RoomMatchProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const auto numIn  = getTotalNumInputChannels();
    const auto numOut = getTotalNumOutputChannels();

    // Pass-through: a mono input feeds every output channel.
    for (auto ch = numIn; ch < numOut; ++ch)
    {
        if (numIn > 0)
            buffer.copyFrom (ch, 0, buffer, 0, 0, buffer.getNumSamples());
        else
            buffer.clear (ch, 0, buffer.getNumSamples());
    }
}

const roommatch::fdnb::Params& RoomMatchProcessor::activeBase() const noexcept
{
    return fineTuneActive() ? *current.fineTuned : current.network;
}

// Saved: the controls, the Fine-tune switch and which example is loaded (sessions will keep the knob sets
// themselves once files can be matched).
void RoomMatchProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    auto s = state.copyState();
    s.setProperty ("example", current.name, nullptr);
    s.setProperty ("fineTune", fineTune, nullptr);
    if (const auto xml = s.createXml())
        copyXmlToBinary (*xml, dest);
}

void RoomMatchProcessor::setStateInformation (const void* data, int size)
{
    const auto xml = getXmlFromBinary (data, size);
    if (xml == nullptr || ! xml->hasTagName (state.state.getType()))
        return;
    auto s = juce::ValueTree::fromXml (*xml);
    fineTune = s.getProperty ("fineTune", true);
    if (auto m = roommatch::plugin::loadExample (s.getProperty ("example").toString()))
        current = std::move (*m);
    s.removeProperty ("example", nullptr);
    s.removeProperty ("fineTune", nullptr);
    state.replaceState (s);
}

juce::AudioProcessorEditor* RoomMatchProcessor::createEditor()
{
    return new RoomMatchEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new RoomMatchProcessor();
}
