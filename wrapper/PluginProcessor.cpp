#include "PluginProcessor.h"
#include "PluginEditor.h"

#include <algorithm>
#include <cmath>

namespace
{
constexpr double kGlideSeconds = 0.02;   // output gain, mix and the dry path, as the engine's gains
} // namespace

RoomMatchProcessor::RoomMatchProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      state (*this, nullptr, "Parameters", roommatch::plugin::createParameterLayout()),
      controls (state),
      matcher ([this] (const roommatch::plugin::Matcher::Outcome& o) { matched (o); })
{
    // Until files can be loaded, the plugin opens on the first built-in example.
    if (const auto names = roommatch::plugin::exampleNames(); ! names.isEmpty())
        if (auto m = roommatch::plugin::loadExample (names[0]))
            current = std::move (*m);
    startTimerHz (30);
}

RoomMatchProcessor::~RoomMatchProcessor()
{
    stopTimer();
}

void RoomMatchProcessor::prepareToPlay (double sampleRate, int maximumExpectedSamplesPerBlock)
{
    const juce::ScopedLock hold (engineLock);     // the timer's updateEngine may run on another thread
    hostRate = sampleRate;
    blockSize = std::max (1, maximumExpectedSamplesPerBlock);
    engine.prepare (blockSize);
    for (auto* v : { &mono, &wetL, &wetR })
        v->assign (static_cast<std::size_t> (blockSize), 0.0f);

    const auto c = controls.read();
    for (auto* g : { &outputGain, &wetGain, &dryGain })
        g->reset (sampleRate, kGlideSeconds);
    outputGain.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (static_cast<float> (c.outputDb)));
    wetGain.setCurrentAndTargetValue (c.directMatched ? 1.0f : static_cast<float> (c.mix));
    dryGain.setCurrentAndTargetValue (c.directMatched ? 0.0f : 1.0f);
    for (auto& f : lowCut)
        f.reset();
    for (auto& f : highCut)
        f.reset();
    lowCutHz = highCutHz = 0.0f;
    updateEngine (true);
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

void RoomMatchProcessor::updateEngine (bool force)
{
    const juce::ScopedLock hold (engineLock);
    const auto c = controls.read();
    const auto ft = fineTuneActive();
    if (! force && sentControls == c && sentFineTune == ft && sentMatch == matchSerial)
        return;
    sentControls = c;
    sentFineTune = ft;
    sentMatch = matchSerial;

    const auto p = roommatch::fdnb::applyControls (activeBase(), c);
    const auto extra = static_cast<int> (std::lround (c.predelayMs * roommatch::fdnb::kFs / 1000.0));
    engine.setParams (p, {}, c.width, extra, c.directMatched);
    const auto longest = *std::max_element (p.rt60.begin(), p.rt60.end());
    tailSeconds = std::min (20.0, 1.5 * longest + (p.predelay + extra) / roommatch::fdnb::kFs);
}

void RoomMatchProcessor::updateCuts() noexcept
{
    // Butterworth (12 dB per octave) on the reverb, outside the model; the corners follow the host's rate.
    const auto c = controls.read();
    const auto rate = hostRate.load();
    const auto low = static_cast<float> (c.lowCutHz), high = static_cast<float> (std::min (c.highCutHz, 0.45 * rate));
    if (! juce::exactlyEqual (low, lowCutHz))
    {
        lowCutHz = low;
        if (low > 0.0f)
            for (auto& f : lowCut)
                f.setCoefficients (juce::IIRCoefficients::makeHighPass (rate, low));
    }
    if (! juce::exactlyEqual (high, highCutHz))
    {
        highCutHz = high;
        if (high > 0.0f)
            for (auto& f : highCut)
                f.setCoefficients (juce::IIRCoefficients::makeLowPass (rate, high));
    }
}

void RoomMatchProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const auto numIn  = getTotalNumInputChannels();
    const auto numOut = getTotalNumOutputChannels();
    const auto total  = buffer.getNumSamples();
    for (auto ch = numIn; ch < numOut; ++ch)
        buffer.clear (ch, 0, total);
    if (blockSize == 0 || numOut == 0)
        return;

    // Direct mode Matched: the whole matched room. From input: the host's dry signal plus Mix x the room without
    // its modelled direct sound (the engine fades that out).
    const auto c = controls.read();
    outputGain.setTargetValue (juce::Decibels::decibelsToGain (static_cast<float> (c.outputDb)));
    wetGain.setTargetValue (c.directMatched ? 1.0f : static_cast<float> (c.mix));
    dryGain.setTargetValue (c.directMatched ? 0.0f : 1.0f);
    updateCuts();

    for (int start = 0; start < total; start += blockSize)
    {
        const auto n = std::min (blockSize, total - start);
        for (int i = 0; i < n; ++i)
        {
            auto s = 0.0f;
            for (int ch = 0; ch < numIn; ++ch)
                s += buffer.getSample (ch, start + i);
            mono[static_cast<std::size_t> (i)] = numIn > 0 ? s / static_cast<float> (numIn) : 0.0f;
        }
        engine.process (mono.data(), wetL.data(), wetR.data(), n);
        if (lowCutHz > 0.0f)
        {
            lowCut[0].processSamples (wetL.data(), n);
            lowCut[1].processSamples (wetR.data(), n);
        }
        if (highCutHz > 0.0f)
        {
            highCut[0].processSamples (wetL.data(), n);
            highCut[1].processSamples (wetR.data(), n);
        }

        for (int i = 0; i < n; ++i)
        {
            const auto k = static_cast<std::size_t> (i);
            const auto g = outputGain.getNextValue(), w = wetGain.getNextValue(), d = dryGain.getNextValue();
            // Read the dry samples before this sample's outputs overwrite them (a mono input feeds both outputs).
            const auto dryL = numIn > 0 ? buffer.getSample (0, start + i) : 0.0f;
            const auto dryR = numIn > 1 ? buffer.getSample (1, start + i) : dryL;
            if (numOut == 1)
                buffer.setSample (0, start + i, g * (d * mono[k] + w * 0.5f * (wetL[k] + wetR[k])));
            else
            {
                buffer.setSample (0, start + i, g * (d * dryL + w * wetL[k]));
                buffer.setSample (1, start + i, g * (d * dryR + w * wetR[k]));
            }
        }
    }
}

