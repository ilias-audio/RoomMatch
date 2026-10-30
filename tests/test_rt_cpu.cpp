// CPU cost of the streaming reverb at 48 kHz on one core. A measurement, not a check: it is skipped by default;
// run it with  roommatch_tests --no-skip -tc="rt CPU*"
#include <doctest.h>

#include <algorithm>
#include <chrono>
#include <vector>

#include "audition/ReferenceRoom.hpp"
#include "dsp/Convolver.hpp"
#include "engines/fdn_b/Design.hpp"
#include "engines/fdn_b/Processor.hpp"
#include "engines/fdn_b/tables/early_reflections.inc"
#include "test_rt_common.hpp"

using roommatch::dsp::Convolver;
using roommatch::dsp::ConvolverFilter;
using roommatch::fdnb::Options;
using roommatch::fdnb::Processor;

namespace
{
using Clock = std::chrono::steady_clock;

double seconds (Clock::duration d) { return std::chrono::duration<double> (d).count(); }

struct Timing
{
    double total = 0.0;       // seconds for the whole signal
    double worst = 0.0;       // the slowest callback, seconds
    double p999 = 0.0;        // 99.9th percentile callback, seconds
};

/** Best of three runs of `callback (i)` over the signal in blocks of `block` samples. */
template <typename Setup, typename Callback>
Timing measure (std::size_t samples, int block, Setup setup, Callback callback)
{
    Timing best { 1e30, 0.0, 0.0 };
    for (int rep = 0; rep < 3; ++rep)
    {
        auto state = setup();
        std::vector<double> times;
        times.reserve (samples / static_cast<std::size_t> (block));
        const auto start = Clock::now();
        for (std::size_t i = 0; i + static_cast<std::size_t> (block) <= samples; i += static_cast<std::size_t> (block))
        {
            const auto t0 = Clock::now();
            callback (*state, i);
            times.push_back (seconds (Clock::now() - t0));
        }
        const auto total = seconds (Clock::now() - start);
        if (total < best.total)
        {
            std::sort (times.begin(), times.end());
            best = { total, times.back(), times[times.size() * 999 / 1000] };
        }
    }
    return best;
}
} // namespace

TEST_CASE ("rt CPU: real-time factor at 48 kHz for blocks of 64 and 256, and the convolvers' share" * doctest::skip())
{
    const auto p = rmtest::paramsFrom (rmtest::readCase (rmtest::fs::path (RM_GOLDEN_DIR) / "engine" / "net_ir_r05"));
    constexpr double kSeconds = 20.0;
    const auto samples = static_cast<std::size_t> (kSeconds * 48000.0);
    const auto x = rmtest::toFloat (rmtest::uniformNoise (samples, 61, 0.1));
    const std::vector<float> silence (samples, 0.0f);

    // The processor's five FIRs, for timing the convolvers alone on the same inputs.
    auto unit = p;
    unit.direct = 1.0;
    const auto out = roommatch::fdnb::realtimeOutputFir (p);
    const ConvolverFilter direct (roommatch::fdnb::directFir (unit)), early (roommatch::fdnb::earlyFir (unit, 0)),
        earlySide (roommatch::fdnb::earlyFir (unit, 1)), output (out);

    for (const double width : { 0.0, 1.0 })
        for (const int block : { 64, 256 })
        {
            std::vector<float> left (static_cast<std::size_t> (block)), right (left.size()), scratch (left.size());
            const auto engine = measure (samples, block, [&] {
                auto proc = std::make_unique<Processor>();
                proc->prepare (block);
                proc->setParams (p, Options {}, width, 0);
                return proc;
            }, [&] (Processor& proc, std::size_t i) { proc.process (x.data() + i, left.data(), right.data(), block); });

            // Direct and early reflections on the input; the output pair on the mid and side signals (the side is
            // silent at width 0, which the convolver skips).
            struct Five
            {
                Convolver c[5];
            };
            const auto& sideIn = width > 0.0 ? x : silence;
            const auto convolvers = measure (samples, block, [&] {
                auto f = std::make_unique<Five>();
                const ConvolverFilter* filters[5] { &direct, &early, &earlySide, &output, &output };
                for (int k = 0; k < 5; ++k)
                {
                    f->c[k].prepare (k < 3 ? roommatch::fdnb::tables::kErLen : roommatch::fdnb::kOutputTaps);
                    f->c[k].setFilter (filters[k]);
                }
                return f;
            }, [&] (Five& f, std::size_t i) {
                for (int k = 0; k < 4; ++k)
                    f.c[k].process (x.data() + i, scratch.data(), block);
                f.c[4].process (sideIn.data() + i, scratch.data(), block);
            });

            const auto period = block / 48000.0;
            MESSAGE ("CPU width " << width << ", blocks of " << block << ": real-time factor " << engine.total / kSeconds
                                  << " (" << 100.0 * engine.total / kSeconds << " % of a core); callbacks: 99.9th percentile "
                                  << 100.0 * engine.p999 / period << " %, slowest " << 100.0 * engine.worst / period
                                  << " % of the " << 1000.0 * period << " ms budget; convolvers alone "
                                  << 100.0 * convolvers.total / kSeconds << " % of a core = "
                                  << 100.0 * convolvers.total / engine.total << " % of the engine");
        }
}

TEST_CASE ("rt CPU: the Monitor's reference room with a 15 s response, blocks of 64 and 256" * doctest::skip())
{
    // The longest response the plugin keeps, decaying over 15 s, against the engine's own budget above.
    constexpr double kSeconds = 20.0;
    const auto samples = static_cast<std::size_t> (kSeconds * 48000.0);
    const auto x = rmtest::toFloat (rmtest::uniformNoise (samples, 62, 0.1));
    auto h = rmtest::uniformNoise (roommatch::audition::ReferenceRoom::kMaxTaps, 63, 0.1);
    for (std::size_t i = 0; i < h.size(); ++i)
        h[i] *= std::exp (-static_cast<double> (i) / 100000.0);
    const auto response = rmtest::toFloat (h);

    for (const int block : { 64, 256 })
    {
        std::vector<float> y (static_cast<std::size_t> (block));
        const auto room = measure (samples, block, [&] {
            auto r = std::make_unique<roommatch::audition::ReferenceRoom>();
            r->setResponse (response);
            r->prepare();
            return r;
        }, [&] (roommatch::audition::ReferenceRoom& r, std::size_t i) { r.process (x.data() + i, y.data(), block); });
        const auto period = block / 48000.0;
        MESSAGE ("reference room, 15 s, blocks of " << block << ": " << 100.0 * room.total / kSeconds
                                                    << " % of a core; callbacks: 99.9th percentile " << 100.0 * room.p999 / period
                                                    << " %, slowest " << 100.0 * room.worst / period << " % of the "
                                                    << 1000.0 * period << " ms budget");
    }
}
