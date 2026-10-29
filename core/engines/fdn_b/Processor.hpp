#pragma once

#include <array>
#include <atomic>
#include <memory>
#include <vector>

#include "dsp/Biquad.hpp"
#include "dsp/Convolver.hpp"
#include "engines/fdn_b/Design.hpp"
#include "engines/fdn_b/Params.hpp"

namespace roommatch::fdnb
{
/** The longest output EQ x band-limit FIR on the real-time path: every design keeps less than -90 dB of its energy
    past it, for every engine golden case and for +-12 dB alternating EQs at band edges from 1 to 23 kHz ("output FIR
    truncation" test in tests/test_rt_processor.cpp). Measured on 29 Oct 2026: the golden cases need at most 47488
    taps (the network's predictions 28160 and 41216); the alternating EQs need 98048 to 136832, the longest with the
    band limit at its lowest edge, 1 kHz. 2^17 + 2^13 = 139264 taps (2.9 s) is the next multiple of 4096 above that
    worst case, where the worst design drops -91.0 dB. */
inline constexpr int kOutputTaps = 139264;

/** The output EQ x band-limit FIR as the real-time path runs it: the model's 192000-tap minimum-phase design cut
    where what it drops is below -90 dB of its energy, rounded up to the convolvers' 128-tap partitions, at most
    kOutputTaps. The convolver's cost follows the length, and a network's match needs about a third of the worst
    case: at a fixed kOutputTaps the slowest 64-sample callback took 35.5 % of its budget at width 1 (Xeon 8268). */
std::vector<double> realtimeOutputFir (const Params&);

/** The reverb streaming at 48 kHz: mono in, stereo out, sample by sample.

    At width 0 both outputs equal renderImpulse() (linear, same Options) with the output FIR truncated to
    kOutputTaps. Width w adds a side channel from the same loop, S = sum_i sigma_i c_i s_i / sqrt(8) with the
    sign pattern sigma that decorrelates it from the model's output, plus the second early-reflection grid:
        L, R = P * [ D + ( T(F_M + E_M) +- w T(F_S + E_S) ) / sqrt(1 + w^2) ],
    so the direct-to-reverb balance holds as the width rises.

    Parameter changes glide: gains, decays, tone and diffusion with a one-pole of about 20 ms; Size with a bounded
    slew, reading the delay lines with 6-point Lagrange interpolation while it moves and settling on the rounded
    delays (or a first-order Thiran allpass per line when Options::roundDelays is off). The FIRs (direct EQ and
    damping, early reflections, output EQ and band limit) are designed off the audio thread and cross-faded by
    the convolvers. Pre-delay changes cross-fade between the old and new delays.

    Threads: prepare and setParams on one non-audio thread, process on the audio thread. Designed parameter sets
    are handed over through atomics and deleted by setParams, never by process. */
class Processor
{
public:
    static constexpr double kMinSize = fdnb::kMinSize, kMaxSize = fdnb::kMaxSize;      // see Params.hpp
    static constexpr double kMinRt60 = fdnb::kMinRt60, kMaxRt60 = fdnb::kMaxRt60;      // seconds
    static constexpr int kMaxExtraPredelay = 12000;           // 250 ms, the Pre-delay control's range

    Processor();
    ~Processor();
    Processor (const Processor&) = delete;
    Processor& operator= (const Processor&) = delete;

    /** Allocates every buffer for host blocks of up to `maxBlock` samples (larger blocks are split) and clears the
        state. The last parameters given are applied again, without gliding, from the next process call. Not while
        process runs. */
    void prepare (int maxBlock);

    /** Hands a new set of parameters to the audio thread, designing the FIRs whose knobs changed (synchronously in
        this version). Values outside the ranges above are clamped; a set with a non-finite value is ignored.
        `width` is 0..1 (0: the model, the same signal on both outputs); `extraPredelaySamples` delays the early
        reflections and the late reverb only. `modelDirect` false fades out the model's direct sound (Direct mode
        From input, where the host's dry signal takes its place) and keeps the early reflections, whose level
        follows the direct gain. */
    void setParams (const Params&, const Options&, double width, int extraPredelaySamples, bool modelDirect = true);

    /** Audio thread. `in` may be the same buffer as outL or outR; outL and outR must differ. Silence until the
        first parameters arrive. */
    void process (const float* in, float* outL, float* outR, int n) noexcept;

private:
    struct Set;
    struct Line;
    struct Tap
    {
        int delay = 0, from = 0, fade = 0;   // fade: samples left of a cross-fade from `from` to `delay`
    };

    void apply (const Set&, bool snap) noexcept;
    void blockBoundary() noexcept;
    void controlTick() noexcept;
    void stepGains() noexcept;
    void stepSize() noexcept;
    void startThiran (Line&) noexcept;
    double readLine (Line&) noexcept;
    float readTap (Tap&, int target) noexcept;
    void processChunk (const float* in, float* outL, float* outR, int n) noexcept;

    // Message thread.
    struct Designs;
    std::unique_ptr<Designs> designs;
    void publish (std::unique_ptr<Set>);

    // Hand-over: setParams -> pending -> process (current, then previous while the FIRs cross-fade) -> retired -> setParams.
    std::atomic<Set*> pending { nullptr }, retired { nullptr };
    Set* current = nullptr;
    Set* previous = nullptr;

    // Audio thread.
    int maxChunk = 0;
    int phase = 0;   // sample index within the 128-sample block grid shared with the convolvers
    std::vector<float> input;   // pre-delay line of the input
    int inputWrite = 0;
    Tap directTap, reverbTap;

    std::vector<Line> lines;
    int lineWrite = 0;
    Matrix matrix {};
    SectionBank toneSections {};
    std::array<dsp::BiquadState, kSections> toneMid {}, toneSide {};

    struct Smoothed
    {
        std::array<double, kLines> in {}, out {}, side {};
        double direct = 0.0, directPath = 1.0, width = 0.0, size = 1.0;
        std::array<double, kBands> rt60 {};
        std::array<double, kSections> tone {};
        std::array<double, 3> diffusion {};
    } now;
    bool gainsMoving = false, slowMoving = false, sizeMoving = false, redesign = false;

    dsp::Convolver direct, early, earlySide, outputMid, outputSide;
    std::vector<float> xDirect, xReverb, yDirect, yEarly, yEarlySide, mid, side, sideOut;
};
} // namespace roommatch::fdnb
