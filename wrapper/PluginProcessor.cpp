#include "PluginProcessor.h"
#include "PluginEditor.h"

#include <algorithm>
#include <cmath>

#include "RoomMatchAudition.h"

namespace
{
constexpr double kGlideSeconds = 0.02;     // output gain, mix, the dry path and the Monitor switch
constexpr double kListenStep = 4.0;        // a new live match for every 4 s of input
constexpr double kListenMax = 60.0;        // Listen stops after a minute (the matcher reads the first minute)
constexpr float kClickLevel = 0.7f;        // one sample, every 2 s

/** A built-in audition clip (16-bit WAV, 48 kHz mono) as floats. */
std::shared_ptr<const std::vector<float>> decodeClip (const char* name)
{
    int size = 0;
    const auto* data = RoomMatchAudition::getNamedResource (name, size);
    if (data == nullptr || size <= 0)
        return std::make_shared<const std::vector<float>>();
    juce::WavAudioFormat wav;
    const std::unique_ptr<juce::AudioFormatReader> reader (
        wav.createReaderFor (new juce::MemoryInputStream (data, static_cast<std::size_t> (size), false), true));
    if (reader == nullptr)
        return std::make_shared<const std::vector<float>>();
    juce::AudioBuffer<float> b (1, static_cast<int> (reader->lengthInSamples));
    reader->read (&b, 0, b.getNumSamples(), 0, true, false);
    return std::make_shared<const std::vector<float>> (b.getReadPointer (0), b.getReadPointer (0) + b.getNumSamples());
}

/** `x` at 48 kHz, played at `rate`: resampled so it keeps its pitch (Lagrange interpolation). */
std::vector<float> at (const std::vector<float>& x, double rate)
{
    if (x.empty() || std::abs (rate - 48000.0) < 1.0)
        return x;
    const auto ratio = 48000.0 / rate;   // input samples per output sample
    std::vector<float> y (static_cast<std::size_t> (static_cast<double> (x.size()) / ratio));
    juce::LagrangeInterpolator interpolator;
    interpolator.process (ratio, x.data(), y.data(), static_cast<int> (y.size()), static_cast<int> (x.size()), 0);
    return y;
}

float toDb (float peak) { return peak > 1e-5f ? 20.0f * std::log10 (peak) : -100.0f; }
} // namespace

void RoomMatchProcessor::EngineThread::run()
{
    while (! threadShouldExit())
    {
        owner.updateEngine();
        wait (16);
    }
}

RoomMatchProcessor::RoomMatchProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      state (*this, nullptr, "Parameters", roommatch::plugin::createParameterLayout()),
      controls (state),
      matcher ([this] (const roommatch::plugin::Matcher::Outcome& o) { matched (o); })
{
    // The plugin opens on the first built-in example.
    if (const auto names = roommatch::plugin::exampleNames(); ! names.isEmpty())
        if (auto m = roommatch::plugin::loadExample (names[0]))
            current = std::move (*m);
    voice48k = decodeClip ("voice_wav");
    drums48k = decodeClip ("drums_wav");
    engineThread.startThread (juce::Thread::Priority::normal);
    startTimerHz (20);
}

RoomMatchProcessor::~RoomMatchProcessor()
{
    engineThread.stopThread (2000);
    stopTimer();
}

void RoomMatchProcessor::prepareAuditionClips (double rate)
{
    voice.samples = at (*voice48k, rate);
    voice.position = 0;
    drums.samples = at (*drums48k, rate);
    drums.position = 0;
    clickPeriod = std::max (1, juce::roundToInt (2.0 * rate));
    clickCountdown = 0;
}

