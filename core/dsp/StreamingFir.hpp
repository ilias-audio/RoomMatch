#pragma once

#include <atomic>
#include <vector>

#include "dsp/Convolver.hpp"

namespace roommatch::dsp
{
/** A mono FIR on a stream whose taps can be replaced while it runs: the plugin's Reference monitor (the input
    convolved with the measured impulse response). The taps are prepared off the audio thread and handed over through
    atomics, and the convolver cross-fades the old and new filters over one block, keeping the input history.

    Threads: prepare and setTaps on one non-audio thread (never while process runs for prepare); process and
    hasFilter on the audio thread, which never allocates, frees or locks. */
class StreamingFir
{
public:
    static constexpr int kBlock = 128;

    StreamingFir() = default;
    ~StreamingFir();
    StreamingFir (const StreamingFir&) = delete;
    StreamingFir& operator= (const StreamingFir&) = delete;

    /** Allocates for filters of up to `maxTaps` taps and clears the history; the last taps given are kept. */
    void prepare (int maxTaps);

    /** The filter from the next block on: `taps` (cut to prepare's maxTaps), or silence for an empty vector. */
    void setTaps (const std::vector<double>& taps);

    /** True once a non-empty filter is in use (audio thread). */
    bool hasFilter() const noexcept { return active; }

    void process (const float* in, float* out, int n) noexcept;

private:
    struct Slot
    {
        ConvolverFilter filter;
        bool silent;
    };

    void collect();

    Convolver convolver;
    int maxTaps = 0;
    std::atomic<Slot*> pending { nullptr }, retired { nullptr };
    Slot* current = nullptr;    // audio thread
    Slot* previous = nullptr;   // audio thread: fading out
    bool active = false;
    bool prepared = false;
    std::vector<double> lastTaps;   // non-audio thread: re-sent after prepare
};
} // namespace roommatch::dsp
