#include "dsp/StreamingFir.hpp"

#include <algorithm>

namespace roommatch::dsp
{
StreamingFir::~StreamingFir()
{
    delete pending.exchange (nullptr);
    delete retired.exchange (nullptr);
    delete current;
    delete previous;
}

void StreamingFir::prepare (int taps)
{
    maxTaps = std::max (kBlock, taps);
    convolver.prepare (maxTaps, kBlock);
    delete pending.exchange (nullptr);
    delete retired.exchange (nullptr);
    delete current;
    delete previous;
    current = previous = nullptr;
    active = false;
    prepared = true;
    setTaps (lastTaps);
}

void StreamingFir::setTaps (const std::vector<double>& taps)
{
    lastTaps = taps;
    if (! prepared)
        return;
    std::vector<double> cut (taps.begin(), taps.begin() + std::min<long> (static_cast<long> (taps.size()), maxTaps));
    const auto silent = cut.empty();
    if (silent)
        cut.assign (1, 0.0);
    auto* slot = new Slot { ConvolverFilter (cut, kBlock), silent };
    delete pending.exchange (slot, std::memory_order_acq_rel);   // a filter the audio thread never took
    delete retired.exchange (nullptr, std::memory_order_acq_rel);
}

void StreamingFir::process (const float* in, float* out, int n) noexcept
{
    if (! prepared || maxTaps == 0)
    {
        std::fill_n (out, n, 0.0f);
        return;
    }
    // A new filter is taken only when the last swap has finished fading and its filter was collected.
    if (previous == nullptr && retired.load (std::memory_order_acquire) == nullptr)
        if (auto* next = pending.exchange (nullptr, std::memory_order_acq_rel))
        {
            if (convolver.setFilter (&next->filter))
            {
                previous = current;
                current = next;
                active = ! next->silent;
            }
            else
                retired.store (next, std::memory_order_release);   // cannot happen: the taps were cut to maxTaps
        }
    convolver.process (in, out, n);
    if (previous != nullptr && convolver.idle() && retired.load (std::memory_order_acquire) == nullptr)
    {
        retired.store (previous, std::memory_order_release);
        previous = nullptr;
    }
}
} // namespace roommatch::dsp
