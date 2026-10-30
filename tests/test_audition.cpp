// Listening: the built-in clips, the clip player and the reference convolution behind the Monitor. Allocation
// counts on the audio thread are in test_rt_alloc.cpp.
#include <doctest.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <numbers>
#include <vector>

#include "audition/Clip.hpp"
#include "audition/Player.hpp"
#include "audition/ReferenceRoom.hpp"
#include "dsp/Fft.hpp"
#include "test_rt_common.hpp"

using roommatch::audition::Clip;
using roommatch::audition::Player;
using roommatch::audition::ReferenceRoom;

namespace
{
std::unique_ptr<const Clip> clipOf (const std::vector<float>& x)
{
    auto c = std::make_unique<Clip>();
    c->channels.push_back (x);
    return c;
}

/** Renders n samples in host blocks of `block`; returns the left channel and the fade gain. */
struct Rendered
{
    std::vector<float> left, right, gain;
};

Rendered renderBlocks (Player& p, std::size_t n, int block)
{
    Rendered r { std::vector<float> (n), std::vector<float> (n), std::vector<float> (n) };
    for (std::size_t i = 0; i < n; i += static_cast<std::size_t> (block))
    {
        const auto m = static_cast<int> (std::min<std::size_t> (static_cast<std::size_t> (block), n - i));
        if (! p.render (r.left.data() + i, r.right.data() + i, r.gain.data() + i, m))
            for (auto* v : { &r.left, &r.right, &r.gain })
                std::fill_n (v->begin() + static_cast<long> (i), m, 0.0f);
    }
    return r;
}
} // namespace

TEST_CASE ("audition: the built-in clips")
{
    const auto drums = roommatch::audition::drumLoop();
    REQUIRE (drums.channels.size() == 1);
    CHECK (drums.length() == 230400);   // two bars at 100 bpm, 4.8 s
    const auto& x = drums.channels[0];
    auto peak = 0.0f;
    for (const auto v : x)
        peak = std::max (peak, std::abs (v));
    CHECK (peak == doctest::Approx (0.5).epsilon (1e-6));
    // The lone snare ends 3.9 s in; the rest is silence, for the room's tail.
    CHECK (std::all_of (x.begin() + 187200, x.end(), [] (float v) { return v == 0.0f; }));
    CHECK (x == roommatch::audition::drumLoop().channels[0]);   // the same samples every time

    const auto clicks = roommatch::audition::clicks();
    REQUIRE (clicks.length() == 144000);
    CHECK (clicks.channels[0][0] == 0.5f);
    CHECK (std::count (clicks.channels[0].begin(), clicks.channels[0].end(), 0.0f) == 143999);
}

TEST_CASE ("audition: fadeEnds")
{
    Clip c;
    c.channels.assign (2, std::vector<float> (48000, 1.0f));
    roommatch::audition::fadeEnds (c);
    for (const auto& ch : c.channels)
    {
        CHECK (ch.front() == 0.0f);
        CHECK (ch.back() == 0.0f);
        CHECK (ch[480] == 1.0f);
        CHECK (ch[47519] == 1.0f);
        CHECK (ch[240] == doctest::Approx (0.5).epsilon (1e-6));
    }
}

TEST_CASE ("audition: the player at 48 kHz plays the clip sample for sample, in a loop, and fades")
{
    const auto noise = rmtest::toFloat (rmtest::uniformNoise (10000, 7, 0.5));
    Player p;
    p.prepare (48000.0);
    p.setClip (clipOf (noise));
    CHECK_FALSE (p.playing());
    p.play (true);
    CHECK (p.playing());

    const auto r = renderBlocks (p, 35000, 333);
    CHECK (r.gain[0] > 0.0f);
    CHECK (r.gain[0] < 0.01f);
    CHECK (r.gain[479] == 1.0f);   // a 10 ms fade in
    auto exact = true;
    for (std::size_t i = 480; i < r.left.size(); ++i)
        exact = exact && r.left[i] == noise[i % noise.size()] && r.right[i] == r.left[i];
    CHECK (exact);   // and through three wraps of the loop

    p.stop();
    const auto tail = renderBlocks (p, 2000, 64);
    CHECK (tail.gain[0] < 1.0f);
    CHECK (tail.gain[478] > 0.0f);
    CHECK (tail.gain[479] == 0.0f);
    CHECK (std::all_of (tail.left.begin() + 480, tail.left.end(), [] (float v) { return v == 0.0f; }));
    CHECK_FALSE (p.playing());
    float a = 0.0f, b = 0.0f, g = 0.0f;
    CHECK_FALSE (p.render (&a, &b, &g, 1));
}

