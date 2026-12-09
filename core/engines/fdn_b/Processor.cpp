#include "engines/fdn_b/Processor.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>

#if defined(__SSE__) || defined(_M_X64) || (defined(_M_IX86_FP) && _M_IX86_FP >= 1)
#include <xmmintrin.h>
#define RM_FTZ_SSE 1
#endif

#include "engines/fdn_b/tables/delays.inc"
#include "engines/fdn_b/tables/early_reflections.inc"

namespace roommatch::fdnb
{
namespace
{
constexpr int kBlock = 128;               // convolver partition; parameter sets are taken on this grid
constexpr int kControl = 32;              // filter designs while parameters move
constexpr double kGlideSeconds = 0.020;   // one-pole time constant of the smoothed parameters
constexpr double kSettle = 1e-6;          // a gliding value snaps to its target this close (relative, or absolute below 1)
constexpr double kSizeSlew = 1.0 / 32.0;  // samples per sample on the longest line while Size moves: pitch within ~0.5 semitone
constexpr double kLineGlide = 1.0 / 2400.0;   // a line far from its goal (a per-line delay change) glides with ~50 ms,
constexpr double kLineSlew = 0.25;            // at most 0.25 samples per sample (a tape-like bend of up to 4 semitones)
constexpr int kPredelayFade = 1024;       // 21 ms cross-fade between an old and a new pre-delay
constexpr int kThiranFade = 64;           // cross-fade between the Lagrange read and a line's allpass
constexpr int kThiranWarmup = 32;         // the allpass pole is at most 1/3 in magnitude: (1/3)^32 ~ 5e-16
constexpr int kLineSize = 32768;          // > kMaxDelaySamples + the Lagrange taps (3 past the read) and the allpass warm-up
constexpr int kInputSize = 16384;         // > 480 + kMaxExtraPredelay
static_assert (kBlock % kControl == 0);
static_assert (tables::kDelays48k[kLines - 1] * Processor::kMaxSize + 3 + kThiranWarmup + 1 < kLineSize);
static_assert (kMaxDelaySamples + 3 + kThiranWarmup + 1 < kLineSize);
static_assert (tables::kPredelayMax + Processor::kMaxExtraPredelay < kInputSize);
static_assert (std::atomic<void*>::is_always_lock_free);

const double kSamplePole = std::exp (-1.0 / (kGlideSeconds * kFs));
const double kControlPole = std::exp (-kControl / (kGlideSeconds * kFs));
const double kOutScale = 1.0 / std::sqrt (static_cast<double> (kLines));

/** While the audio thread is inside process, denormals read and computed as zero: a decaying tail would otherwise
    reach the slow denormal range, and the convolvers' silent-frame shortcut needs exact zeros. */
class FlushToZero
{
public:
#if defined(RM_FTZ_SSE)
    FlushToZero() noexcept : saved (_mm_getcsr()) { _mm_setcsr (saved | 0x8040u); }   // FTZ and DAZ
    ~FlushToZero() { _mm_setcsr (saved); }

private:
    unsigned saved;
#elif defined(__aarch64__) && defined(__GNUC__)
    FlushToZero() noexcept
    {
        __asm__ __volatile__ ("mrs %0, fpcr" : "=r"(saved));
        __asm__ __volatile__ ("msr fpcr, %0" : : "r"(saved | (std::uint64_t { 1 } << 24)));   // FZ
    }
    ~FlushToZero() { __asm__ __volatile__ ("msr fpcr, %0" : : "r"(saved)); }

private:
    std::uint64_t saved;
#endif
};

bool finite (const Params& p, double width)
{
    const auto ok = [] (double v) { return std::isfinite (v); };
    const auto all = [&] (const auto& a) { return std::all_of (a.begin(), a.end(), ok); };
    return all (p.inGains) && all (p.outGains) && all (p.rt60) && all (p.toneDb) && all (p.diffusion) && all (p.directEqDb)
           && all (p.eq3Db) && ok (p.direct) && ok (p.size) && ok (p.predelay) && ok (p.directDamping) && ok (p.erOnsetMs)
           && ok (p.erLevelDb) && ok (p.erDecayMs) && ok (p.roomVolumeM3) && ok (p.erDamping) && ok (p.edgeHz) && ok (width)
           && all (p.lineScale);
}

/** The controls' ranges where the engine's buffers or stability depend on them; elsewhere limits far outside any
    control that keep every design finite (the model's own ranges sit well inside). */
Params clamped (Params p)
{
    for (auto& t : p.rt60)
        t = std::clamp (t, Processor::kMinRt60, Processor::kMaxRt60);   // longer would approach a lossless loop
    p.size = std::clamp (p.size, Processor::kMinSize, Processor::kMaxSize);
    for (auto& s : p.lineScale)
        s = std::clamp (s, 0.05, 20.0);   // delayLengths keeps each line within kMin/kMaxDelaySamples
    p.predelay = std::clamp (p.predelay, 0.0, tables::kPredelayMax);
    const auto db = [] (auto& a) {
        for (auto& v : a)
            v = std::clamp (v, -60.0, 60.0);
    };
    db (p.toneDb);
    db (p.directEqDb);
    db (p.eq3Db);
    p.erLevelDb = std::clamp (p.erLevelDb, -120.0, 40.0);
    p.directDamping = std::clamp (p.directDamping, 0.0, 0.999);   // one-pole coefficients below 1
    p.erDamping = std::clamp (p.erDamping, 0.0, 0.999);
    p.erDecayMs = std::max (p.erDecayMs, 0.1);
    p.roomVolumeM3 = std::max (p.roomVolumeM3, 1.0);
    return p;
}

/** sigma_i c_i with the +-1 pattern sigma minimising |sum_i sigma_i c_i^2|: the side channel is then uncorrelated
    with the model's output when the lines carry uncorrelated signals of equal power. sigma_0 = +1, since a pattern
    and its negation tie. */
std::array<double, kLines> sideGains (const std::array<double, kLines>& c)
{
    const auto sign = [] (int pattern, std::size_t i) { return i > 0 && ((pattern >> (i - 1)) & 1) != 0 ? -1.0 : 1.0; };
    auto best = 0;
    auto bestSum = std::numeric_limits<double>::infinity();
    for (int pattern = 0; pattern < (1 << (kLines - 1)); ++pattern)
    {
        double sum = 0.0;
        for (std::size_t i = 0; i < kLines; ++i)
            sum += sign (pattern, i) * c[i] * c[i];
        if (std::abs (sum) < bestSum)
        {
            bestSum = std::abs (sum);
            best = pattern;
        }
    }
    std::array<double, kLines> s {};
    for (std::size_t i = 0; i < kLines; ++i)
        s[i] = sign (best, i) * c[i];
    return s;
}

bool near (double v, double target) { return std::abs (v - target) <= kSettle * std::max (1.0, std::abs (target)); }

template <std::size_t N>
bool glide (std::array<double, N>& v, const std::array<double, N>& target, double pole)
{
    bool moving = false;
    for (std::size_t k = 0; k < N; ++k)
    {
        v[k] = target[k] + (v[k] - target[k]) * pole;
        moving = moving || ! near (v[k], target[k]);
    }
    return moving;
}

template <std::size_t N>
bool settled (const std::array<double, N>& v, const std::array<double, N>& target)
{
    for (std::size_t k = 0; k < N; ++k)
        if (! near (v[k], target[k]))
            return false;
    return true;
}
} // namespace

std::vector<double> realtimeOutputFir (const Params& p)
{
    auto h = outputFir (p);
    double total = 0.0;
    for (const auto v : h)
        total += v * v;
    // Drop taps from the end while what is dropped stays below -90 dB of the total.
    auto n = h.size();
    for (double dropped = 0.0; n > 0; --n)
    {
        dropped += h[n - 1] * h[n - 1];
        if (dropped > 1e-9 * total)
            break;
    }
    const auto block = static_cast<std::size_t> (kBlock);
    h.resize (std::clamp ((n + block - 1) / block * block, block, static_cast<std::size_t> (kOutputTaps)));
    return h;
}

struct Processor::Set
{
    Params params;   // targets, clamped
    Options options;
    double width = 0.0;
    double directPath = 1.0;   // 1: the model's direct sound; 0: none (the host's dry signal takes its place)
    int predelay = 0, extraPredelay = 0;
    std::array<double, kLines> sideGains {};   // sigma_i c_i
    std::array<double, kLines> rest {};        // where each line settles: d0 * Size, rounded unless the allpass realises it
    std::shared_ptr<const dsp::ConvolverFilter> direct, early, earlySide, output;
};

struct Processor::Line
{
    std::vector<double> buffer;
    double position = 0.0;   // the read delay in samples
    bool integral = true;    // position is a whole number of samples
    SectionBank sections {};
    std::array<dsp::BiquadState, kSections> state {};

