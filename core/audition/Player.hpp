#pragma once

#include <atomic>
#include <memory>
#include <vector>

#include "audition/Clip.hpp"

namespace roommatch::audition
{
/** Plays a Clip on the audio thread, once or in a loop, at the host's rate: at 48 kHz sample for sample, at other
    rates by cubic interpolation, so a clip keeps its pitch (the reverb does not yet: it has no resampling). Starting,
    stopping and changing the clip fade over 10 ms, so the player can take the place of a live input without a
    click.

    Threads: setClip, play, stop and collect on one non-audio thread at a time; prepare while render does not run;
    render on the audio thread. A clip handed over belongs to the player, and the audio thread never frees one: it
    passes the clip it is done with back to collect. */
class Player
{
public:
    Player() = default;
    ~Player();
    Player (const Player&) = delete;
    Player& operator= (const Player&) = delete;

    /** The host's rate. Not while render runs. */
    void prepare (double hostRate) noexcept;

    /** The clip to play from now on (nullptr: none). If it is playing, the old clip fades out and the new one plays
        from its start. Allocates. */
    void setClip (std::unique_ptr<const Clip>);

    /** Plays from the clip's start; if it is already playing it goes on, and `loop` applies from now. */
    void play (bool loop) noexcept;
    void stop() noexcept;

    /** From play until stop's fade (or the fade at the end of a clip played once) is over. Any thread. */
    bool playing() const noexcept { return active.load (std::memory_order_relaxed); }
    /** Where it plays, in seconds of the clip, for a playhead. Any thread. */
    double seconds() const noexcept { return where.load (std::memory_order_relaxed); }

    /** Frees a clip the audio thread has finished with; call it now and then (the plugin's timer does). */
    void collect() noexcept;

    /** Audio thread: n samples of the faded clip into left and right (a mono clip on both), and the fade's gain into
        `gain` (0..1, for the caller's cross-fade with whatever the clip replaces). Returns false, writing nothing,
        while it is silent. Any n; no allocation, no locks. */
    bool render (float* left, float* right, float* gain, int n) noexcept;

private:
    float read (const std::vector<float>&, double position) const noexcept;

    enum Command : int
    {
        none,
        playOnce,
        playLoop,
        halt
    };

    // Hand-over: setClip -> pending -> render (current) -> retired -> collect. An empty clip stands for none.
    std::atomic<const Clip*> pending { nullptr }, retired { nullptr };
    std::atomic<int> command { none };
    std::atomic<bool> active { false };
    std::atomic<double> where { 0.0 };

    // Audio thread.
    const Clip* current = nullptr;
    double ratio = 1.0, position = 0.0;   // ratio: clip samples per host sample
    int fade = 0, fadeLength = 480;       // the fade's gain is fade / fadeLength, exactly 0 and 1 at its ends
    bool on = false, loop = false;
};
} // namespace roommatch::audition
