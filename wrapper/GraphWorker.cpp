#include "GraphWorker.h"

#include "engines/fdn_b/Render.hpp"

namespace roommatch::plugin
{
namespace
{
/** The reverb as the plugin plays it (delays rounded, shelf guard on), as long as the reference (4 s without one). */
std::vector<double> render (const fdnb::Params& params, const std::vector<double>* reference)
{
    const auto n = reference != nullptr ? static_cast<int> (reference->size()) : fdnb::kIrLength;
    return fdnb::renderImpulse (params, {}, n, false);
}
} // namespace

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

GraphWorker::Result GraphWorker::compute (const fdnb::Params& params, std::shared_ptr<const std::vector<double>> reference,
                                          int serial)
{
    const auto start = juce::Time::getMillisecondCounterHiRes();
    Result r;
    r.serial = serial;
    const auto analysed = reference != nullptr ? ui::analyseReference (*reference, kIsoScale) : nullptr;
    ui::fillGraphs (r.graphs, analysed.get(), render (params, reference.get()), kIsoScale);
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
        const auto start = juce::Time::getMillisecondCounterHiRes();
        if (job->reference != analysedReference)
        {
            referenceAnalysis = job->reference != nullptr ? ui::analyseReference (*job->reference, kIsoScale) : nullptr;
            analysedReference = job->reference;
        }
        Result result;
        result.serial = job->serial;
        ui::fillGraphs (result.graphs, referenceAnalysis.get(), render (job->params, job->reference.get()), kIsoScale);
        result.milliseconds = juce::Time::getMillisecondCounterHiRes() - start;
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
