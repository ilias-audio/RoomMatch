#include "PluginProcessor.h"
#include "PluginEditor.h"

RoomMatchProcessor::RoomMatchProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true))
{
}

void RoomMatchProcessor::prepareToPlay (double sampleRate, int)
{
    currentSampleRate = sampleRate;
}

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

juce::AudioProcessorEditor* RoomMatchProcessor::createEditor()
{
    return new RoomMatchEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new RoomMatchProcessor();
}
