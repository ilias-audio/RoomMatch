// The real-time convolver (plan tests R1-R3): parity with direct convolution, filter swaps over the full input
// history, and host block sizes. Allocation counts (R4) are in test_rt_alloc.cpp.
#include <doctest.h>

#include <cmath>
#include <random>
#include <string>
#include <vector>

#include "dsp/Convolver.hpp"
#include "dsp/Fft.hpp"
#include "test_rt_common.hpp"

using roommatch::dsp::Convolver;
using roommatch::dsp::ConvolverFilter;

namespace
{
/** Linear convolution in double, truncated to the input length: in the time domain up to 4096 taps, else one
    pocketfft convolution (double precision, ~1e-15 relative). */
std::vector<double> reference (const std::vector<float>& x, const std::vector<double>& h)
{
    std::vector<double> y (x.size(), 0.0);
    if (h.size() <= 4096)
    {
        for (std::size_t n = 0; n < x.size(); ++n)
        {
            double acc = 0.0;
            for (std::size_t m = 0; m < h.size() && m <= n; ++m)
                acc += h[m] * static_cast<double> (x[n - m]);
            y[n] = acc;
        }
        return y;
    }
    const auto full = roommatch::dsp::convolve ({ x.begin(), x.end() }, h);
    std::copy_n (full.begin(), x.size(), y.begin());
    return y;
}

/** Noise with silent stretches of 2, 31 and 190 blocks and a silent end: frames are skipped only when both of
    their blocks are zero, so the gaps check that shortcut against the reference. */
std::vector<float> testSignal (std::size_t n, unsigned seed)
{
    auto x = rmtest::toFloat (rmtest::uniformNoise (n, seed));
    const auto clear = [&] (std::size_t a, std::size_t b) { std::fill (x.begin() + static_cast<long> (std::min (a, n)), x.begin() + static_cast<long> (std::min (b, n)), 0.0f); };
    clear (3000, 3300);
    clear (5000, 9000);
    clear (15000, 39300);
    clear (41000, n);
    if (n > 40000)
        x[40000] = 1.0f;
    return x;
}

/** Taps uniform in +-1/sqrt(n), optionally decaying by 60 dB over the length (a reverb-like tail). */
std::vector<double> randomFilter (std::size_t n, unsigned seed, bool decaying = false)
{
    auto h = rmtest::uniformNoise (n, seed, 1.0 / std::sqrt (static_cast<double> (n)));
    if (decaying)
        for (std::size_t i = 0; i < n; ++i)
            h[i] *= std::pow (10.0, -3.0 * static_cast<double> (i) / static_cast<double> (n));
    return h;
}

/** Processes x[from, to) into y in host blocks of `block` samples; block 0 draws random sizes from 1 to 4096. */
void runRange (Convolver& c, const std::vector<float>& x, std::vector<float>& y, std::size_t from, std::size_t to,
               int block, std::mt19937& rng)
{
    std::uniform_int_distribution<int> size (1, 4096);
    for (auto i = from; i < to;)
    {
        const auto n = std::min<std::size_t> (to - i, static_cast<std::size_t> (block > 0 ? block : size (rng)));
        c.process (x.data() + i, y.data() + i, static_cast<int> (n));
        i += n;
    }
}
} // namespace

TEST_CASE ("R1 convolver equals direct convolution")
{
    struct Case
    {
        std::size_t taps;
        bool decaying;
    };
    const Case cases[] { { 1, false }, { 100, false }, { 127, false }, { 128, false }, { 129, false }, { 256, false },
                         { 1000, false }, { 4096, false }, { 8192, false }, { 32768, false }, { 1u << 18, true },
                         { 1u << 18, false } };
    std::mt19937 rng (3);
    for (const auto& k : cases)
    {
        CAPTURE (k.taps);
        CAPTURE (k.decaying);
        const auto h = randomFilter (k.taps, static_cast<unsigned> (k.taps), k.decaying);
        const auto x = testSignal (k.taps + 50000, 11);
        const ConvolverFilter filter (h);
        Convolver c;
        c.prepare (static_cast<int> (k.taps));
        REQUIRE (c.setFilter (&filter));
        std::vector<float> y (x.size());
        runRange (c, x, y, 0, x.size(), 64, rng);
        const auto err = rmtest::relL2 (y, reference (x, h));
        MESSAGE ("R1 " << k.taps << " taps" << std::string (k.decaying ? ", decaying 60 dB" : ", white") << ": rel L2 " << err);
        CHECK (err <= 1e-6);
    }
}

