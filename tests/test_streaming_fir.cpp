// The Reference monitor's streaming FIR: it equals direct convolution with the taps it was given, swaps taps while
// streaming without a gap, and goes silent on empty taps.
#include <doctest.h>

#include <cmath>
#include <vector>

#include "dsp/Fft.hpp"
#include "dsp/StreamingFir.hpp"
#include "test_rt_common.hpp"

using roommatch::dsp::StreamingFir;

namespace
{
std::vector<double> linear (const std::vector<float>& x, const std::vector<double>& h)
{
    const auto full = roommatch::dsp::convolve ({ x.begin(), x.end() }, h);
    return { full.begin(), full.begin() + static_cast<long> (x.size()) };
}

std::vector<float> run (StreamingFir& fir, const std::vector<float>& x, int chunk)
{
    std::vector<float> y (x.size());
    for (std::size_t i = 0; i < x.size(); i += static_cast<std::size_t> (chunk))
    {
        const auto n = static_cast<int> (std::min<std::size_t> (static_cast<std::size_t> (chunk), x.size() - i));
        fir.process (x.data() + i, y.data() + i, n);
    }
    return y;
}

double maxError (const std::vector<float>& y, const std::vector<double>& ref, std::size_t from = 0)
{
    double e = 0.0;
    for (std::size_t i = from; i < y.size(); ++i)
        e = std::max (e, std::abs (static_cast<double> (y[i]) - ref[i]));
    return e;
}
} // namespace

TEST_CASE ("streaming FIR: equals direct convolution with a 4 s reverb-like filter, any host block")
{
    const auto x = rmtest::toFloat (rmtest::uniformNoise (48000, 3));
    auto h = rmtest::uniformNoise (192000, 4, 0.01);
    for (std::size_t i = 0; i < h.size(); ++i)
        h[i] *= std::pow (10.0, -3.0 * static_cast<double> (i) / static_cast<double> (h.size()));
    const auto ref = linear (x, h);
    for (const int chunk : { 64, 100, 512 })
    {
        StreamingFir fir;
        fir.prepare (192000);
        fir.setTaps (h);
        const auto y = run (fir, x, chunk);
        CAPTURE (chunk);
        CHECK (fir.hasFilter());
        CHECK (maxError (y, ref) < 1e-4);
    }
}

TEST_CASE ("streaming FIR: silent before taps and after empty taps; a swap keeps the input history")
{
    const auto x = rmtest::toFloat (rmtest::uniformNoise (24000, 5));
    StreamingFir fir;
    fir.prepare (4096);
    auto y = run (fir, x, 256);
    CHECK (maxError (y, std::vector<double> (x.size(), 0.0)) == 0.0);

    const auto a = rmtest::uniformNoise (3000, 6, 0.05), b = rmtest::uniformNoise (4000, 7, 0.05);
    fir.setTaps (a);
    y = run (fir, x, 256);
    // The convolver keeps the input history (the first, silent pass), so compare once the filter has filled.
    CHECK (maxError (y, linear (x, a), a.size() + 256) < 1e-4);

    fir.setTaps (b);
    y = run (fir, x, 256);
    // After the one-block fade the output is b on the whole input history, so no dip in the tail.
    std::vector<float> both (x);
    both.insert (both.end(), x.begin(), x.end());
    const auto refB = linear (both, b);
    CHECK (maxError (y, { refB.begin() + static_cast<long> (x.size()), refB.end() }, 2 * StreamingFir::kBlock) < 1e-4);

    fir.setTaps ({});
    run (fir, x, 256);   // the fade to silence happens within this call
    y = run (fir, x, 256);
    CHECK (! fir.hasFilter());
    CHECK (maxError (y, std::vector<double> (x.size(), 0.0)) == 0.0);
}
