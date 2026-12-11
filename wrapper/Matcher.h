#pragma once

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_events/juce_events.h>

#include "Match.h"
#include "conditioning/Detect.hpp"
#include "conditioning/Input.hpp"

namespace roommatch::estimator
{
class Estimator;
struct Bundle;
} // namespace roommatch::estimator

namespace roommatch::plugin
{
/** Matches a dropped or opened file, off the message thread: decode, the impulse-response / recording guess, the
    conditioning the network was trained on, the network, and for an impulse response the Fine-tune. The caller may
    choose the kind (the card's Match as switch); the guess is then still made and reported, so a file that looks like
    the other kind can be offered again as that. A newer request replaces one still waiting, and the result of one
    overtaken while it ran is dropped; the result arrives on the message thread. */
class Matcher final : private juce::Thread, private juce::AsyncUpdater
{
public:
    struct Outcome
    {
        std::optional<Match> match;
        juce::String error;                                  // plain words, when there is no match
        std::optional<conditioning::Kind> chosen;            // the kind asked for (none: the guess decided)
        conditioning::Kind guess = conditioning::Kind::silent;   // what the detector made of the file
        juce::File file;                                     // the file matched (none for live audio)
    };

    explicit Matcher (std::function<void (const Outcome&)> onDone);
    ~Matcher() override;

    /** `kind`: match the file as an impulse response or a recording, whatever the detector guesses. */
    void matchFile (const juce::File&, std::optional<conditioning::Kind> kind = std::nullopt);
    /** Matches captured audio as a recording (Listen): `audio` at any rate, `name` for the card. */
    void matchAudio (conditioning::AudioFile audio, juce::String name);
    bool busy() const noexcept { return working.load(); }

    /** The same work on the calling thread (tests and the headless tool). */
    Outcome matchNow (const juce::File&, std::optional<conditioning::Kind> kind = std::nullopt);
    Outcome matchAudioNow (const conditioning::AudioFile&, const juce::String& name);

    /** The file types it reads. */
    static bool canRead (const juce::File&);

private:
    struct Job
    {
        std::optional<juce::File> file;
        conditioning::AudioFile audio;   // when there is no file
        juce::String name;
        std::optional<conditioning::Kind> kind;
        int serial = 0;
    };

    void run() override;
    void handleAsyncUpdate() override;
    Match work (const juce::File&, std::optional<conditioning::Kind>, conditioning::Kind& guess);
    Match workAudio (const conditioning::AudioFile&, Match m, std::optional<conditioning::Kind> chosen, bool trimmed,
                     conditioning::Kind& guess);
    estimator::Estimator& network();

    std::function<void (const Outcome&)> onDone;
    std::mutex lock;
    std::optional<Job> pending;
    std::optional<Outcome> finished;
    std::atomic<bool> working { false };
    std::atomic<int> requests { 0 };   // the newest request's number

    std::mutex networkLock;   // the estimator is built once, on whichever thread first needs it
    std::unique_ptr<estimator::Bundle> bundle;
    std::unique_ptr<estimator::Estimator> estimator;
};
} // namespace roommatch::plugin