TEST_CASE ("R2 convolver swap: after the fade the output is the new filter on the whole input history")
{
    const auto x = testSignal (60000, 21);
    const auto ha = randomFilter (5000, 22), hb = randomFilter (9000, 23);   // b reaches further back than a
    const auto ya = reference (x, ha), yb = reference (x, hb);
    const ConvolverFilter fa (ha), fb (hb);
    std::mt19937 rng (5);

    // The swap is asked for mid-block, during the input, and lands on the next block boundary.
    const std::size_t swapAt = 12037, start = (swapAt + 127) / 128 * 128, end = start + 128;
    Convolver c;
    c.prepare (16384);
    REQUIRE (c.setFilter (&fa));
    std::vector<float> y (x.size());
    runRange (c, x, y, 0, swapAt, 64, rng);
    CHECK (c.idle());
    REQUIRE (c.setFilter (&fb));
    CHECK_FALSE (c.idle());
    runRange (c, x, y, swapAt, end, 64, rng);
    CHECK (c.idle());   // the fade ends with its block
    runRange (c, x, y, end, x.size(), 64, rng);

    std::vector<double> mix (x.size());
    for (std::size_t i = start; i < end; ++i)
    {
        const auto a = static_cast<double> (i - start + 1) / 128.0;
        mix[i] = ya[i] + a * (yb[i] - ya[i]);
    }
    const auto before = rmtest::relL2 (y, ya, 0, start), fade = rmtest::relL2 (y, mix, start, end);
    const auto after = rmtest::relL2 (y, yb, end, x.size());
    MESSAGE ("R2 before the swap " << before << ", during the fade " << fade << ", after it " << after
                                   << " (rel L2 vs old filter / cross-fade / new filter on the full history)");
    CHECK (before <= 1e-6);
    CHECK (fade <= 1e-6);
    CHECK (after <= 1e-6);

    SUBCASE ("a filter replaced before its boundary is never used; fading to none gives silence")
    {
        c.reset();
        REQUIRE (c.setFilter (&fa));
        std::vector<float> z (x.size());
        runRange (c, x, z, 0, 1000, 64, rng);
        REQUIRE (c.setFilter (&fb));
        REQUIRE (c.setFilter (nullptr));
        runRange (c, x, z, 1000, 1024 + 128, 64, rng);
        CHECK (c.idle());
        runRange (c, x, z, 1024 + 128, x.size(), 64, rng);
        double tailEnergy = 0.0;
        for (std::size_t i = 1024 + 128; i < z.size(); ++i)
            tailEnergy += static_cast<double> (z[i]) * z[i];
        CHECK (tailEnergy == 0.0);
        CHECK (rmtest::relL2 (z, ya, 0, 1024) <= 1e-6);
    }
    SUBCASE ("a filter longer than the history or with another block size is refused")
    {
        const ConvolverFilter tooLong (randomFilter (16385 + 128, 24)), otherBlock (ha, 64);
        CHECK_FALSE (c.setFilter (&tooLong));
        CHECK_FALSE (c.setFilter (&otherBlock));
        CHECK (c.idle());
    }
}

TEST_CASE ("R3 convolver: host block sizes 1..4096 give identical output")
{
    const auto x = testSignal (70000, 31);
    const ConvolverFilter f1 (randomFilter (20000, 32)), f2 (randomFilter (12000, 33));
    const std::size_t swapAt = 30000;
    const auto render = [&] (int block) {
        std::mt19937 rng (static_cast<unsigned> (block + 100));
        Convolver c;
        c.prepare (20000);
        c.setFilter (&f1);
        std::vector<float> y (x.size());
        runRange (c, x, y, 0, swapAt, block, rng);
        c.setFilter (&f2);
        runRange (c, x, y, swapAt, x.size(), block, rng);
        return y;
    };
    const auto ref = render (128);
    for (const int block : { 1, 2, 3, 5, 16, 31, 64, 100, 127, 129, 256, 1000, 4095, 4096, 0 })
    {
        CAPTURE (block);
        CHECK (render (block) == ref);
    }
}