void RoomMatchProcessor::prepareToPlay (double sampleRate, int maximumExpectedSamplesPerBlock)
{
    const juce::ScopedLock hold (engineLock);     // the engine thread's updateEngine may run meanwhile
    hostRate = sampleRate;
    blockSize = std::max (1, maximumExpectedSamplesPerBlock);
    engine.prepare (blockSize);
    referenceFir.prepare (roommatch::fdnb::kIrLength);
    for (auto* v : { &mono, &source, &wetL, &wetR, &refOut })
        v->assign (static_cast<std::size_t> (blockSize), 0.0f);
    prepareAuditionClips (sampleRate);
    publishRecording();

    const auto s = controls.readAll();
    const auto& c = s.controls;
    for (auto* g : { &outputGain, &wetGain, &dryGain, &monitorRef, &monitorMatch, &monitorDry })
        g->reset (sampleRate, kGlideSeconds);
    outputGain.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (static_cast<float> (c.outputDb)));
    wetGain.setCurrentAndTargetValue (c.directMatched ? 1.0f : static_cast<float> (c.mix));
    dryGain.setCurrentAndTargetValue (c.directMatched ? 0.0f : 1.0f);
    monitorRef.setCurrentAndTargetValue (s.monitor == roommatch::plugin::Monitor::reference ? 1.0f : 0.0f);
    monitorMatch.setCurrentAndTargetValue (s.monitor == roommatch::plugin::Monitor::match ? 1.0f : 0.0f);
    monitorDry.setCurrentAndTargetValue (s.monitor == roommatch::plugin::Monitor::dry ? 1.0f : 0.0f);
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
    const auto newMatch = sentMatch != matchSerial;
    sentControls = c;
    sentFineTune = ft;
    sentMatch = matchSerial;

    const auto p = roommatch::fdnb::applyControls (activeBase(), c);
    const auto extra = static_cast<int> (std::lround (c.predelayMs * roommatch::fdnb::kFs / 1000.0));
    engine.setParams (p, {}, c.width, extra, c.directMatched);
    const auto longest = *std::max_element (p.rt60.begin(), p.rt60.end());
    tailSeconds = std::min (20.0, 1.5 * longest + (p.predelay + extra) / roommatch::fdnb::kFs);

    if (newMatch || force)
        referenceFir.setTaps (current.reference != nullptr ? *current.reference : std::vector<double> {});
}

