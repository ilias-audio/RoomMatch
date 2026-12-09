#pragma once

#include <atomic>
#include <memory>

namespace roommatch::plugin
{
/** Hands heap objects from a non-audio thread to the audio thread without locks: publish() on one non-audio thread,
    acquire() on the audio thread, which never allocates or frees. The object the audio thread stops using is parked
    in a slot and freed by the next publish() or collect(). */
template <typename T>
class Handover
{
public:
    Handover() = default;
    ~Handover()
    {
        delete pending.exchange (nullptr);
        delete retired.exchange (nullptr);
        delete current;
    }
    Handover (const Handover&) = delete;
    Handover& operator= (const Handover&) = delete;

    /** Non-audio thread: `next` replaces the current object at the audio thread's next acquire(). */
    void publish (std::unique_ptr<T> next)
    {
        delete pending.exchange (next.release(), std::memory_order_acq_rel);   // one the audio thread never took
        collect();
    }

    /** Non-audio thread: frees the object the audio thread has finished with. */
    void collect() { delete retired.exchange (nullptr, std::memory_order_acq_rel); }

    /** Audio thread: the newest object (null before the first publish). */
    T* acquire() noexcept
    {
        // Only this thread stores a non-null pointer in `retired`, so checking that it is empty before storing is safe.
        if (pending.load (std::memory_order_relaxed) != nullptr && retired.load (std::memory_order_acquire) == nullptr)
            if (auto* next = pending.exchange (nullptr, std::memory_order_acq_rel))
            {
                retired.store (current, std::memory_order_release);
                current = next;
            }
        return current;
    }

private:
    std::atomic<T*> pending { nullptr }, retired { nullptr };
    T* current = nullptr;   // audio thread
};
} // namespace roommatch::plugin
