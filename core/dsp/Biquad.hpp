#pragma once

namespace roommatch::dsp
{
/** Normalised second-order section (a0 = 1). */
struct Sos
{
    double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;
};

/** Transposed direct form II state, double precision: the decay filters sit inside the feedback loop,
    where float32 coefficients would mis-set the low shelves' DC gain. */
struct BiquadState
{
    double z1 = 0.0, z2 = 0.0;

    double tick (const Sos& s, double x) noexcept
    {
        const auto y = s.b0 * x + z1;
        z1 = s.b1 * x - s.a1 * y + z2;
        z2 = s.b2 * x - s.a2 * y;
        return y;
    }

    void reset() noexcept { z1 = z2 = 0.0; }
};
} // namespace roommatch::dsp