void RoomMatchProcessor::matchFile (const juce::File& file)
{
    status = "Matching " + file.getFileName() + juce::String::fromUTF8 ("\xe2\x80\xa6");
    ++version;
    matcher.matchFile (file);
}

bool RoomMatchProcessor::matchFileNow (const juce::File& file)
{
    const auto outcome = matcher.matchNow (file);
    matched (outcome);
    return outcome.match.has_value();
}

void RoomMatchProcessor::matched (const roommatch::plugin::Matcher::Outcome& outcome)
{
    status = outcome.error;
    if (outcome.match)
        setMatch (*outcome.match);
    ++version;
}

void RoomMatchProcessor::setMatch (roommatch::plugin::Match m)
{
    {
        const juce::ScopedLock hold (engineLock);
        current = std::move (m);
        fineTune = true;
        ++matchSerial;
    }
    updateEngine (true);
}

void RoomMatchProcessor::setFineTune (bool on)
{
    fineTune = on;
    updateEngine (true);
}

const roommatch::fdnb::Params& RoomMatchProcessor::activeBase() const noexcept
{
    return fineTuneActive() ? *current.fineTuned : current.network;
}

// Saved: the controls, the Fine-tune switch, and the match: an example by name, a matched file as its knob sets (so
// a session recalls without the network; the graphs compare with the file again once it is dropped again).
void RoomMatchProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    auto s = state.copyState();
    if (current.path.isEmpty())
        s.setProperty ("example", current.name, nullptr);
    else
    {
        nlohmann::json j { { "file", current.fileName.toStdString() }, { "path", current.path.toStdString() },
                           { "kind", current.impulseResponse ? "impulse_response" : "recording" },
                           { "edge_hz", current.network.edgeHz },
                           { "network", roommatch::plugin::paramsToJson (current.network) } };
        if (current.fineTuned)
            j["fine_tuned"] = roommatch::plugin::paramsToJson (*current.fineTuned);
        s.setProperty ("match", juce::String::fromUTF8 (j.dump().c_str()), nullptr);
    }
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
    {
        const juce::ScopedLock hold (engineLock);
        fineTune = s.getProperty ("fineTune", true);
        if (auto m = roommatch::plugin::loadExample (s.getProperty ("example").toString()))
            current = std::move (*m);
        else if (s.hasProperty ("match"))
        {
            try
            {
                const auto j = nlohmann::json::parse (s.getProperty ("match").toString().toStdString());
                roommatch::plugin::Match restored;
                restored.fileName = juce::String::fromUTF8 (j.at ("file").get<std::string>().c_str());
                restored.name = juce::File::createFileWithoutCheckingPath (restored.fileName).getFileNameWithoutExtension();
                restored.path = juce::String::fromUTF8 (j.at ("path").get<std::string>().c_str());
                restored.impulseResponse = j.at ("kind") == "impulse_response";
                const double edge = j.at ("edge_hz");
                restored.network = roommatch::plugin::paramsFromJson (j.at ("network"), edge);
                if (j.contains ("fine_tuned"))
                    restored.fineTuned = roommatch::plugin::paramsFromJson (j.at ("fine_tuned"), edge);
                if (restored.impulseResponse)
                    restored.notices.add ("Restored from the session: drop " + restored.fileName + " again to compare with it.");
                current = std::move (restored);
            }
            catch (const std::exception&) {}   // a damaged session keeps the current match
        }
        ++matchSerial;
        ++version;
    }
    s.removeProperty ("example", nullptr);
    s.removeProperty ("match", nullptr);
    s.removeProperty ("fineTune", nullptr);
    state.replaceState (s);
    updateEngine (true);
}

juce::AudioProcessorEditor* RoomMatchProcessor::createEditor()
{
    return new RoomMatchEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new RoomMatchProcessor();
}
