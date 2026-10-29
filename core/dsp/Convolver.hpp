#pragma once

#include <memory>
#include <vector>

struct PFFFT_Setup;

namespace roommatch::dsp
{
/** Float buffer aligned for pffft's SIMD loads. */
struct AlignedFree
{
    void operator() (float*) const noexcept;
};
using AlignedFloats = std::unique_ptr<float[], AlignedFree>;

/** A FIR prepared for Convolver, off the audio thread: its first `block` taps for direct-form convolution and
    the rest as the spectra of `block`-tap partitions. Immutable once built, so one filter can feed several
    convolvers. */
class ConvolverFilter
{
public:
    /** `block`: at least 16 and a multiple of 16, with 2 * block of the form 2^a 3^b 5^c (pffft sizes). */
    explicit ConvolverFilter (const std::vector<double>& taps, int block = 128);

private:
    friend class Convolver;
    int blockSize, numPartitions;
    AlignedFloats headReversed;   // the first `block` taps, last first, zero-padded
    AlignedFloats spectra;        // per partition, 2 * block floats in pffft's internal order, scaled by 1 / (2 block)
};

/** Zero-latency FIR convolution of a mono stream: the first block of taps in direct form, the rest by uniformly
    partitioned overlap-save on a frequency-domain history of the input. Any number of samples per call.

    A new filter takes over at the next block boundary and is cross-faded with the old one over that block; the
    input history is kept, so after the fade the output is the new filter applied to the whole input (no dip in
    the tail). Only process, setFilter and idle run on the audio thread; none of them allocates or locks. */
class Convolver
{
public:
    Convolver();
    ~Convolver();
    Convolver (const Convolver&) = delete;
    Convolver& operator= (const Convolver&) = delete;

    /** Allocates the history for filters of up to `maxTaps` taps cut into `block`-tap partitions and clears it;
        no filter is set. */
    void prepare (int maxTaps, int block = 128);

    /** Clears the input history and drops every filter. */
    void reset() noexcept;

    /** The filter to use from the next block boundary (nullptr: silence). From no filter it starts at once,
        otherwise the two outputs are cross-faded over that block. A filter replaced before its boundary is never
        used. The caller keeps every filter it passed alive until idle(). Returns false, changing nothing, for a
        filter longer than prepare's `maxTaps` or with another block size. */
    bool setFilter (const ConvolverFilter*) noexcept;

    /** True when no change is waiting or fading, so only the last filter set is in use. */
    bool idle() const noexcept { return ! hasPending && old == nullptr; }

    void process (const float* in, float* out, int n) noexcept;

private:
    void startBlock() noexcept;
    void tail (const ConvolverFilter&, float* out) noexcept;

    PFFFT_Setup* setup = nullptr;
    int blockSize = 0, fftSize = 0, capacity = 0;   // capacity: partitions the history holds
    AlignedFloats history;                          // time domain: previous block, then the current one
    AlignedFloats spectra;                          // frequency-domain history, one frame per block, newest at `newest`
    AlignedFloats work, accumulator, tailCurrent, tailOld;
    int position = 0;                               // sample index within the current block
    int newest = 0;
    int silentBlocks = 0;                           // newest frames known to be all zero
    bool blockHasSignal = false, previousHadSignal = false;

    const ConvolverFilter* current = nullptr;
    const ConvolverFilter* old = nullptr;           // fading out during the current block
    const ConvolverFilter* pending = nullptr;
    bool hasPending = false;
};
} // namespace roommatch::dsp