void RoomMatchProcessor::updateCuts (const roommatch::fdnb::Controls& c) noexcept
{
    // Butterworth (12 dB per octave) on the reverb, outside the model; the corners follow the host's rate.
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

float RoomMatchProcessor::nextAudition (roommatch::plugin::Audition a, float hostMono) noexcept
{
    using roommatch::plugin::Audition;
    const auto loop = [] (Clip& clip) {
        if (clip.samples.empty())
            return 0.0f;
        const auto v = clip.samples[clip.position];
        clip.position = (clip.position + 1) % clip.samples.size();
        return v;
    };
    switch (a)
    {
        case Audition::voice: return loop (voice);
        case Audition::drums: return loop (drums);
        case Audition::clicks:
            if (--clickCountdown > 0)
                return 0.0f;
            clickCountdown = clickPeriod;
            return kClickLevel;
        case Audition::host: break;
    }
    return hostMono;
}

void RoomMatchProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    using roommatch::plugin::Audition;
    using roommatch::plugin::Monitor;
    juce::ScopedNoDenormals noDenormals;

    const auto numIn  = getTotalNumInputChannels();
    const auto numOut = getTotalNumOutputChannels();
    const auto total  = buffer.getNumSamples();
    for (auto ch = numIn; ch < numOut; ++ch)
        buffer.clear (ch, 0, total);
    if (blockSize == 0 || numOut == 0)
        return;

    // Direct mode Matched: the whole matched room. From input: the dry signal plus Mix x the room without its
    // modelled direct sound (the engine fades that out).
    const auto settings = controls.readAll();
    const auto& c = settings.controls;
    outputGain.setTargetValue (juce::Decibels::decibelsToGain (static_cast<float> (c.outputDb)));
    wetGain.setTargetValue (c.directMatched ? 1.0f : static_cast<float> (c.mix));
    dryGain.setTargetValue (c.directMatched ? 0.0f : 1.0f);
    updateCuts (c);

    // What Monitor plays. Reference needs an IR (convolution) or a recording (played as it is); without one it plays
    // the match.
    auto* recording = recordingClip.acquire();
    const auto hasIr = referenceFir.hasFilter();
    const auto hasRecording = recording != nullptr && ! recording->samples.empty();
    auto monitor = settings.monitor;
    if (monitor == Monitor::reference && ! hasIr && ! hasRecording)
        monitor = Monitor::match;
    monitorRef.setTargetValue (monitor == Monitor::reference ? 1.0f : 0.0f);
    monitorMatch.setTargetValue (monitor == Monitor::match ? 1.0f : 0.0f);
    monitorDry.setTargetValue (monitor == Monitor::dry ? 1.0f : 0.0f);
    const auto audition = settings.audition;
    const auto capture = listening.load (std::memory_order_relaxed);
    float inPeakBlock = 0.0f, outPeakBlock = 0.0f;

    for (int start = 0; start < total; start += blockSize)
    {
        const auto n = std::min (blockSize, total - start);
        for (int i = 0; i < n; ++i)
        {
            auto s = 0.0f;
            for (int ch = 0; ch < numIn; ++ch)
                s += buffer.getSample (ch, start + i);
            const auto hostMono = numIn > 0 ? s / static_cast<float> (numIn) : 0.0f;
            mono[static_cast<std::size_t> (i)] = hostMono;
            source[static_cast<std::size_t> (i)] = nextAudition (audition, hostMono);
            inPeakBlock = std::max (inPeakBlock, std::abs (source[static_cast<std::size_t> (i)]));
        }

        // Listen captures the host's input (not a built-in source), whatever plays.
        if (capture)
        {
            int s1, n1, s2, n2;
            captureFifo.prepareToWrite (n, s1, n1, s2, n2);
            std::copy_n (mono.data(), n1, captureRing.data() + s1);
            std::copy_n (mono.data() + n1, n2, captureRing.data() + s2);
            captureFifo.finishedWrite (n1 + n2);
        }

        engine.process (source.data(), wetL.data(), wetR.data(), n);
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
        // The reference runs all the time (silence until it has a filter, which it takes up inside process), so
        // switching to it is heard at once, tail included. A recording plays instead when there is no IR.
        referenceFir.process (source.data(), refOut.data(), n);
        if (! hasIr && hasRecording && (monitor == Monitor::reference || monitorRef.isSmoothing()))   // through its fade-out too
            for (int i = 0; i < n; ++i)
            {
                refOut[static_cast<std::size_t> (i)] = recording->samples[recording->position];
                recording->position = (recording->position + 1) % recording->samples.size();
            }

        const auto hostSource = audition == Audition::host;
        for (int i = 0; i < n; ++i)
        {
            const auto k = static_cast<std::size_t> (i);
            const auto g = outputGain.getNextValue(), w = wetGain.getNextValue(), d = dryGain.getNextValue();
            const auto mRef = monitorRef.getNextValue(), mMatch = monitorMatch.getNextValue(), mDry = monitorDry.getNextValue();
            // Read the dry samples before this sample's outputs overwrite them (a mono input feeds both outputs).
            const auto dryL = hostSource ? (numIn > 0 ? buffer.getSample (0, start + i) : 0.0f) : source[k];
            const auto dryR = hostSource ? (numIn > 1 ? buffer.getSample (1, start + i) : dryL) : source[k];
            const auto matchL = d * dryL + w * wetL[k], matchR = d * dryR + w * wetR[k];
            const auto outL = g * (mMatch * matchL + mRef * refOut[k] + mDry * dryL);
            const auto outR = g * (mMatch * matchR + mRef * refOut[k] + mDry * dryR);
            outPeakBlock = std::max (outPeakBlock, std::max (std::abs (outL), std::abs (outR)));
            if (numOut == 1)
                buffer.setSample (0, start + i, 0.5f * (outL + outR));
            else
            {
                buffer.setSample (0, start + i, outL);
                buffer.setSample (1, start + i, outR);
            }
        }
    }

    // Peak meters falling 20 dB per second.
    const auto fall = std::pow (10.0f, -1.0f * static_cast<float> (total) / static_cast<float> (std::max (1.0, hostRate.load())));
    inPeakHold = std::max (inPeakBlock, inPeakHold * fall);
    outPeakHold = std::max (outPeakBlock, outPeakHold * fall);
    inPeak.store (toDb (inPeakHold), std::memory_order_relaxed);
    outPeak.store (toDb (outPeakHold), std::memory_order_relaxed);
}

