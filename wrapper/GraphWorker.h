#pragma once

#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <vector>

#include <juce_events/juce_events.h>

#include "ViewModel.hpp"
#include "engines/fdn_b/Params.hpp"

namespace roommatch::plugin
{
/** The graphs' measured layer: renders the reverb the controls describe and analyses it against the reference,
    off the message thread. Only the newest request is worked on; each result arrives on the message thread. */
class GraphWorker final : private juce::Thread, private juce::AsyncUpdater
{
public:
    struct Result
    {
        ui::ViewModel graphs;           // only the analysis fields are filled
        double milliseconds = 0.0;      // render + analysis
        int serial = 0;
    };

    explicit GraphWorker (std::function<void (const Result&)> onResult);
    ~GraphWorker() override;

    void request (const fdnb::Params&, std::shared_ptr<const std::vector<double>> reference, int serial);

    /** The same work on the calling thread. */
    static Result compute (const fdnb::Params&, const std::vector<double>& reference, int serial);

private:
    struct Request
    {
        fdnb::Params params;
        std::shared_ptr<const std::vector<double>> reference;
        int serial = 0;
    };

    void run() override;
    void handleAsyncUpdate() override;

    std::function<void (const Result&)> onResult;
    std::mutex lock;
    std::optional<Request> pending;
    std::optional<Result> finished;
};
} // namespace roommatch::plugin
