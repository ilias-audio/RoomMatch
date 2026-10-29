#include "PluginEditor.h"
#include "PluginProcessor.h"

#include "roommatch/version.hpp"

namespace
{
// Dark tokens of the public website (derived from the project's brand colours).
const juce::Colour background { 0xff0a1120 };
const juce::Colour ink        { 0xffe8edf7 };
const juce::Colour muted      { 0xff8894ae };
const juce::Colour turquoise  { 0xff4fb4d0 };
} // namespace

RoomMatchEditor::RoomMatchEditor (RoomMatchProcessor& p)
    : AudioProcessorEditor (p), processor (p)
{
    setSize (640, 360);
}

void RoomMatchEditor::paint (juce::Graphics& g)
{
    g.fillAll (background);

    auto area = getLocalBounds().reduced (32);

    g.setColour (ink);
    g.setFont (juce::FontOptions (32.0f, juce::Font::bold));
    g.drawText (JucePlugin_Name, area.removeFromTop (56), juce::Justification::centredLeft);

    g.setColour (turquoise);
    g.setFont (juce::FontOptions (18.0f));
    g.drawText ("Smoke build: audio passes straight through", area.removeFromTop (32), juce::Justification::centredLeft);

    area.removeFromTop (24);
    g.setColour (muted);
    g.setFont (juce::FontOptions (15.0f));

    const auto sampleRate = processor.getCurrentSampleRate();
    const juce::StringArray lines {
        "Version " + juce::String (JucePlugin_VersionString) + " (core " + juce::String (roommatch::versionString()) + ")",
        juce::SystemStats::getJUCEVersion(),
        juce::SystemStats::getOperatingSystemName() + ", " + juce::SystemStats::getCpuModel(),
        juce::String ("Host: ") + juce::PluginHostType().getHostDescription()
            + (sampleRate > 0.0 ? ", " + juce::String (sampleRate / 1000.0, 1) + " kHz" : juce::String()),
        "Wrapper: " + juce::String (juce::AudioProcessor::getWrapperTypeDescription (processor.wrapperType))
    };

    for (const auto& line : lines)
        g.drawText (line, area.removeFromTop (24), juce::Justification::centredLeft);
}
