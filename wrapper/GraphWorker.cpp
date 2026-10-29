#include "GraphWorker.h"

#include "QuickAnalysis.hpp"
#include "engines/fdn_b/Render.hpp"

namespace roommatch::plugin
{
GraphWorker::GraphWorker (std::function<void (const Result&)> callback)
    : juce::Thread ("Graphs"), onResult (std::move (callback))
{
    startThread (juce::Thread::Priority::low);
}

GraphWorker::~GraphWorker()
{
    cancelPendingUpdate();
    signalThreadShouldExit();
    notify();
    stopThread (4000);
}

void GraphWorker::request (const fdnb::Params& params, std::shared_ptr<const std::vector<double>> reference, int serial)
{
    {
        const std::scoped_lock hold (lock);
        pending = Request { params, std::move (reference), serial };
    }
    notify();
}

GraphWorker::Result GraphWorker::compute (const fdnb::Params& params, const std::vector<double>& reference, int serial)
{
    const auto start = juce::Time::getMillisecondCounterHiRes();
    // The reverb as the plugin plays it (delays rounded, shelf guard on), as long as the reference: the stand-in
    // analysis compares equal lengths.
    const auto ir = fdnb::renderImpulse (params, {}, static_cast<int> (reference.size()), false);
    Result r;
    r.serial = serial;
    ui::quick::analyse (reference, ir, r.graphs);
    r.milliseconds = juce::Time::getMillisecondCounterHiRes() - start;
    return r;
}

void GraphWorker::run()
{
    while (! threadShouldExit())
    {
        std::optional<Request> job;
        {
            const std::scoped_lock hold (lock);
            job.swap (pending);
        }
        if (! job)
        {
            wait (-1);
            continue;
        }
        auto result = compute (job->params, *job->reference, job->serial);
        {
            const std::scoped_lock hold (lock);
            finished = std::move (result);
        }
        triggerAsyncUpdate();
    }
}

void GraphWorker::handleAsyncUpdate()
{
    std::optional<Result> result;
    {
        const std::scoped_lock hold (lock);
        result.swap (finished);
    }
    if (result && onResult != nullptr)
        onResult (*result);
}
} // namespace roommatch::plugin