    // First-order Thiran allpass realising a fractional resting delay: thiranDelay whole samples, then the allpass.
    int thiranDelay = 0;
    double thiranCoefficient = 0.0, thiranState = 0.0, thiranMix = 0.0;
    bool thiranOn = false, thiranHeld = false;   // held: the allpass matches the line's position
};

/** The message thread's latest FIRs, reused while their knobs do not change. */
struct Processor::Designs
{
    Params params;
    std::shared_ptr<const dsp::ConvolverFilter> direct, early, earlySide, output;
};

Processor::Processor() : designs (std::make_unique<Designs>()) {}

Processor::~Processor()
{
    delete pending.exchange (nullptr);
    delete retired.exchange (nullptr);
    delete current;
    delete previous;
}

void Processor::prepare (int maxBlock)
{
    maxChunk = std::max (1, maxBlock);
    input.assign (kInputSize, 0.0f);
    inputWrite = 0;
    directTap = reverbTap = {};
    lines.assign (kLines, Line {});
    for (auto& l : lines)
        l.buffer.assign (kLineSize, 0.0);
    lineWrite = 0;
    toneMid = toneSide = {};
    phase = 0;

    direct.prepare (tables::kErLen, kBlock);
    early.prepare (tables::kErLen, kBlock);
    earlySide.prepare (tables::kErLen, kBlock);
    outputMid.prepare (kOutputTaps, kBlock);
    outputSide.prepare (kOutputTaps, kBlock);
    for (auto* v : { &xDirect, &xReverb, &yDirect, &yEarly, &yEarlySide, &mid, &side, &sideOut })
        v->assign (static_cast<std::size_t> (maxChunk), 0.0f);

    // Start again from the last parameters (unless newer ones wait), without gliding.
    delete previous;
    previous = nullptr;
    delete retired.exchange (nullptr);
    if (current != nullptr)
    {
        Set* none = nullptr;
        if (! pending.compare_exchange_strong (none, current))
            delete current;
        current = nullptr;
    }
}

void Processor::setParams (const Params& given, const Options& options, double width, int extraPredelaySamples,
                           bool modelDirect)
{
    if (! finite (given, width))
        return;

    auto set = std::make_unique<Set>();
    set->params = clamped (given);
    const auto& p = set->params;
    set->options = options;
    set->width = std::clamp (width, 0.0, 1.0);
    set->directPath = modelDirect ? 1.0 : 0.0;
    set->predelay = static_cast<int> (std::nearbyint (p.predelay));   // half to even, as the model
    set->extraPredelay = std::clamp (extraPredelaySamples, 0, kMaxExtraPredelay);
    set->sideGains = sideGains (p.outGains);
    set->rest = delayLengths (p, options.roundDelays);

    // The direct FIR is designed at unit gain, the gain a smoothed scalar on its output, so moving it needs no new
    // design. The early reflections are designed at the target direct gain, as the offline render does: their level
    // is set relative to it, and the Direct control moves both, so a Direct step leaves them unchanged. (Scaling them
    // by the gliding gain instead made a -30 dB Direct step swell them by up to 29 dB for the length of the glide.)
    auto& d = *designs;
    const auto fresh = d.output == nullptr;
    auto unit = p;
    unit.direct = 1.0;
    if (fresh || p.directDamping != d.params.directDamping || p.directEqDb != d.params.directEqDb)
        d.direct = std::make_shared<const dsp::ConvolverFilter> (directFir (unit), kBlock);
    if (fresh || p.direct != d.params.direct || p.erOnsetMs != d.params.erOnsetMs || p.erLevelDb != d.params.erLevelDb
        || p.erDecayMs != d.params.erDecayMs || p.roomVolumeM3 != d.params.roomVolumeM3 || p.erDamping != d.params.erDamping)
    {
        d.early = std::make_shared<const dsp::ConvolverFilter> (earlyFir (p, 0), kBlock);
        d.earlySide = std::make_shared<const dsp::ConvolverFilter> (earlyFir (p, 1), kBlock);
    }
    if (fresh || p.eq3Db != d.params.eq3Db || p.edgeHz != d.params.edgeHz)
        d.output = std::make_shared<const dsp::ConvolverFilter> (realtimeOutputFir (p), kBlock);
    d.params = p;
    set->direct = d.direct;
    set->early = d.early;
    set->earlySide = d.earlySide;
    set->output = d.output;
    publish (std::move (set));
}

void Processor::publish (std::unique_ptr<Set> set)
{
    delete pending.exchange (set.release(), std::memory_order_acq_rel);   // a set the audio thread never took
    delete retired.exchange (nullptr, std::memory_order_acq_rel);
}

void Processor::apply (const Set& s, bool snap) noexcept
{
    // A filter equal to the current one is no change; the others cross-fade over the next block.
    direct.setFilter (s.direct.get());
    early.setFilter (s.early.get());
    earlySide.setFilter (s.earlySide.get());
    outputMid.setFilter (s.output.get());
    outputSide.setFilter (s.output.get());
    gainsMoving = slowMoving = sizeMoving = redesign = true;
    if (! snap)
        return;

    // The first set after prepare: no history to glide from.
    const auto& p = s.params;
    now.in = p.inGains;
    now.out = p.outGains;
    now.side = s.sideGains;
    now.direct = p.direct;
    now.directPath = s.directPath;
    now.width = s.width;
    now.rt60 = p.rt60;
    now.tone = p.toneDb;
    now.diffusion = p.diffusion;
    now.size = p.size;
    for (std::size_t i = 0; i < kLines; ++i)
    {
        auto& l = lines[i];
        l.position = s.rest[i];
        l.integral = l.position == std::floor (l.position);
        if (! l.integral)
        {
            startThiran (l);
            l.thiranMix = 1.0;
        }
    }
    directTap = { s.predelay, s.predelay, 0 };
    reverbTap = { s.predelay + s.extraPredelay, s.predelay + s.extraPredelay, 0 };
    controlTick();
}

void Processor::blockBoundary() noexcept
{
    if (previous != nullptr)
    {
        // Convolver fades last one block, so the previous set's FIRs went out of use with the block that just ended.
        if (! (direct.idle() && early.idle() && earlySide.idle() && outputMid.idle() && outputSide.idle())
            || retired.load (std::memory_order_acquire) != nullptr)   // setParams has not collected the last one yet
            return;
        retired.store (previous, std::memory_order_release);
        previous = nullptr;
    }
    if (pending.load (std::memory_order_relaxed) == nullptr)
        return;
    if (auto* next = pending.exchange (nullptr, std::memory_order_acq_rel))
    {
        previous = current;
        current = next;
        apply (*current, false);
    }
}

void Processor::controlTick() noexcept
{
    const auto& s = *current;
    const auto& p = s.params;
    if (slowMoving)
    {
        slowMoving = glide (now.rt60, p.rt60, kControlPole);
        slowMoving = glide (now.tone, p.toneDb, kControlPole) || slowMoving;
        slowMoving = glide (now.diffusion, p.diffusion, kControlPole) || slowMoving;
        if (! slowMoving)
        {
            now.rt60 = p.rt60;
            now.tone = p.toneDb;
            now.diffusion = p.diffusion;
        }
        toneSections = geqSections (now.tone);
        matrix = kroneckerMatrix (now.diffusion);
        redesign = true;
    }
    if (gainsMoving && settled (now.in, p.inGains) && settled (now.out, p.outGains) && settled (now.side, s.sideGains)
        && near (now.direct, p.direct) && near (now.directPath, s.directPath) && near (now.width, s.width))
    {
        now.in = p.inGains;
        now.out = p.outGains;
        now.side = s.sideGains;
        now.direct = p.direct;
        now.directPath = s.directPath;
        now.width = s.width;
        gainsMoving = false;
    }
    if (! s.options.roundDelays && ! sizeMoving)
        for (auto& l : lines)
            if (! l.integral && ! l.thiranOn)   // a line at rest on a fractional delay hands over to its allpass
                startThiran (l);
    if (redesign)
    {
        for (auto& l : lines)
            l.sections = geqSections (attenuationCommands (now.rt60, l.position, s.options));
        redesign = false;
    }
}

void Processor::stepGains() noexcept
{
    const auto& s = *current;
    const auto& p = s.params;
    const auto pole = kSamplePole;
    for (std::size_t i = 0; i < kLines; ++i)
    {
        now.in[i] = p.inGains[i] + (now.in[i] - p.inGains[i]) * pole;
        now.out[i] = p.outGains[i] + (now.out[i] - p.outGains[i]) * pole;
        now.side[i] = s.sideGains[i] + (now.side[i] - s.sideGains[i]) * pole;
    }
    now.direct = p.direct + (now.direct - p.direct) * pole;
    now.directPath = s.directPath + (now.directPath - s.directPath) * pole;
    now.width = s.width + (now.width - s.width) * pole;
}

void Processor::stepSize() noexcept
{
    const auto& s = *current;
    const auto target = s.params.size;
    if (now.size != target)
    {
        // One-pole glide, rate-limited so that the longest line reads at most kSizeSlew samples per sample off.
        const auto limit = kSizeSlew / tables::kDelays48k[kLines - 1];
        now.size += std::clamp ((target - now.size) * (1.0 - kSamplePole), -limit, limit);
        if (std::abs (target - now.size) <= 1e-9)
            now.size = target;
    }

    auto moving = now.size != target;
    for (std::size_t i = 0; i < kLines; ++i)
    {
        auto& l = lines[i];
        // While Size glides the lines follow it; then each settles on its resting delay (at most half a sample away).
        const auto goal = now.size == target ? s.rest[i]
                                             : std::clamp (tables::kDelays48k[i] * now.size * s.params.lineScale[i],
                                                           kMinDelaySamples, kMaxDelaySamples);
        if (l.position == goal)
            continue;
        moving = true;
        // Within 75 samples of its goal (Size gliding, or settling on the rounded delay) a line moves at kSizeSlew as
        // before; a per-line delay change of hundreds of samples moves faster, so a dragged line follows the hand.
        const auto step = goal - l.position;
        const auto limit = std::max (kSizeSlew, std::min (kLineSlew, std::abs (step) * kLineGlide));
        l.position = std::abs (step) <= limit ? goal : l.position + std::copysign (limit, step);
        l.integral = l.position == std::floor (l.position);
        l.thiranHeld = false;   // an allpass fades out while its line moves
    }
    sizeMoving = moving;
    redesign = true;
}

void Processor::startThiran (Line& l) noexcept
{
    // Whole delay M, then the allpass for D = position - M in [0.5, 1.5): a = (1 - D) / (1 + D).
    l.thiranDelay = static_cast<int> (std::floor (l.position - 0.5));
    const auto frac = l.position - l.thiranDelay;
    const auto a = (1.0 - frac) / (1.0 + frac);
    l.thiranCoefficient = a;

    // Warm start: run the allpass over the history it would have seen, so it joins without a transient.
    double state = 0.0;
    for (int k = kThiranWarmup; k > 0; --k)
    {
        const auto u = l.buffer[static_cast<std::size_t> ((lineWrite - l.thiranDelay - k) & (kLineSize - 1))];
        const auto y = a * u + state;
        state = u - a * y;
    }
    l.thiranState = state;
    l.thiranOn = l.thiranHeld = true;
}

double Processor::readLine (Line& l) noexcept
{
    const auto at = [&] (int delay) { return l.buffer[static_cast<std::size_t> ((lineWrite - delay) & (kLineSize - 1))]; };
    if (l.thiranOn)
    {
        l.thiranMix = std::clamp (l.thiranMix + (l.thiranHeld ? 1.0 : -1.0) / kThiranFade, 0.0, 1.0);
        l.thiranOn = l.thiranMix > 0.0;
    }
    if (! l.thiranOn && l.integral)
        return at (static_cast<int> (l.position));

    auto y = 0.0;
    if (! l.thiranOn || l.thiranMix < 1.0)
    {
        // 6-point Lagrange on the taps m - 2 .. m + 3, for the delay d = 2 + frac from the first: exact on whole
        // samples. 4-point loses 0.23 dB per pass at 8 kHz at half a sample, comparable to a long decay's own loss
        // per pass: while Size swept (test C5c) the 8 kHz octave drifted up to 2.07 dB; 6-point, 1.33 dB with
        // rounded delays and 1.42 dB with Thiran (2026-10-29).
        const auto m = static_cast<int> (std::floor (l.position));
        const auto d = 2.0 + (l.position - m);
        for (int k = 0; k < 6; ++k)
        {
            auto h = 1.0;
            for (int j = 0; j < 6; ++j)
                if (j != k)
                    h *= (d - j) / static_cast<double> (k - j);
            y += h * at (m - 2 + k);
        }
    }
    if (! l.thiranOn)
        return y;

    const auto u = at (l.thiranDelay);
    const auto t = l.thiranCoefficient * u + l.thiranState;
    l.thiranState = u - l.thiranCoefficient * t;
    return y + l.thiranMix * (t - y);
}

float Processor::readTap (Tap& t, int target) noexcept
{
    const auto at = [&] (int delay) { return input[static_cast<std::size_t> ((inputWrite - delay) & (kInputSize - 1))]; };
    if (t.fade == 0 && t.delay != target)
    {
        t.from = t.delay;
        t.delay = target;
        t.fade = kPredelayFade;
    }
    if (t.fade == 0)
        return at (t.delay);
    const auto w = static_cast<float> (kPredelayFade - t.fade + 1) / static_cast<float> (kPredelayFade);
    --t.fade;
    const auto old = at (t.from);
    return old + w * (at (t.delay) - old);
}

void Processor::processChunk (const float* in, float* outL, float* outR, int n) noexcept
{
    const auto& s = *current;
    const auto count = static_cast<std::size_t> (n);

    // Pre-delays: the model's moves everything; the extra one only the early reflections and the late reverb.
    for (std::size_t j = 0; j < count; ++j)
    {
        input[static_cast<std::size_t> (inputWrite)] = in[j];
        xDirect[j] = readTap (directTap, s.predelay);
        xReverb[j] = readTap (reverbTap, s.predelay + s.extraPredelay);
        inputWrite = (inputWrite + 1) & (kInputSize - 1);
    }
    direct.process (xDirect.data(), yDirect.data(), n);
    early.process (xReverb.data(), yEarly.data(), n);
    earlySide.process (xReverb.data(), yEarlySide.data(), n);

    const auto tone = [this] (std::array<dsp::BiquadState, kSections>& state, double v) {
        for (std::size_t k = 0; k < kSections; ++k)
            v = state[k].tick (toneSections[k], v);
        return v;
    };
    std::array<double, kLines> outs {};
    for (std::size_t j = 0; j < count; ++j)
    {
        if ((phase + static_cast<int> (j)) % kControl == 0)
            controlTick();
        if (gainsMoving)
            stepGains();
        if (sizeMoving)
            stepSize();

        // The loop as in loopImpulse: each line read through its decay filters, the output taken there, the matrix
        // feeding the lines back.
        const auto x = static_cast<double> (xReverb[j]);
        double fMid = 0.0, fSide = 0.0;
        for (std::size_t i = 0; i < kLines; ++i)
        {
            auto& l = lines[i];
            auto w = readLine (l);
            for (std::size_t k = 0; k < kSections; ++k)
                w = l.state[k].tick (l.sections[k], w);
            outs[i] = w;
            fMid += now.out[i] * w;
            fSide += now.side[i] * w;
        }
        for (std::size_t i = 0; i < kLines; ++i)
        {
            auto v = now.in[i] * x;
            for (std::size_t k = 0; k < kLines; ++k)
                v += matrix[i][k] * outs[k];
            lines[i].buffer[static_cast<std::size_t> (lineWrite)] = v;
        }
        lineWrite = (lineWrite + 1) & (kLineSize - 1);

        const auto late = tone (toneMid, fMid * kOutScale + yEarly[j]);
        const auto lateSide = tone (toneSide, fSide * kOutScale + yEarlySide[j]);
        const auto r = 1.0 / std::sqrt (1.0 + now.width * now.width);
        mid[j] = static_cast<float> (now.directPath * now.direct * yDirect[j] + r * late);
        side[j] = static_cast<float> (now.width * r * lateSide);
    }

    outputMid.process (mid.data(), outL, n);
    outputSide.process (side.data(), sideOut.data(), n);
    for (std::size_t j = 0; j < count; ++j)
    {
        const auto m = outL[j], d = sideOut[j];
        outL[j] = m + d;
        outR[j] = m - d;
    }
}

void Processor::process (const float* in, float* outL, float* outR, int n) noexcept
{
    const FlushToZero ftz;
    if (maxChunk == 0)   // before prepare: no buffers yet
    {
        std::fill_n (outL, n, 0.0f);
        std::fill_n (outR, n, 0.0f);
        return;
    }
    if (current == nullptr)
    {
        current = pending.exchange (nullptr, std::memory_order_acq_rel);
        if (current == nullptr)
        {
            std::fill_n (outL, n, 0.0f);
            std::fill_n (outR, n, 0.0f);
            return;
        }
        apply (*current, true);
    }

    for (int done = 0; done < n;)
    {
        if (phase == 0)
            blockBoundary();
        auto m = std::min (n - done, maxChunk);
        if (previous != nullptr || pending.load (std::memory_order_relaxed) != nullptr)
            m = std::min (m, kBlock - phase);   // something waits for the next block boundary
        processChunk (in + done, outL + done, outR + done, m);
        done += m;
        phase = (phase + m) % kBlock;
    }
}
} // namespace roommatch::fdnb
