#pragma once

#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <vector>

#include <juce_events/juce_events.h>

#include "GraphData.hpp"
#include "ViewModel.hpp"
#include "engines/fdn_b/Params.hpp"

namespace roommatch::plugin
{
/** The graphs' measured layer: renders the reverb the controls describe and analyses it (core/analysis, the port of
    the research code's ISO analysis) against the reference, off the message thread. The reference is analysed once
    per match. Only the newest request is worked on; each result arrives on the message thread. */
class GraphWorker final : private juce::Thread, private juce::AsyncUpdater
{
public:
    struct Result
    {
        ui::ViewModel graphs;           // only the analysis fields are filled
        double milliseconds = 0.0;      // render + analysis (the reference's too when it was new)
        int serial = 0;
    };

    explicit GraphWorker (std::function<void (const Result&)> onResult);
    ~GraphWorker() override;

    /** `reference` may be null (a voice recording): the graphs then show the reverb alone. */
    void request (const fdnb::Params&, std::shared_ptr<const std::vector<double>> reference, int serial);

    /** The same work on the calling thread, the reference included. */
    static Result compute (const fdnb::Params&, std::shared_ptr<const std::vector<double>> reference, int serial);

    /** The model bundle's calibration.iso_scale (roomnet-2026-10): the ISO analysis reads unit-energy responses at
        the training energy. It comes from the manifest once the estimator is wired in. */
    static constexpr double kIsoScale = 0.1302089397098409;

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

    // Worker thread.
    std::shared_ptr<const std::vector<double>> analysedReference;
    std::shared_ptr<const ui::ReferenceAnalysis> referenceAnalysis;
};
} // namespace roommatch::plugin
