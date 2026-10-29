#include "dsp/Convolver.hpp"

#include <algorithm>
#include <cstddef>
#include <new>
#include <stdexcept>

#include "../../external/pffft/pffft.h"

namespace roommatch::dsp
{
namespace
{
AlignedFloats allocate (std::size_t n)
{
    auto* p = static_cast<float*> (pffft_aligned_malloc (n * sizeof (float)));
    if (p == nullptr)
        throw std::bad_alloc();
    std::fill_n (p, n, 0.0f);
    return AlignedFloats (p);
}

void checkBlock (int block)
{
    // pffft's real transforms need a multiple of 32 made of the factors 2, 3 and 5.
    auto n = block / 16;
    for (const int f : { 2, 3, 5 })
        while (n > 0 && n % f == 0)
            n /= f;
    if (block < 16 || block % 16 != 0 || n != 1)
        throw std::invalid_argument ("Convolver: block must be 16 * 2^a 3^b 5^c");
}

PFFFT_Setup* newSetup (int fftSize)
{
    auto* s = pffft_new_setup (fftSize, PFFFT_REAL);
    if (s == nullptr)
        throw std::bad_alloc();
    return s;
}

/** Eight running sums: compilers map them onto SIMD registers, and short chains round less than one long sum.
    n is a multiple of 8. */
float dot (const float* a, const float* b, int n) noexcept
{
    float s[8] {};
    for (int i = 0; i < n; i += 8)
        for (int k = 0; k < 8; ++k)
            s[k] += a[i + k] * b[i + k];
    return ((s[0] + s[4]) + (s[1] + s[5])) + ((s[2] + s[6]) + (s[3] + s[7]));
}
} // namespace

void AlignedFree::operator() (float* p) const noexcept { pffft_aligned_free (p); }

ConvolverFilter::ConvolverFilter (const std::vector<double>& taps, int block)
    : blockSize (block), numPartitions (0)
{
    checkBlock (block);
    const auto b = static_cast<std::size_t> (block);
    const auto length = static_cast<int> (taps.size());
    numPartitions = length > block ? (length - 1) / block : 0;

    headReversed = allocate (b);
    for (std::size_t i = 0; i < b && i < taps.size(); ++i)
        headReversed[b - 1 - i] = static_cast<float> (taps[i]);

    const auto fft = 2 * b;
    spectra = allocate (std::max<std::size_t> (1, static_cast<std::size_t> (numPartitions) * fft));
    auto* setup = newSetup (static_cast<int> (fft));
    auto frame = allocate (fft), work = allocate (fft);
    const auto scale = 1.0f / static_cast<float> (fft);   // pffft's inverse transform is unscaled
    for (std::size_t p = 0; p < static_cast<std::size_t> (numPartitions); ++p)
    {
        std::fill_n (frame.get(), fft, 0.0f);
        for (std::size_t i = 0; i < b; ++i)
            if (const auto t = b * (p + 1) + i; t < taps.size())
                frame[i] = static_cast<float> (taps[t]);
        auto* out = spectra.get() + p * fft;
        pffft_transform (setup, frame.get(), out, work.get(), PFFFT_FORWARD);
        for (std::size_t i = 0; i < fft; ++i)
            out[i] *= scale;
    }
    pffft_destroy_setup (setup);
}

Convolver::Convolver() = default;

Convolver::~Convolver()
{
    if (setup != nullptr)
        pffft_destroy_setup (setup);
}

void Convolver::prepare (int maxTaps, int block)
{
    checkBlock (block);
    if (setup != nullptr && fftSize != 2 * block)
    {
        pffft_destroy_setup (setup);
        setup = nullptr;
    }
    if (setup == nullptr)
        setup = newSetup (2 * block);

    blockSize = block;
    fftSize = 2 * block;
    capacity = std::max (1, (maxTaps - 1) / block);   // partitions after the direct-form head
    const auto fft = static_cast<std::size_t> (fftSize);
    history = allocate (fft);
    spectra = allocate (static_cast<std::size_t> (capacity) * fft);
    work = allocate (fft);
    accumulator = allocate (fft);
    tailCurrent = allocate (static_cast<std::size_t> (block));
    tailOld = allocate (static_cast<std::size_t> (block));
    reset();
}

void Convolver::reset() noexcept
{
    const auto fft = static_cast<std::size_t> (fftSize);
    std::fill_n (history.get(), fft, 0.0f);
    std::fill_n (spectra.get(), static_cast<std::size_t> (capacity) * fft, 0.0f);
    position = 0;
    newest = 0;
    silentBlocks = capacity;
    blockHasSignal = previousHadSignal = false;
    current = old = pending = nullptr;
    hasPending = false;
}

bool Convolver::setFilter (const ConvolverFilter* filter) noexcept
{
    if (filter != nullptr && (filter->blockSize != blockSize || filter->numPartitions > capacity))
        return false;
    pending = filter;
    hasPending = filter != current;
    return true;
}

void Convolver::tail (const ConvolverFilter& filter, float* out) noexcept
{
    const auto b = static_cast<std::size_t> (blockSize);
    if (silentBlocks >= filter.numPartitions)   // every frame this filter reaches is zero
    {
        std::fill_n (out, b, 0.0f);
        return;
    }

    const auto fft = static_cast<std::size_t> (fftSize);
    std::fill_n (accumulator.get(), fft, 0.0f);
    for (int p = silentBlocks; p < filter.numPartitions; ++p)
    {
        const auto slot = static_cast<std::size_t> ((newest - p + capacity) % capacity);
        pffft_zconvolve_accumulate (setup, spectra.get() + slot * fft, filter.spectra.get() + static_cast<std::size_t> (p) * fft,
                                    accumulator.get(), 1.0f);
    }
    pffft_transform (setup, accumulator.get(), accumulator.get(), work.get(), PFFFT_BACKWARD);
    std::copy_n (accumulator.get() + b, b, out);   // overlap-save: the second half is the valid output
}

void Convolver::startBlock() noexcept
{
    // The block that just ended joins the frequency-domain history as one overlap-save frame with the block
    // before it, so the frame is zero only when both blocks were.
    const auto fft = static_cast<std::size_t> (fftSize);
    newest = (newest + 1) % capacity;
    auto* slot = spectra.get() + static_cast<std::size_t> (newest) * fft;
    if (blockHasSignal || previousHadSignal)
    {
        pffft_transform (setup, history.get(), slot, work.get(), PFFFT_FORWARD);
        silentBlocks = 0;
    }
    else
    {
        std::fill_n (slot, fft, 0.0f);
        silentBlocks = std::min (silentBlocks + 1, capacity);
    }
    previousHadSignal = blockHasSignal;
    blockHasSignal = false;

    if (hasPending)
    {
        old = current;   // stays null when there was no filter: nothing to fade from
        current = pending;
        hasPending = false;
    }
    if (current != nullptr)
        tail (*current, tailCurrent.get());
    if (old != nullptr)
        tail (*old, tailOld.get());

    const auto b = static_cast<std::size_t> (blockSize);
    std::copy_n (history.get() + b, b, history.get());
}

void Convolver::process (const float* in, float* out, int n) noexcept
{
    const auto b = blockSize;
    for (int i = 0; i < n; ++i)
    {
        if (position == 0)
            startBlock();

        const auto x = in[i];
        const auto at = static_cast<std::size_t> (position);
        history[static_cast<std::size_t> (b) + at] = x;
        blockHasSignal = blockHasSignal || x != 0.0f;

        // The direct-form head, sum_m h[m] x[n - m] for m < block, reads the input from n - block + 1 to n.
        const auto* recent = history.get() + at + 1;
        auto y = current == nullptr ? 0.0f : tailCurrent[at] + dot (current->headReversed.get(), recent, b);
        if (old != nullptr)
        {
            const auto faded = tailOld[at] + dot (old->headReversed.get(), recent, b);
            const auto a = static_cast<float> (position + 1) / static_cast<float> (b);
            y = faded + a * (y - faded);
        }
        out[i] = y;

        if (++position == b)
        {
            position = 0;
            old = nullptr;   // the fade ends with its block
        }
    }
}
} // namespace roommatch::dsp
