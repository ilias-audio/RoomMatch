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
/** Matches a dropped or opened file, off the message thread: decode, the impulse-response / recording guess (or the
    engineer's choice), the conditioning the network was trained on, the network, and for an impulse response the
    Fine-tune. A newer file replaces one still waiting; the result arrives on the message thread. */
class Matcher final : private juce::Thread, private juce::AsyncUpdater
{
public:
    struct Outcome
    {
        std::optional<Match> match;
        juce::String error;    // plain words, when there is no match
    };

    explicit Matcher (std::function<void (const Outcome&)> onDone);
    ~Matcher() override;

    /** `kind`: match the file as an impulse response or a recording, whatever the detector guesses. */
    void matchFile (const juce::File&, std::optional<conditioning::Kind> kind = std::nullopt);
    bool busy() const noexcept { return working.load(); }

    /** The same work on the calling thread (tests and the headless tool). */
    Outcome matchNow (const juce::File&, std::optional<conditioning::Kind> kind = std::nullopt);

    /** The file types it reads. */
    static bool canRead (const juce::File&);

    /** The first two channels and the first minute of a file, as decoded; `details` describes the file (rate,
        channels, length). Throws std::runtime_error with a plain-words reason. Any thread. */
    static conditioning::AudioFile decode (const juce::File&, juce::String& details, bool& truncated);

private:
    void run() override;
    void handleAsyncUpdate() override;
    Match work (const juce::File&, std::optional<conditioning::Kind>);
    estimator::Estimator& network();

    std::function<void (const Outcome&)> onDone;
    std::mutex lock;
    struct Job
    {
        juce::File file;
        std::optional<conditioning::Kind> kind;
    };
    std::optional<Job> pending;
    std::optional<Outcome> finished;
    std::atomic<bool> working { false };

    std::mutex networkLock;   // the estimator is built once, on whichever thread first needs it
    std::unique_ptr<estimator::Bundle> bundle;
    std::unique_ptr<estimator::Estimator> estimator;
};
} // namespace roommatch::plugin