namespace
{
roommatch::conditioning::Kind kindOf (bool impulseResponse)
{
    return impulseResponse ? roommatch::conditioning::Kind::impulseResponse : roommatch::conditioning::Kind::recording;
}
} // namespace

void RoomMatchProcessor::matchFile (const juce::File& file)
{
    listening = false;           // a file replaces the live match; a live match still running is then dropped
    liveMatchPending = false;
    lastFile = file;
    question = {};
    status = "Matching " + file.getFileName() + (asImpulseResponse ? " as an impulse response" : " as reverberant speech")
             + juce::String::fromUTF8 ("\xe2\x80\xa6");
    ++version;
    matcher.matchFile (file, kindOf (asImpulseResponse));
}

bool RoomMatchProcessor::matchFileNow (const juce::File& file)
{
    listening = false;           // as matchFile: a file replaces the live match
    liveMatchPending = false;
    lastFile = file;
    question = {};
    const auto outcome = matcher.matchNow (file, kindOf (asImpulseResponse));
    matched (outcome);
    return outcome.match.has_value();
}

void RoomMatchProcessor::setMatchAsImpulseResponse (bool impulseResponse, bool matchAgain)
{
    if (listening && impulseResponse)
        return;   // Listen always matches as speech
    asImpulseResponse = impulseResponse;
    question = {};
    ++version;
    const auto loaded = current.path.isNotEmpty() && current.path == lastFile.getFullPathName()
                        && current.impulseResponse == impulseResponse;
    if (matchAgain && ! listening && lastFile.existsAsFile() && ! loaded)
        matchFile (lastFile);
}

void RoomMatchProcessor::loadExample (int index)
{
    const auto names = roommatch::plugin::exampleNames();
    if (index < 0 || index >= names.size())
        return;
    if (auto m = roommatch::plugin::loadExample (names[index]))
    {
        listening = false;
        liveMatchPending = false;
        status = {};
        question = {};
        lastFile = juce::File();
        setMatch (std::move (*m));
        ++version;
    }
}

void RoomMatchProcessor::matched (const roommatch::plugin::Matcher::Outcome& outcome)
{
    if (outcome.match && outcome.match->live && ! liveMatchPending)
        return;   // a live match overtaken by a file or an example
    if (liveMatchPending)
    {
        // A live match: keep listening whatever it says; an error (no speech yet) is only a status.
        liveMatchPending = false;
        status = outcome.match ? juce::String() : outcome.error;
        if (outcome.match)
            setMatch (*outcome.match);
        ++version;
        return;
    }
    status = outcome.error;
    question = {};
    using roommatch::conditioning::Kind;
    if (outcome.chosen && outcome.guess != Kind::silent && *outcome.chosen != outcome.guess)
    {
        offerImpulseResponse = outcome.guess == Kind::impulseResponse;
        question = offerImpulseResponse
                       ? "This looks like an impulse response (one peak, then only decay), not reverberant speech. "
                         "Match it as an impulse response instead?"
                       : "This sounds like reverberant speech (its level keeps climbing back as words start), "
                         "not an impulse response. Match it as speech instead?";
    }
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
        asImpulseResponse = current.impulseResponse;
        ++matchSerial;
    }
    publishRecording();
    updateEngine (true);
}

