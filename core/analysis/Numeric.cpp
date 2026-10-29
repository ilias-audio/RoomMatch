#include "analysis/Numeric.hpp"

#include <algorithm>
#include <cmath>

// Clang contracts a * b + c into one fused multiply-add by default, which rounds differently from the
// references (GCC in ISO mode, and MSVC, do not contract).
#if defined(__clang__)
#pragma clang fp contract(off)
#endif

namespace roommatch::analysis
{
namespace
{
double pairwise (const double* a, std::size_t n)
{
    if (n < 8)
    {
        double res = 0.0;
        for (std::size_t i = 0; i < n; ++i)
            res += a[i];
        return res;
    }
    if (n <= 128)
    {
        double r[8];
        for (std::size_t k = 0; k < 8; ++k)
            r[k] = a[k];
        std::size_t i = 8;
        for (; i < n - n % 8; i += 8)
            for (std::size_t k = 0; k < 8; ++k)
                r[k] += a[i + k];
        auto res = ((r[0] + r[1]) + (r[2] + r[3])) + ((r[4] + r[5]) + (r[6] + r[7]));
        for (; i < n; ++i)
            res += a[i];
        return res;
    }
    auto n2 = n / 2;
    n2 -= n2 % 8;
    return pairwise (a, n2) + pairwise (a + n2, n - n2);
}
} // namespace

double pairwiseSum (std::span<const double> a) { return pairwise (a.data(), a.size()); }

double mean (std::span<const double> a) { return pairwiseSum (a) / static_cast<double> (a.size()); }

Line fitLine (std::span<const double> t, std::span<const double> y)
{
    const auto n = t.size();
    if (n == 0)
        return {};
    if (n == 1)
    {
        const auto d = 1.0 + t[0] * t[0];
        return { y[0] / d, y[0] * t[0] / d };
    }

    double st = 0.0, sy = 0.0;
    for (std::size_t i = 0; i < n; ++i)
    {
        st += t[i];
        sy += y[i];
    }
    const auto tm = st / static_cast<double> (n), ym = sy / static_cast<double> (n);
    double sxx = 0.0, sxy = 0.0;
    for (std::size_t i = 0; i < n; ++i)
    {
        const auto dt = t[i] - tm;
        sxx += dt * dt;
        sxy += dt * (y[i] - ym);
    }
    const auto slope = sxy / sxx;
    return { ym - slope * tm, slope };
}

std::vector<double> sosfilt (std::span<const double[6]> sos, std::span<const double> x)
{
    std::vector<double> z (2 * sos.size(), 0.0);
    std::vector<double> y (x.size());
    for (std::size_t n = 0; n < x.size(); ++n)
    {
        auto cur = x[n];
        for (std::size_t s = 0; s < sos.size(); ++s)
        {
            const auto& c = sos[s];
            const auto out = c[0] * cur + z[2 * s];
            z[2 * s] = c[1] * cur - c[4] * out + z[2 * s + 1];
            z[2 * s + 1] = c[2] * cur - c[5] * out;
            cur = out;
        }
        y[n] = cur;
    }
    return y;
}

std::vector<double> backwardCumsum (std::span<const double> y)
{
    std::vector<double> s (y.size());
    double acc = 0.0;
    for (std::size_t i = y.size(); i-- > 0;)
    {
        acc += y[i];
        s[i] = acc;
    }
    return s;
}

std::size_t nanArgmax (std::span<const double> a)
{
    auto best = a.size();
    for (std::size_t i = 0; i < a.size(); ++i)
        if (! std::isnan (a[i]) && (best == a.size() || a[i] > a[best]))
            best = i;
    return best;
}

std::size_t nanArgmin (std::span<const double> a)
{
    auto best = a.size();
    for (std::size_t i = 0; i < a.size(); ++i)
        if (! std::isnan (a[i]) && (best == a.size() || a[i] < a[best]))
            best = i;
    return best;
}

std::size_t peakIndex (std::span<const double> x, std::size_t count)
{
    std::size_t best = 0;
    for (std::size_t k = 1; k < std::min (count, x.size()); ++k)
        if (std::abs (x[k]) > std::abs (x[best]))
            best = k;
    return best;
}

double rfftHz (std::size_t k, std::size_t n)
{
    return static_cast<double> (k) * (1.0 / (static_cast<double> (n) * (1.0 / kFs)));
}

double power (std::complex<double> z)
{
    const auto a = std::abs (z);
    return a * a;
}

std::size_t searchBin (double edge, std::size_t n, std::size_t count)
{
    std::size_t lo = 0, hi = count;
    while (lo < hi)
        if (const auto mid = (lo + hi) / 2; rfftHz (mid, n) < edge)
            lo = mid + 1;
        else
            hi = mid;
    return lo;
}

std::vector<double> bandSums (std::span<const double> spec, std::size_t n, std::span<const double> centres,
                              double lowRatio, double highRatio)
{
    std::vector<double> out;
    for (const auto c : centres)
    {
        const auto a = searchBin (c * lowRatio, n, spec.size());
        const auto b = std::max (a, searchBin (c * highRatio, n, spec.size()));
        out.push_back (pairwiseSum (spec.subspan (a, b - a)));
    }
    return out;
}
} // namespace roommatch::analysis
