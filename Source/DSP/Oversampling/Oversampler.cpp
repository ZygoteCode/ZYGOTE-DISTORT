#include "DSP/Oversampling/Oversampler.h"

#include "DSP/Core/MathUtils.h"

#include <algorithm>
#include <cmath>

namespace zygote::distort::dsp
{
namespace
{
    /** Modified Bessel function of the first kind, order 0 (power series). */
    double besselI0 (double x)
    {
        double sum = 1.0, term = 1.0;
        const double q = 0.25 * x * x;
        for (int k = 1; k < 64; ++k)
        {
            term *= q / ((double) k * (double) k);
            sum += term;
            if (term < 1.0e-17 * sum)
                break;
        }
        return sum;
    }
} // namespace

std::vector<double> designHalfBand (int p, double attenuationDb)
{
    const int n = 4 * p + 1;
    const int c = 2 * p;
    const double a = std::max (attenuationDb, 21.0);
    const double beta = a > 50.0 ? 0.1102 * (a - 8.7) : 0.5842 * std::pow (a - 21.0, 0.4) + 0.07886 * (a - 21.0);
    const double i0b = besselI0 (beta);
    std::vector<double> h ((std::size_t) n, 0.0);
    double oddSum = 0.0;
    for (int i = 0; i < n; ++i)
    {
        const int m = i - c;
        if (m == 0)
        {
            h[(std::size_t) i] = 0.5;
            continue;
        }
        if (m % 2 == 0)
            continue; // exact zeros of the half-band
        const double x = 0.5 * (double) m;
        const double sinc = std::sin (kPi * x) / (kPi * x);
        const double r = (double) m / (double) c;
        const double w = besselI0 (beta * std::sqrt (std::max (0.0, 1.0 - r * r))) / i0b;
        h[(std::size_t) i] = 0.5 * sinc * w;
        oddSum += h[(std::size_t) i];
    }
    for (int i = 0; i < n; ++i)
        if ((i - c) % 2 != 0)
            h[(std::size_t) i] *= 0.5 / oddSum;
    return h;
}

//==================================================================================================
void HalfBandStage::prepare (int pp, double attenuationDb)
{
    p = std::max (1, pp);
    const auto h = designHalfBand (p, attenuationDb);
    pairTaps.assign ((std::size_t) p, 0.0);
    for (int k = 0; k < p; ++k)
        pairTaps[(std::size_t) k] = h[(std::size_t) (2 * k + 1)];
    upHist.prepare (2 * p);
    downEven.prepare (p + 1);
    downOdd.prepare (2 * p);
}

void HalfBandStage::reset() noexcept
{
    upHist.reset();
    downEven.reset();
    downOdd.reset();
}

void HalfBandStage::upsample (const double* in, double* out, int n) noexcept
{
    // y[2n] = x[n - p];  y[2n+1] = 2 sum_k h[2k+1] (x[n-k] + x[n-2p+1+k])
    const double* taps = pairTaps.data();
    for (int i = 0; i < n; ++i)
    {
        upHist.push (in[i]);
        const double* w = upHist.window(); // w[2p-1] = x[n], w[0] = x[n-2p+1]
        double acc = 0.0;
        for (int k = 0; k < p; ++k)
            acc += taps[k] * (w[2 * p - 1 - k] + w[k]);
        out[2 * i] = w[p - 1];
        out[2 * i + 1] = 2.0 * acc;
    }
}

void HalfBandStage::downsample (const double* in, double* out, int n) noexcept
{
    // y[m] = 0.5 e[m-p] + sum_k h[2k+1] (o[m-1-k] + o[m-2p+k]),  e[m] = v[2m], o[m] = v[2m+1]
    const double* taps = pairTaps.data();
    for (int i = 0; i < n; ++i)
    {
        downEven.push (in[2 * i]);
        const double* we = downEven.window(); // we[p] = e[m], we[0] = e[m-p]
        const double* wo = downOdd.window();  // wo[2p-1] = o[m-1], wo[0] = o[m-2p]
        double acc = 0.0;
        for (int k = 0; k < p; ++k)
            acc += taps[k] * (wo[2 * p - 1 - k] + wo[k]);
        out[i] = 0.5 * we[0] + acc;
        downOdd.push (in[2 * i + 1]);
    }
}

//==================================================================================================
Oversampler::StageSpec Oversampler::specFor (int s, OversamplingQuality q) noexcept
{
    // Stage s (0-based) runs between 2^s fs and 2^(s+1) fs. Its centre c = 2p must be a multiple
    // of 2^s so the up+down latency c / 2^s is an integer number of base samples. Transition
    // bands: see docs/DSP_MATHEMATICS.md 3.2 (later stages only need to reject images that lie
    // above (2^s - 0.55) fs, which leaves a wide transition and allows short filters).
    if (q == OversamplingQuality::LowLatency)
    {
        static constexpr StageSpec specs[kMaxStages] = { { 12, 70.0 }, { 4, 70.0 }, { 4, 70.0 }, { 4, 70.0 }, { 8, 70.0 } };
        return specs[std::clamp (s, 0, kMaxStages - 1)];
    }
    static constexpr StageSpec specs[kMaxStages] = { { 32, 100.0 }, { 8, 100.0 }, { 6, 100.0 }, { 4, 100.0 }, { 8, 100.0 } };
    return specs[std::clamp (s, 0, kMaxStages - 1)];
}

int Oversampler::latencyFor (int st, OversamplingQuality q) noexcept
{
    int total = 0;
    for (int s = 0; s < std::clamp (st, 0, kMaxStages); ++s)
        total += (2 * specFor (s, q).p) >> s; // c_s / 2^s
    return total;
}

void Oversampler::prepare (int maxBlockSize)
{
    maxBlock = std::max (1, maxBlockSize);
    for (int q = 0; q < (int) OversamplingQuality::Count; ++q)
        for (int s = 0; s < kMaxStages; ++s)
        {
            const auto spec = specFor (s, (OversamplingQuality) q);
            up[(std::size_t) q][(std::size_t) s].prepare (spec.p, spec.attenuationDb);
            down[(std::size_t) q][(std::size_t) s].prepare (spec.p, spec.attenuationDb);
        }
    const auto big = (std::size_t) (maxBlock << kMaxStages);
    bufA.assign (big, 0.0);
    bufB.assign (big, 0.0);
    bufDown.assign (big, 0.0);
}

void Oversampler::reset() noexcept
{
    for (auto& qq : up)
        for (auto& st : qq)
            st.reset();
    for (auto& qq : down)
        for (auto& st : qq)
            st.reset();
}

void Oversampler::configure (int st, OversamplingQuality q) noexcept
{
    stages = std::clamp (st, 0, kMaxStages);
    quality = q;
    reset();
}

int Oversampler::getLatency() const noexcept { return latencyFor (stages, quality); }

double* Oversampler::upsample (const double* in, int n) noexcept
{
    if (stages == 0)
    {
        std::copy (in, in + n, bufA.begin());
        return bufA.data();
    }
    auto& st = up[(std::size_t) quality];
    const double* src = in;
    double* dst = bufA.data();
    int len = n;
    for (int s = 0; s < stages; ++s)
    {
        st[(std::size_t) s].upsample (src, dst, len);
        len *= 2;
        src = dst;
        dst = (dst == bufA.data()) ? bufB.data() : bufA.data();
    }
    return const_cast<double*> (src);
}

void Oversampler::downsample (const double* in, double* out, int n) noexcept
{
    if (stages == 0)
    {
        std::copy (in, in + n, out);
        return;
    }
    auto& st = down[(std::size_t) quality];
    int len = n << stages;
    const double* src = in;
    for (int s = stages - 1; s >= 0; --s)
    {
        len /= 2;
        double* dst = (s == 0) ? out : (src == bufDown.data() ? bufB.data() : bufDown.data());
        st[(std::size_t) s].downsample (src, dst, len);
        src = dst;
    }
}

} // namespace zygote::distort::dsp