void RoomMatchProcessor::publishRecording()
{
    // Monitor Reference for a recording plays the recording, at the host's rate.
    auto clip = std::make_unique<Clip>();
    if (current.reference == nullptr && current.recording != nullptr)
        clip->samples = at (*current.recording, hostRate.load() > 0.0 ? hostRate.load() : 48000.0);
    recordingClip.publish (std::move (clip));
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

// --------------------------------------------------------------------------------------------- listening

void RoomMatchProcessor::setListening (bool on)
{
    if (on == listening.load())
        return;
    if (on)
    {
        // Start from silence: drop anything the FIFO still holds.
        int s1, n1, s2, n2;
        captureFifo.prepareToRead (captureFifo.getNumReady(), s1, n1, s2, n2);
        captureFifo.finishedRead (n1 + n2);
        captured.clear();
        captured.reserve (static_cast<std::size_t> (kListenMax * std::max (8000.0, hostRate.load())));
        capturedRate = hostRate.load() > 0.0 ? hostRate.load() : 48000.0;
        launchedAt = 0;
        status = "Listening: talk, or play a recording on this track";
        question = {};
        asImpulseResponse = false;       // Listen always matches as speech
        listening = true;
    }
    else
    {
        listening = false;
        asImpulseResponse = current.impulseResponse;
        timerCallback();                 // collect what is left
        if (static_cast<double> (captured.size()) >= 2.0 * capturedRate && captured.size() > launchedAt)
            launchListenMatch();         // the final match on everything heard
    }
    ++version;
}

double RoomMatchProcessor::listenSeconds() const noexcept
{
    return static_cast<double> (captured.size()) / capturedRate;
}

void RoomMatchProcessor::launchListenMatch()
{
    roommatch::conditioning::AudioFile audio;
    audio.sampleRate = juce::roundToInt (capturedRate);
    audio.channels.push_back (captured);
    launchedAt = captured.size();
    liveMatchPending = true;
    matcher.matchAudio (std::move (audio), "Live input (" + juce::String (juce::roundToInt (listenSeconds())) + " s)");
}

bool RoomMatchProcessor::listenMatchNow()
{
    liveMatchPending = true;     // so the drain below does not launch a match of its own on the matcher's thread
    timerCallback();
    roommatch::conditioning::AudioFile audio;
    audio.sampleRate = juce::roundToInt (capturedRate);
    audio.channels.push_back (captured);
    launchedAt = captured.size();
    const auto outcome = matcher.matchAudioNow (audio, "Live input");
    matched (outcome);
    return outcome.match.has_value();
}

void RoomMatchProcessor::timerCallback()
{
    recordingClip.collect();

    // Drain the capture FIFO (whether listening or not, so it never fills).
    const auto ready = captureFifo.getNumReady();
    if (ready > 0)
    {
        int s1, n1, s2, n2;
        captureFifo.prepareToRead (ready, s1, n1, s2, n2);
        const auto limit = static_cast<std::size_t> (kListenMax * capturedRate);
        const auto take = [&] (int start, int count) {
            const auto n = std::min (limit - std::min (captured.size(), limit), static_cast<std::size_t> (count));
            captured.insert (captured.end(), captureRing.begin() + start, captureRing.begin() + start + static_cast<long> (n));
        };
        take (s1, n1);
        take (s2, n2);
        captureFifo.finishedRead (n1 + n2);
    }
    if (! listening.load())
        return;

    const auto full = static_cast<double> (captured.size()) >= kListenMax * capturedRate;
    if (! matcher.busy() && ! liveMatchPending
        && static_cast<double> (captured.size() - launchedAt) >= kListenStep * capturedRate)
        launchListenMatch();
    if (full)
        setListening (false);
}

// --------------------------------------------------------------------------------------------- state

// Saved: the controls, the Fine-tune switch, and the match: an example by name, a matched file or live input as its
// knob sets (so a session recalls without the network; the graphs compare with the file again once it is dropped again).
void RoomMatchProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    auto s = state.copyState();
    if (current.path.isEmpty() && ! current.live)
        s.setProperty ("example", current.name, nullptr);
    else
    {
        nlohmann::json j { { "file", current.fileName.toStdString() }, { "path", current.path.toStdString() },
                           { "kind", current.impulseResponse ? "impulse_response" : "recording" },
                           { "live", current.live },
                           { "edge_hz", current.network.edgeHz },
                           { "network", roommatch::plugin::paramsToJson (current.network) } };
        if (current.fineTuned)
            j["fine_tuned"] = roommatch::plugin::paramsToJson (*current.fineTuned);
        s.setProperty ("match", juce::String::fromUTF8 (j.dump().c_str()), nullptr);
    }
    s.setProperty ("fineTune", fineTune.load(), nullptr);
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
        fineTune = static_cast<bool> (s.getProperty ("fineTune", true));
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
                restored.live = j.value ("live", false);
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
        asImpulseResponse = current.impulseResponse;
        ++matchSerial;
        ++version;
    }
    s.removeProperty ("example", nullptr);
    s.removeProperty ("match", nullptr);
    s.removeProperty ("fineTune", nullptr);
    state.replaceState (s);
    publishRecording();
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
