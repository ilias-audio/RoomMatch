#pragma once

#include <atomic>
#include <vector>

#include "dsp/Convolver.hpp"

namespace roommatch::audition
{
/** The impulse response the reverb was matched to, as a real-time convolution: what the Monitor's Reference plays.
    Its taps are at 48 kHz and run at the host's rate, as the reverb's do, so an A/B compares the two at the same
    speed. Zero latency (dsp::Convolver).

    Threads: setResponse and collect on one non-audio thread at a time; prepare while process does not run; process
    and reset on the audio thread. Filters pass from setResponse to the audio thread and back to collect, which
    frees them; the audio thread never frees one. */
class ReferenceRoom
{
public:
    static constexpr int kMaxTaps = 15 * 48000;   // conditioning::prepareIr keeps up to 15 s
    /** A uniformly partitioned convolution costs about taps / block complex multiply-adds per sample, so 512-sample
        partitions cost a quarter of the engine's 128; the first 512 taps run in direct form, without latency. */
    static constexpr int kBlock = 512;

    ReferenceRoom() = default;
    ~ReferenceRoom();
    ReferenceRoom (const ReferenceRoom&) = delete;
    ReferenceRoom& operator= (const ReferenceRoom&) = delete;

    /** Allocates the convolution for kMaxTaps and clears it; the response set last plays again. Not while process
        runs. */
    void prepare();

    /** Designs the filter for `response` (48 kHz, cut at kMaxTaps; a few ms for 15 s) and hands it to the audio
        thread, which cross-fades to it over one block. Empty: silence. Allocates. */
    void setResponse (const std::vector<float>& response);

    /** Frees filters the audio thread has finished with; call it now and then (the plugin's timer does). */
    void collect() noexcept;

    /** Audio thread: clears the input history, after a pause in calling process, so no stale tail plays. */
    void reset() noexcept;

    /** Audio thread: `in` through the response into `out` (which may be `in`). Any n. */
    void process (const float* in, float* out, int n) noexcept;

private:
    dsp::Convolver convolver;
    std::atomic<const dsp::ConvolverFilter*> pending { nullptr }, retired { nullptr };
    const dsp::ConvolverFilter* current = nullptr;    // audio thread
    const dsp::ConvolverFilter* previous = nullptr;   // audio thread: the filter fading out, until the convolver is idle
};
} // namespace roommatch::audition
