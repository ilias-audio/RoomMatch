#include "audition/ReferenceRoom.hpp"

#include <algorithm>
#include <memory>

namespace roommatch::audition
{
ReferenceRoom::~ReferenceRoom()
{
    delete pending.exchange (nullptr);
    delete retired.exchange (nullptr);
    delete current;
    delete previous;
}

void ReferenceRoom::prepare()
{
    convolver.prepare (kMaxTaps, kBlock);   // no filter set: the last one is set again below
    delete previous;
    previous = nullptr;
    if (current != nullptr)
        convolver.setFilter (current);
}

void ReferenceRoom::setResponse (const std::vector<float>& response)
{
    // A single zero tap stands for no response: the hand-over keeps nullptr for "nothing new".
    std::vector<double> taps (std::clamp<std::size_t> (response.size(), 1, kMaxTaps), 0.0);
    std::copy_n (response.begin(), std::min (response.size(), taps.size()), taps.begin());
    auto filter = std::make_unique<const dsp::ConvolverFilter> (taps, kBlock);
    delete pending.exchange (filter.release(), std::memory_order_acq_rel);   // one the audio thread never took
    collect();
}

void ReferenceRoom::collect() noexcept
{
    delete retired.exchange (nullptr, std::memory_order_acq_rel);
}

void ReferenceRoom::reset() noexcept
{
    convolver.reset();   // drops its filters too
    if (current != nullptr)
        convolver.setFilter (current);
}

void ReferenceRoom::process (const float* in, float* out, int n) noexcept
{
    // The convolver cross-fades for one block, so the old filter is in use until it is idle.
    if (previous != nullptr && convolver.idle() && retired.load (std::memory_order_acquire) == nullptr)
    {
        retired.store (previous, std::memory_order_release);
        previous = nullptr;
    }
    if (previous == nullptr && pending.load (std::memory_order_relaxed) != nullptr)
        if (const auto* next = pending.exchange (nullptr, std::memory_order_acq_rel))
        {
            convolver.setFilter (next);   // never too long: setResponse cuts at kMaxTaps
            previous = current;
            current = next;
        }
    convolver.process (in, out, n);
}
} // namespace roommatch::audition
