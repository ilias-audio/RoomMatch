// Nothing on the audio thread allocates or frees memory (plan test R4). This file replaces the global allocation
// functions for the whole test executable; they count calls only while the calling thread's flag is set.
#include <doctest.h>

#include <cstdlib>
#include <new>
#include <vector>

#include "audition/Player.hpp"
#include "audition/ReferenceRoom.hpp"
#include "dsp/Convolver.hpp"
#include "engines/fdn_b/Processor.hpp"
#include "test_rt_common.hpp"

using roommatch::dsp::Convolver;
using roommatch::dsp::ConvolverFilter;
using roommatch::fdnb::Options;
using roommatch::fdnb::Params;
using roommatch::fdnb::Processor;

namespace
{
thread_local bool counting = false;
thread_local long calls = 0;

void* allocate (std::size_t n) noexcept
{
    if (counting)
        ++calls;
    return std::malloc (n == 0 ? 1 : n);
}

void release (void* p) noexcept
{
    if (counting && p != nullptr)
        ++calls;
    std::free (p);
}

/** Allocations plus deallocations made by f on this thread. */
template <typename F>
long countAllocations (F&& f)
{
    calls = 0;
    counting = true;
    f();
    counting = false;
    return calls;
}

Params networkCase() { return rmtest::paramsFrom (rmtest::readCase (rmtest::fs::path (RM_GOLDEN_DIR) / "engine" / "net_ir_r05")); }
} // namespace

void* operator new (std::size_t n)
{
    if (auto* p = allocate (n))
        return p;
    throw std::bad_alloc();
}
void* operator new[] (std::size_t n)
{
    if (auto* p = allocate (n))
        return p;
    throw std::bad_alloc();
}
void* operator new (std::size_t n, const std::nothrow_t&) noexcept { return allocate (n); }
void* operator new[] (std::size_t n, const std::nothrow_t&) noexcept { return allocate (n); }
void operator delete (void* p) noexcept { release (p); }
void operator delete[] (void* p) noexcept { release (p); }
void operator delete (void* p, std::size_t) noexcept { release (p); }
void operator delete[] (void* p, std::size_t) noexcept { release (p); }
void operator delete (void* p, const std::nothrow_t&) noexcept { release (p); }
void operator delete[] (void* p, const std::nothrow_t&) noexcept { release (p); }

TEST_CASE ("R4 the counter sees allocations")
{
    // Through a volatile pointer: clang may otherwise elide a new / delete pair (allowed since C++14), and does at -O2.
    CHECK (countAllocations ([] { int* volatile p = new int (1); delete p; }) == 2);
    CHECK (countAllocations ([] { std::vector<float> v (100); }) == 2);
}

TEST_CASE ("R4 convolver: process and filter swaps allocate nothing")
{
    const ConvolverFilter a (rmtest::uniformNoise (20000, 1, 0.01)), b (rmtest::uniformNoise (5000, 2, 0.01));
    Convolver c;
    c.prepare (32768);
    auto x = rmtest::toFloat (rmtest::uniformNoise (48000, 3));
    std::fill (x.begin() + 24000, x.end(), 0.0f);   // silent frames take another path
    std::vector<float> y (x.size());
    const auto counted = countAllocations ([&] {
        c.setFilter (&a);
        for (std::size_t i = 0; i < x.size(); i += 100)
        {
            if (i == 10000)
                c.setFilter (&b);
            if (i == 20000)
                c.setFilter (nullptr);
            if (i == 30000)
                c.setFilter (&a);
            c.process (x.data() + i, y.data() + i, static_cast<int> (std::min<std::size_t> (100, x.size() - i)));
        }
    });
    CHECK (counted == 0);
}

TEST_CASE ("R4 processor: process allocates nothing through hand-overs, FIR cross-fades and glides")
{
    auto p = networkCase();
    Processor proc;
    proc.prepare (512);
    const auto noise = rmtest::toFloat (rmtest::uniformNoise (256, 4, 0.5));
    std::vector<float> left (256), right (256);
    const auto block = [&] {   // 256 samples in uneven host blocks
        int i = 0;
        for (const int n : { 1, 37, 64, 154 })
        {
            proc.process (noise.data() + i, left.data() + i, right.data() + i, n);
            i += n;
        }
    };
    CHECK (countAllocations (block) == 0);   // before any parameters: silence

    long counted = 0;
    Options o;
    proc.setParams (p, o, 0.0, 0);
    for (int k = 0; k < 400; ++k)
    {
        if (k % 20 == 5)   // the message thread's work, not counted
        {
            p.size = k % 40 == 5 ? 0.8 : 1.3;
            p.eq3Db[static_cast<std::size_t> (k % 31)] += 3.0;   // a new output FIR
            p.erDecayMs = k % 40 == 5 ? 40.0 : 80.0;             // new early-reflection FIRs
            p.directEqDb[3] -= 1.0;                              // a new direct FIR
            p.rt60[2] *= 1.1;
            o.roundDelays = k % 60 != 5;
            proc.setParams (p, o, (k % 3) * 0.5, (k % 4) * 100);
        }
        counted += countAllocations (block);
    }
    CHECK (counted == 0);
}

TEST_CASE ("R4 audition: the player and the reference room allocate nothing, through clip and response hand-overs")
{
    using roommatch::audition::Clip;
    const auto clip = [] (unsigned seed, int channels) {
        auto c = std::make_unique<Clip>();
        for (int ch = 0; ch < channels; ++ch)
            c->channels.push_back (rmtest::toFloat (rmtest::uniformNoise (5000, seed + static_cast<unsigned> (ch), 0.5)));
        return c;
    };
    roommatch::audition::Player player;
    player.prepare (44100.0);   // the interpolating path
    player.setClip (clip (1, 1));
    roommatch::audition::ReferenceRoom room;
    room.setResponse (rmtest::toFloat (rmtest::uniformNoise (30000, 3, 0.1)));
    room.prepare();

    const auto x = rmtest::toFloat (rmtest::uniformNoise (256, 4, 0.5));
    std::vector<float> left (256), right (256), gain (256), y (256);
    long counted = 0;
    player.play (true);
    for (int block = 0; block < 200; ++block)
    {
        // The message thread's side, outside the count: new clips and responses, collected between callbacks.
        if (block == 40)
            player.setClip (clip (5, 2));
        if (block == 60)
            room.setResponse (rmtest::toFloat (rmtest::uniformNoise (9000, 6, 0.1)));
        if (block == 120)
            player.stop();
        if (block == 140)
            player.play (false);
        counted += countAllocations ([&] {
            player.render (left.data(), right.data(), gain.data(), 256);
            room.process (x.data(), y.data(), 256);
            if (block == 160)
                room.reset();
        });
        player.collect();
        room.collect();
    }
    CHECK (counted == 0);
}