TEST_CASE ("audition: a clip played once stops at its end")
{
    Player p;
    p.prepare (48000.0);
    p.setClip (clipOf (std::vector<float> (4800, 0.25f)));
    p.play (false);
    const auto r = renderBlocks (p, 9600, 128);
    CHECK (r.left[2000] == 0.25f);
    CHECK (std::all_of (r.left.begin() + 4800, r.left.end(), [] (float v) { return v == 0.0f; }));
    CHECK (r.gain[4800] < 1.0f);
    CHECK (r.gain[5300] == 0.0f);
    CHECK_FALSE (p.playing());
    CHECK (p.seconds() == doctest::Approx (0.1));
}

TEST_CASE ("audition: at 44.1 kHz the player keeps the clip's pitch")
{
    std::vector<float> tone (48000);
    for (std::size_t i = 0; i < tone.size(); ++i)
        tone[i] = static_cast<float> (0.5 * std::sin (2.0 * std::numbers::pi * 1000.0 * static_cast<double> (i) / 48000.0));
    Player p;
    p.prepare (44100.0);
    p.setClip (clipOf (tone));
    p.play (true);
    const auto r = renderBlocks (p, 44100, 512);

    // Rising zero crossings over the 0.9 s after the fade in: 1000 Hz at the host's rate.
    int crossings = 0;
    std::size_t first = 0, last = 0;
    for (std::size_t i = 1000; i < 40690; ++i)
        if (r.left[i - 1] < 0.0f && r.left[i] >= 0.0f)
        {
            first = crossings == 0 ? i : first;
            last = i;
            ++crossings;
        }
    const auto hz = (crossings - 1) * 44100.0 / static_cast<double> (last - first);
    MESSAGE ("1000 Hz clip at 44.1 kHz: " << hz << " Hz");
    CHECK (hz == doctest::Approx (1000.0).epsilon (1e-3));
    // Cubic interpolation of a 1 kHz tone: the error stays far below the tone.
    auto worst = 0.0;
    for (std::size_t i = 1000; i < 40000; ++i)
    {
        const auto t = static_cast<double> (i) / 44100.0;
        worst = std::max (worst, std::abs (r.left[i] - 0.5 * std::sin (2.0 * std::numbers::pi * 1000.0 * t)));
    }
    MESSAGE ("worst interpolation error " << 20.0 * std::log10 (worst / 0.5) << " dB re the tone");
    CHECK (worst < 0.5 * 1e-3);
}

TEST_CASE ("audition: a new clip while playing fades the old one out and the new one in")
{
    Player p;
    p.prepare (48000.0);
    p.setClip (clipOf (std::vector<float> (48000, 0.5f)));
    p.play (true);
    renderBlocks (p, 2000, 256);
    p.setClip (clipOf (std::vector<float> (48000, -0.5f)));
    const auto r = renderBlocks (p, 4000, 256);
    auto jump = 0.0f;
    for (std::size_t i = 1; i < r.left.size(); ++i)
        jump = std::max (jump, std::abs (r.left[i] - r.left[i - 1]));
    CHECK (jump <= 0.5f / 480.0f * 1.01f);   // never more than one step of the 10 ms fade
    CHECK (r.left.back() == -0.5f);
    CHECK (p.playing());
    p.collect();
}

TEST_CASE ("audition: the reference room is the convolution with the response")
{
    // A decaying noise response longer than many 512-sample partitions, and noise in uneven host blocks.
    auto h = rmtest::uniformNoise (30000, 11, 0.5);
    for (std::size_t i = 0; i < h.size(); ++i)
        h[i] *= std::exp (-static_cast<double> (i) / 6000.0);
    const auto x = rmtest::toFloat (rmtest::uniformNoise (60000, 12, 0.5));
    const auto want = roommatch::dsp::convolve ({ x.begin(), x.end() }, h);

    ReferenceRoom room;
    room.setResponse (rmtest::toFloat (h));
    room.prepare();
    std::vector<float> y (x.size());
    for (std::size_t i = 0; i < x.size();)
    {
        const auto m = std::min<std::size_t> (1 + (i * 7919) % 700, x.size() - i);
        room.process (x.data() + i, y.data() + i, static_cast<int> (m));
        i += m;
    }
    const auto err = rmtest::relL2 (y, std::vector<double> (want.begin(), want.begin() + static_cast<long> (x.size())));
    MESSAGE ("reference room vs offline convolution: rel L2 " << err);
    CHECK (err < 1e-5);

    // An empty response is silence, after the one-block cross-fade.
    room.setResponse ({});
    std::vector<float> z (4096);
    room.process (x.data(), z.data(), 4096);
    CHECK (std::all_of (z.begin() + 1024, z.end(), [] (float v) { return v == 0.0f; }));
    room.collect();
}
