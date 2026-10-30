#include "audition/Player.hpp"

#include <algorithm>
#include <cmath>

namespace roommatch::audition
{
Player::~Player()
{
    delete pending.exchange (nullptr);
    delete retired.exchange (nullptr);
    delete current;
}

void Player::prepare (double hostRate) noexcept
{
    ratio = kFs / hostRate;
    fadeLength = std::max (1, static_cast<int> (std::lround (0.01 * hostRate)));
    fade = std::min (fade, fadeLength);
}

void Player::setClip (std::unique_ptr<const Clip> clip)
{
    if (clip == nullptr)
        clip = std::make_unique<const Clip>();
    delete pending.exchange (clip.release(), std::memory_order_acq_rel);   // one the audio thread never took
    collect();
}

void Player::play (bool loopIt) noexcept
{
    command.store (loopIt ? playLoop : playOnce, std::memory_order_release);
    active.store (true, std::memory_order_relaxed);   // at once, for the interface, even before the next callback
}

void Player::stop() noexcept
{
    command.store (halt, std::memory_order_release);
}

void Player::collect() noexcept
{
    delete retired.exchange (nullptr, std::memory_order_acq_rel);
}

float Player::read (const std::vector<float>& x, double at) const noexcept
{
    const auto length = static_cast<long> (x.size());
    const auto i = static_cast<long> (at);
    const auto f = static_cast<float> (at - static_cast<double> (i));
    if (f == 0.0f)   // always so at 48 kHz: the clip's own samples
        return x[static_cast<std::size_t> (i)];
    const auto sample = [&] (long k) {
        if (k >= 0 && k < length)
            return x[static_cast<std::size_t> (k)];
        return loop ? x[static_cast<std::size_t> ((k % length + length) % length)] : 0.0f;
    };
    // Catmull-Rom between y1 and y2.
    const auto y0 = sample (i - 1), y1 = sample (i), y2 = sample (i + 1), y3 = sample (i + 2);
    return y1 + 0.5f * f * (y2 - y0 + f * (2.0f * y0 - 5.0f * y1 + 4.0f * y2 - y3 + f * (3.0f * (y1 - y2) + y3 - y0)));
}

bool Player::render (float* left, float* right, float* gain, int n) noexcept
{
    if (const auto c = command.exchange (none, std::memory_order_acq_rel); c == playOnce || c == playLoop)
    {
        if (! on && fade == 0)   // a fresh start; a clip still playing goes on
            position = 0.0;
        loop = c == playLoop;
        on = true;
    }
    else if (c == halt)
    {
        on = false;
    }

    // A new clip is taken once the old one has faded out, and once collect has freed the clip retired before.
    auto switching = pending.load (std::memory_order_relaxed) != nullptr;
    if (switching && fade == 0 && (current == nullptr || retired.load (std::memory_order_acquire) == nullptr))
        if (const auto* next = pending.exchange (nullptr, std::memory_order_acq_rel))
        {
            if (current != nullptr)
                retired.store (current, std::memory_order_release);
            current = next;
            position = 0.0;
            switching = false;
        }

    const auto length = current != nullptr ? current->length() : 0;
    if (length == 0 || (! on && fade == 0))
    {
        fade = 0;
        on = on && length > 0;
        active.store (on, std::memory_order_relaxed);
        return false;
    }

    const auto& l = current->channels.front();
    const auto& r = current->channels.back();
    const auto end = static_cast<double> (length);
    for (int i = 0; i < n; ++i)
    {
        fade = on && ! switching ? std::min (fade + 1, fadeLength) : std::max (fade - 1, 0);
        const auto level = static_cast<float> (fade) / static_cast<float> (fadeLength);
        auto a = 0.0f, b = 0.0f;
        if (position < end)   // past the end of a clip played once: silence while its fade ends
        {
            a = read (l, position);
            b = &r == &l ? a : read (r, position);
        }
        left[i] = level * a;
        right[i] = level * b;
        gain[i] = level;
        position += ratio;
        if (position >= end)
        {
            if (loop)
                position -= end;
            else
                on = false;
        }
    }
    where.store (std::min (position, end) / kFs, std::memory_order_relaxed);
    active.store (on || fade > 0, std::memory_order_relaxed);
    return true;
}
} // namespace roommatch::audition
