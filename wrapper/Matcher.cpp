#include "Matcher.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

#include "conditioning/Detect.hpp"
#include "conditioning/ImpulseResponse.hpp"
#include "conditioning/Input.hpp"
#include "conditioning/SpeechWindows.hpp"
#include "engines/fdn_b/FineTune.hpp"
#include "estimator/Bundle.hpp"
#include "estimator/Estimator.hpp"
#include "estimator/OrtRuntime.hpp"

namespace roommatch::plugin
{
namespace
{
constexpr double kMaxSeconds = 60.0;   // longer files: the first minute

/** The bundle's Contents folder (macOS: .../Contents/MacOS/<binary>), where the build puts ONNX Runtime and the model. */
juce::File contents()
{
    return juce::File::getSpecialLocation (juce::File::currentExecutableFile).getParentDirectory().getParentDirectory();
}

/** First the copy inside the plug-in, then the build machine's (a development build run from the build folder). */
juce::File firstExisting (std::initializer_list<juce::File> candidates)
{
    for (const auto& f : candidates)
        if (f.exists())
            return f;
    return {};
}

juce::File ortLibrary()
{
    const juce::String name (RM_ORT_FILENAME);
    const auto exe = juce::File::getSpecialLocation (juce::File::currentExecutableFile);
    return firstExisting ({ contents().getChildFile ("Frameworks").getChildFile (name), exe.getSiblingFile (name),
                            juce::File (RM_ORT_LIBRARY) });
}

/** macOS bundles and the VST3 on Windows and Linux: Contents/Resources/models. The Standalone on Windows and Linux:
    models/ beside the program. */
juce::File modelBundle()
{
    const juce::String id (RM_MODEL_ID);
    const auto exe = juce::File::getSpecialLocation (juce::File::currentExecutableFile);
    return firstExisting ({ contents().getChildFile ("Resources").getChildFile ("models").getChildFile (id),
                            exe.getSiblingFile ("models").getChildFile (id),
                            juce::File (RM_MODELS_DIR).getChildFile (id) });
}

std::runtime_error problem (const juce::String& text) { return std::runtime_error (text.toStdString()); }
} // namespace

Matcher::Matcher (std::function<void (const Outcome&)> callback)
    : juce::Thread ("Match"), onDone (std::move (callback))
{
    startThread (juce::Thread::Priority::normal);
}

Matcher::~Matcher()
{
    cancelPendingUpdate();
    signalThreadShouldExit();
    notify();
    stopThread (10000);
}

bool Matcher::canRead (const juce::File& f)
{
    return f.hasFileExtension ("wav;wave;aif;aiff;flac;ogg;mp3");
}

void Matcher::matchFile (const juce::File& file, std::optional<conditioning::Kind> kind)
{
    {
        const std::scoped_lock hold (lock);
        pending = Job { file, {}, {}, kind, ++requests };
    }
    working = true;
    notify();
}

void Matcher::matchAudio (conditioning::AudioFile audio, juce::String name)
{
    {
        const std::scoped_lock hold (lock);
        pending = Job { std::nullopt, std::move (audio), std::move (name), conditioning::Kind::recording, ++requests };
    }
    working = true;
    notify();
}

Matcher::Outcome Matcher::matchAudioNow (const conditioning::AudioFile& audio, const juce::String& name)
{
    try
    {
        Match m;
        m.name = name;
        m.fileName = name;
        m.live = true;
        auto guess = conditioning::Kind::recording;
        Outcome o;
        o.chosen = conditioning::Kind::recording;
        o.match = workAudio (audio, std::move (m), conditioning::Kind::recording, false, guess);
        o.guess = guess;
        return o;
    }
    catch (const std::exception& e)
    {
        Outcome o;
        o.error = juce::String::fromUTF8 (e.what());
        o.chosen = o.guess = conditioning::Kind::recording;
        return o;
    }
}

Matcher::Outcome Matcher::matchNow (const juce::File& file, std::optional<conditioning::Kind> kind)
{
    Outcome o;
    o.chosen = kind;
    o.file = file;
    try
    {
        o.match = work (file, kind, o.guess);
    }
    catch (const std::exception& e)
    {
        o.error = juce::String::fromUTF8 (e.what());
    }
    return o;
}

void Matcher::run()
{
    while (! threadShouldExit())
    {
        std::optional<Job> job;
        {
            const std::scoped_lock hold (lock);
            job.swap (pending);
        }
        if (! job)
        {
            working = false;
            wait (-1);
            continue;
        }
        auto outcome = job->file ? matchNow (*job->file, job->kind) : matchAudioNow (job->audio, job->name);
        if (job->serial != requests.load())
            continue;   // overtaken by a newer request while it ran: that one is waiting
        {
            const std::scoped_lock hold (lock);
            finished = std::move (outcome);
        }
        triggerAsyncUpdate();
    }
}

void Matcher::handleAsyncUpdate()
{
    std::optional<Outcome> outcome;
    {
        const std::scoped_lock hold (lock);
        outcome.swap (finished);
    }
    if (outcome && onDone != nullptr)
        onDone (*outcome);
}

estimator::Estimator& Matcher::network()
{
    const std::scoped_lock hold (networkLock);
    if (estimator == nullptr)
    {
        const auto ort = ortLibrary();
        if (ort == juce::File())
            throw problem ("The network is unavailable: ONNX Runtime is missing from the plug-in.");
        auto& runtime = estimator::OrtRuntime::instance();
        if (! runtime.load (ort.getFullPathName().toStdString()))
            throw problem ("The network is unavailable: " + juce::String::fromUTF8 (runtime.error().c_str()));
        const auto dir = modelBundle();
        if (dir == juce::File())
            throw problem ("The network is unavailable: its model folder is missing from the plug-in.");
        bundle = std::make_unique<estimator::Bundle> (estimator::Bundle::load (dir.getFullPathName().toStdString()));
        estimator = std::make_unique<estimator::Estimator> (*bundle);
    }
    return *estimator;
}

Match Matcher::work (const juce::File& file, std::optional<conditioning::Kind> chosen, conditioning::Kind& guess)
{
    // Decode: the first two channels, the first minute.
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    const std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
    if (reader == nullptr)
        throw problem (file.getFileName() + " could not be read: use WAV, AIFF, FLAC, Ogg or MP3.");
    if (reader->sampleRate < 8000.0 || reader->lengthInSamples <= 0)
        throw problem (file.getFileName() + " has no usable audio.");
    const auto length = static_cast<int> (std::min<juce::int64> (reader->lengthInSamples,
                                                                 static_cast<juce::int64> (kMaxSeconds * reader->sampleRate)));
    const auto channels = static_cast<int> (std::min (2u, reader->numChannels));
    juce::AudioBuffer<float> buffer (channels, length);
    reader->read (&buffer, 0, length, 0, true, channels > 1);
    conditioning::AudioFile audio;
    audio.sampleRate = juce::roundToInt (reader->sampleRate);
    for (int ch = 0; ch < channels; ++ch)
        audio.channels.emplace_back (buffer.getReadPointer (ch), buffer.getReadPointer (ch) + length);

    Match m;
    m.name = file.getFileNameWithoutExtension();
    m.fileName = file.getFileName();
    m.path = file.getFullPathName();
    return workAudio (audio, std::move (m), chosen, reader->lengthInSamples > length, guess);
}

Match Matcher::workAudio (const conditioning::AudioFile& audio, Match m, std::optional<conditioning::Kind> chosen,
                          bool trimmed, conditioning::Kind& guess)
{
    if (trimmed)
        m.notices.add ("Only the first minute of the file was used.");
    const auto x = conditioning::monoAt48k (audio, conditioning::Channel::left);
    // Live audio is always a recording, and is not guessed at; a file is guessed at even when its kind is chosen.
    guess = m.live ? conditioning::Kind::recording : conditioning::detect (x).kind;
    if (guess == conditioning::Kind::silent)
        throw problem (m.fileName + " is silent.");
    const auto kind = chosen.value_or (guess);
    auto& net = network();

    if (kind == conditioning::Kind::impulseResponse)
    {
        // The network hears the onset-cropped 4 s; the Fine-tune corrects its decay and colour against the same 4 s.
        const auto ir = conditioning::prepareIr (audio, conditioning::Channel::left);
        const auto estimate = net.run ({ ir.window.begin(), ir.window.end() }, estimator::Mode::impulseResponse);
        m.network = estimate.params;
        m.network.edgeHz = ir.edgeHz;
        m.networkMs = estimate.milliseconds;

        auto target = ir.window;
        auto energy = 0.0;
        for (const auto v : target)
            energy += v * v;
        for (auto& v : target)
            v /= std::sqrt (energy);

        const auto start = juce::Time::getMillisecondCounterHiRes();
        fdnb::FineTuneBounds bounds;
        bounds.outLogMin = -3.0 + std::log (bundle->calibrationGain);   // the manifest's bounds are in training units
        bounds.outLogMax = 3.0 + std::log (bundle->calibrationGain);
        const auto measured = fdnb::measureTarget (target, bundle->isoScale);
        m.fineTuned = fdnb::fineTune (m.network, target, measured, bounds, {}).knobs;
        m.fineTuneMs = juce::Time::getMillisecondCounterHiRes() - start;

        for (const auto t : measured.t30)
            if (std::isfinite (t) && t > bounds.rt60Max)
            {
                m.notices.add ("This room rings longer than the reverb can (about 4 s): the match decays sooner.");
                break;
            }
        m.cardEnvelopeDb = envelopeDb (ir.reference);
        m.cardSeconds = static_cast<float> (static_cast<double> (ir.reference.size()) / fdnb::kFs);
        m.reference = std::make_shared<const std::vector<double>> (std::move (target));
        return m;
    }

    // A recording: the network listens to up to eight 4 s windows of speech.
    const auto windows = conditioning::pickSpeechWindows (x);
    if (windows.starts.empty())
        throw problem (m.live ? juce::String ("No speech heard yet: keep talking.")
                              : "No speech was found in " + m.fileName + ".");
    const auto estimate = net.run (conditioning::windowAudio (x, windows), estimator::Mode::recording);
    m.impulseResponse = false;
    m.network = estimate.params;
    m.networkMs = estimate.milliseconds;
    m.cardEnvelopeDb = envelopeDb (x);
    m.cardSeconds = static_cast<float> (static_cast<double> (x.size()) / fdnb::kFs);
    {
        // What Monitor Reference plays for a recording: the recording itself, peak at -6 dBFS.
        double peak = 1e-9;
        for (const auto v : x)
            peak = std::max (peak, std::abs (v));
        auto heard = std::make_shared<std::vector<float>> (x.size());
        for (std::size_t i = 0; i < x.size(); ++i)
            (*heard)[i] = static_cast<float> (0.5 * x[i] / peak);
        m.recording = std::move (heard);
    }
    for (const auto s : windows.starts)
        m.cardWindowsSec.push_back (static_cast<float> (static_cast<double> (s) / fdnb::kFs));
    if (windows.shortOfSpeech())
        m.notices.add ("Only " + juce::String (windows.activeSeconds, 1)
                       + " s of speech: the match will be rough. Three seconds or more works best.");
    if (! m.live)
        m.notices.add ("The network was trained on speech: music or singing may match poorly.");
    return m;
}
} // namespace roommatch::plugin
