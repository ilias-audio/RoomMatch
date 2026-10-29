#pragma once

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_events/juce_events.h>

#include "Match.h"

namespace roommatch::estimator
{
class Estimator;
struct Bundle;
} // namespace roommatch::estimator

namespace roommatch::plugin
{
/** Matches a dropped or opened file, off the message thread: decode, the impulse-response / recording guess, the
    conditioning the network was trained on, the network, and for an impulse response the Fine-tune. A newer file
    replaces one still waiting; the result arrives on the message thread. */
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

    void matchFile (const juce::File&);
    bool busy() const noexcept { return working.load(); }

    /** The same work on the calling thread (tests and the headless tool). */
    Outcome matchNow (const juce::File&);

    /** The file types it reads. */
    static bool canRead (const juce::File&);

private:
    void run() override;
    void handleAsyncUpdate() override;
    Match work (const juce::File&);
    estimator::Estimator& network();

    std::function<void (const Outcome&)> onDone;
    std::mutex lock;
    std::optional<juce::File> pending;
    std::optional<Outcome> finished;
    std::atomic<bool> working { false };

    std::mutex networkLock;   // the estimator is built once, on whichever thread first needs it
    std::unique_ptr<estimator::Bundle> bundle;
    std::unique_ptr<estimator::Estimator> estimator;
};
} // namespace roommatch::plugin
