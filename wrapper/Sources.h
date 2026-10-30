#pragma once

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>

#include <juce_events/juce_events.h>

#include "audition/Clip.hpp"

namespace roommatch::plugin
{
/** The sounds built into the plugin to listen with: made in code (core/audition), so they need no file. */
juce::StringArray builtInSources();
/** nullptr for a name that is not built in. */
std::unique_ptr<const audition::Clip> builtInSource (const juce::String& name);

/** Decodes a file to listen with, off the message thread: its first two channels and its first minute, at 48 kHz,
    with 10 ms fades at the ends so it loops without a click. A newer file replaces one still waiting; the clip
    arrives on the message thread. */
class SourceLoader final : private juce::Thread, private juce::AsyncUpdater
{
public:
    struct Outcome
    {
        juce::File file;
        std::unique_ptr<const audition::Clip> clip;   // none on failure
        juce::String error;                          // plain words, when there is no clip
    };

    explicit SourceLoader (std::function<void (Outcome)> onDone);
    ~SourceLoader() override;

    void load (const juce::File&);
    bool busy() const noexcept { return working.load(); }

    /** The same work on the calling thread (the headless tool). */
    static Outcome loadNow (const juce::File&);

private:
    void run() override;
    void handleAsyncUpdate() override;

    std::function<void (Outcome)> onDone;
    std::mutex lock;
    std::optional<juce::File> pending;
    std::optional<Outcome> finished;
    std::atomic<bool> working { false };
};
} // namespace roommatch::plugin
