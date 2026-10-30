#include "Sources.h"

#include "Matcher.h"
#include "conditioning/Resample.hpp"

namespace roommatch::plugin
{
juce::StringArray builtInSources()
{
    return { "Drums", "Clicks" };
}

std::unique_ptr<const audition::Clip> builtInSource (const juce::String& name)
{
    if (name == "Drums")
        return std::make_unique<const audition::Clip> (audition::drumLoop());
    if (name == "Clicks")
        return std::make_unique<const audition::Clip> (audition::clicks());
    return nullptr;
}

SourceLoader::SourceLoader (std::function<void (Outcome)> callback)
    : juce::Thread ("Source"), onDone (std::move (callback))
{
    startThread (juce::Thread::Priority::low);
}

SourceLoader::~SourceLoader()
{
    cancelPendingUpdate();
    signalThreadShouldExit();
    notify();
    stopThread (10000);
}

void SourceLoader::load (const juce::File& file)
{
    {
        const std::scoped_lock hold (lock);
        pending = file;
    }
    working = true;
    notify();
}

SourceLoader::Outcome SourceLoader::loadNow (const juce::File& file)
{
    Outcome outcome { file, nullptr, {} };
    try
    {
        juce::String details;
        bool truncated = false;
        const auto audio = Matcher::decode (file, details, truncated);
        auto clip = std::make_unique<audition::Clip>();
        for (const auto& channel : audio.channels)
        {
            const auto x = conditioning::resampleTo48k ({ channel.begin(), channel.end() }, audio.sampleRate);
            clip->channels.emplace_back (x.begin(), x.end());
        }
        audition::fadeEnds (*clip);
        outcome.clip = std::move (clip);
    }
    catch (const std::exception& e)
    {
        outcome.error = juce::String::fromUTF8 (e.what());
    }
    return outcome;
}

void SourceLoader::run()
{
    while (! threadShouldExit())
    {
        std::optional<juce::File> job;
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
        auto outcome = loadNow (*job);
        {
            const std::scoped_lock hold (lock);
            finished = std::move (outcome);
        }
        triggerAsyncUpdate();
    }
}

void SourceLoader::handleAsyncUpdate()
{
    std::optional<Outcome> outcome;
    {
        const std::scoped_lock hold (lock);
        outcome.swap (finished);
    }
    if (outcome && onDone != nullptr)
        onDone (std::move (*outcome));
}
} // namespace roommatch::plugin
