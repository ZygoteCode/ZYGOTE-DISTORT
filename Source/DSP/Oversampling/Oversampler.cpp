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

    double kaiserBeta (double attenuationDb)
    {
        const double a = std::max (attenuationDb, 21.0);
        return a > 50.0 ? 0.1102 * (a - 8.7) : 0.5842 * std::pow (a - 21.0, 0.4) + 0.07886 * (a - 21.0);
    }

    // Elliptic half-band design in closed form (nome q of the transition, Jacobi series).
    void transitionParameters (double transition, double& k, double& q) noexcept
    {
        k = std::tan ((1.0 - 2.0 * transition) * kPi / 4.0);
        k *= k;
        const double kksqrt = std::pow (1.0 - k * k, 0.25);
        const double e = 0.5 * (1.0 - kksqrt) / (1.0 + kksqrt);
        const double e4 = e * e * e * e;
        q = e * (1.0 + e4 * (2.0 + e4 * (15.0 + 150.0 * e4)));
    }

    double accNumerator (double q, int order, int c) noexcept
    {
        double acc = 0.0;
        double sign = 1.0;
        for (int i = 0; i < 64; ++i)
        {
            const double qp = std::pow (q, (double) (i * (i + 1)));
            acc += qp * std::sin ((double) ((2 * i + 1) * c) * kPi / (double) order) * sign;
            sign = -sign;
            if (qp <= 1.0e-100)
                break;
        }
        return acc;
    }

    double accDenominator (double q, int order, int c) noexcept
    {
        double acc = 0.0;
        double sign = -1.0;
        for (int i = 1; i < 64; ++i)
        {
            const double qp = std::pow (q, (double) (i * i));
            acc += qp * std::cos ((double) (2 * i * c) * kPi / (double) order) * sign;
            sign = -sign;
            if (qp <= 1.0e-100)
                break;
        }
        return acc;
    }

    /** Round trip (up + down) delay of a polyphase IIR stage at low frequencies, low-rate samples:
        the decimator keeps the odd phase, so the linear round trip is A0(z) A1(z), whose sections
        (c + z^-1) / (1 + c z^-1) each delay DC by (1 - c) / (1 + c). */
    double iirRoundTrip (int numCoefs, double transition) noexcept
    {
        double c[OversamplingStage::kMaxIirCoefs] {};
        const int n = std::clamp (numCoefs, 1, OversamplingStage::kMaxIirCoefs);
        designPolyphaseIir (c, n, transition);
        double d = 0.0;
        for (int k = 0; k < n; ++k)
            d += (1.0 - c[k]) / (1.0 + c[k]);
        return d;
    }

    /** One first-order all-pass section: y = (x - y1) c + x1. */
    inline double allPass (double x, double c, double& x1, double& y1) noexcept
    {
        const double y = (x - y1) * c + x1;
        x1 = x;
        y1 = y;
        return y;
    }
} // namespace

//==================================================================================================
std::vector<double> designHalfBand (int p, double attenuationDb)
{
    const int n = 4 * p + 1;
    const int c = 2 * p;
    const double beta = kaiserBeta (attenuationDb);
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

std::vector<double> designLowPass (int length, double cutoff, double attenuationDb)
{
    const int n = std::max (3, length | 1);
    const int c = (n - 1) / 2;
    const double beta = kaiserBeta (attenuationDb);
    const double i0b = besselI0 (beta);
    std::vector<double> h ((std::size_t) n, 0.0);
    double sum = 0.0;
    for (int i = 0; i < n; ++i)
    {
        const double m = (double) (i - c);
        const double x = 2.0 * cutoff * m;
        const double sinc = i == c ? 1.0 : std::sin (kPi * x) / (kPi * x);
        const double r = m / (double) c;
        const double w = besselI0 (beta * std::sqrt (std::max (0.0, 1.0 - r * r))) / i0b;
        h[(std::size_t) i] = 2.0 * cutoff * sinc * w;
        sum += h[(std::size_t) i];
    }
    for (auto& v : h)
        v /= sum;
    return h;
}

void designPolyphaseIir (double* coefs, int numCoefs, double transition) noexcept
{
    double k = 0.0, q = 0.0;
    transitionParameters (transition, k, q);
    const int order = 2 * numCoefs + 1;
    for (int index = 0; index < numCoefs; ++index)
    {
        const int c = index + 1;
        const double num = accNumerator (q, order, c) * std::pow (q, 0.25);
        const double den = accDenominator (q, order, c) + 0.5;
        const double ww = num / den;
        const double wwsq = ww * ww;
        const double x = std::sqrt ((1.0 - wwsq * k) * (1.0 - wwsq / k)) / (1.0 + wwsq);
        coefs[index] = (1.0 - x) / (1.0 + x);
    }
}

double polyphaseIirAttenuation (int numCoefs, double transition) noexcept
{
    double k = 0.0, q = 0.0;
    transitionParameters (transition, k, q);
    const int order = 2 * numCoefs + 1;
    const double a = 4.0 * std::exp ((double) order * 0.5 * std::log (q));
    return -10.0 * std::log10 (a / (1.0 + a));
}

//==================================================================================================
void OversamplingScratch::prepare (int maxSamples, int maxHistory)
{
    const auto size = (std::size_t) (maxSamples + maxHistory + 2 * fir::kPadding);
    x.assign (size, 0.0);
    o.assign (size, 0.0);
    y1.assign (size, 0.0);
    y2.assign (size, 0.0);
}

void OversamplingStage::allocateHistories()
{
    for (auto& st : stream)
    {
        st.upHist.assign ((std::size_t) std::max (1, upLen), 0.0);
        st.evenHist.assign ((std::size_t) std::max (1, evenLen), 0.0);
        st.oddHist.assign ((std::size_t) std::max (1, oddLen), 0.0);
    }
}

void OversamplingStage::prepareHalfBand (int pp, double attenuationDb)
{
    kind = Kind::HalfBand;
    p = std::max (1, pp);
    const auto h = designHalfBand (p, attenuationDb);
    tapsA.assign ((std::size_t) (2 * p), 0.0);
    for (int j = 0; j < 2 * p; ++j)
        tapsA[(std::size_t) j] = h[(std::size_t) (2 * j + 1)]; // symmetric: also the oldest-first order
    upLen = 2 * p - 1;
    evenLen = p;
    oddLen = 2 * p;
    allocateHistories();
    roundTrip = 2.0 * p; // 2p high-rate samples each way
    reset();
}

void OversamplingStage::prepareLowPass (int length, double cutoff, double attenuationDb)
{
    kind = Kind::LowPass;
    const auto h = designLowPass (length, cutoff, attenuationDb);
    const int n = (int) h.size();
    const int je = (n + 1) / 2, jo = (n - 1) / 2;
    branch = je;
    tapsA.assign ((std::size_t) je, 0.0);
    tapsB.assign ((std::size_t) je, 0.0);
    for (int i = 0; i < je; ++i)
    {
        tapsA[(std::size_t) i] = h[(std::size_t) (2 * (je - 1 - i))];
        const int oi = je - 1 - i;
        tapsB[(std::size_t) i] = oi < jo ? h[(std::size_t) (2 * oi + 1)] : 0.0;
    }
    upLen = je - 1;
    evenLen = je - 1;
    oddLen = jo;
    allocateHistories();
    roundTrip = 0.5 * (double) (n - 1);
    reset();
}

void OversamplingStage::preparePolyphaseIir (int n, double transition)
{
    kind = Kind::PolyphaseIir;
    numCoefs = std::clamp (n, 1, kMaxIirCoefs);
    coef.fill (0.0);
    designPolyphaseIir (coef.data(), numCoefs, transition);
    upLen = evenLen = oddLen = 0;
    allocateHistories();
    roundTrip = iirRoundTrip (numCoefs, transition);
    reset();
}

void OversamplingStage::reset() noexcept
{
    for (auto& st : stream)
    {
        std::fill (st.upHist.begin(), st.upHist.end(), 0.0);
        std::fill (st.evenHist.begin(), st.evenHist.end(), 0.0);
        std::fill (st.oddHist.begin(), st.oddHist.end(), 0.0);
        st.upX.fill (0.0);
        st.upY.fill (0.0);
        st.downX.fill (0.0);
        st.downY.fill (0.0);
    }
}

void OversamplingStage::upFir (StreamState& st, const double* in, double* out, int n, OversamplingScratch& s) noexcept
{
    // x = [history (upLen) | in (n)]: the window of input i is x[i .. i + upLen], newest last.
    double* x = s.x.data();
    std::copy (st.upHist.begin(), st.upHist.begin() + upLen, x);
    std::copy (in, in + n, x + upLen);
    const auto& k = fir::kernels();
    if (kind == Kind::HalfBand)
    {
        // y[2n] = x[n - p];  y[2n+1] = 2 sum_j h[2j+1] x[n-j]
        k.firBlock (x, tapsA.data(), 2 * p, s.y1.data(), n);
        for (int i = 0; i < n; ++i)
        {
            out[2 * i] = x[i + p - 1];
            out[2 * i + 1] = 2.0 * s.y1[(std::size_t) i];
        }
    }
    else
    {
        // y[2n] = 2 sum_j h[2j] x[n-j];  y[2n+1] = 2 sum_j h[2j+1] x[n-j]
        k.firBlock (x, tapsA.data(), branch, s.y1.data(), n);
        k.firBlock (x, tapsB.data(), branch, s.y2.data(), n);
        for (int i = 0; i < n; ++i)
        {
            out[2 * i] = 2.0 * s.y1[(std::size_t) i];
            out[2 * i + 1] = 2.0 * s.y2[(std::size_t) i];
        }
    }
    std::copy (x + n, x + n + upLen, st.upHist.begin());
}

void OversamplingStage::downFir (StreamState& st, const double* in, double* out, int n, OversamplingScratch& s) noexcept
{
    // e = [even history | v[0], v[2], ...], o = [odd history | v[1], v[3], ...] (all read before
    // any output is written: out may alias in).
    double* e = s.x.data();
    double* o = s.o.data();
    std::copy (st.evenHist.begin(), st.evenHist.begin() + evenLen, e);
    std::copy (st.oddHist.begin(), st.oddHist.begin() + oddLen, o);
    for (int i = 0; i < n; ++i)
    {
        e[evenLen + i] = in[2 * i];
        o[oddLen + i] = in[2 * i + 1];
    }
    const auto& k = fir::kernels();
    if (kind == Kind::HalfBand)
    {
        // y[m] = 0.5 e[m-p] + sum_j h[2j+1] o[m-1-j]: window o[m-2p .. m-1] = o-buffer [m .. m+2p-1]
        k.firBlock (o, tapsA.data(), 2 * p, s.y1.data(), n);
        for (int m = 0; m < n; ++m)
            out[m] = 0.5 * e[m] + s.y1[(std::size_t) m];
    }
    else
    {
        // y[m] = sum_j h[2j] e[m-j] + sum_j h[2j+1] o[m-1-j]
        k.firBlock (e, tapsA.data(), branch, s.y1.data(), n);
        k.firBlock (o, tapsB.data() + 1, oddLen, s.y2.data(), n);
        for (int m = 0; m < n; ++m)
            out[m] = s.y1[(std::size_t) m] + s.y2[(std::size_t) m];
    }
    std::copy (e + n, e + n + evenLen, st.evenHist.begin());
    std::copy (o + n, o + n + oddLen, st.oddHist.begin());
}

void OversamplingStage::up (const double* inA, const double* inB, double* outA, double* outB, int n, OversamplingScratch& s) noexcept
{
    if (kind != Kind::PolyphaseIir)
    {
        upFir (stream[0], inA, outA, n, s);
        if (inB != nullptr)
            upFir (stream[1], inB, outB, n, s);
        return;
    }
    // out[2n] = A0(z) x[n], out[2n+1] = A1(z) x[n] (sections at the low rate; coefficients
    // alternate between the paths). Both streams in one loop: four independent recursions.
    auto& sa = stream[0];
    auto& sb = stream[1];
    const bool two = inB != nullptr;
    for (int i = 0; i < n; ++i)
    {
        double a0 = inA[i], a1 = a0;
        double b0 = two ? inB[i] : 0.0, b1 = b0;
        for (int k = 0; k < numCoefs; k += 2)
        {
            const double c0 = coef[(std::size_t) k];
            a0 = allPass (a0, c0, sa.upX[(std::size_t) k], sa.upY[(std::size_t) k]);
            if (two)
                b0 = allPass (b0, c0, sb.upX[(std::size_t) k], sb.upY[(std::size_t) k]);
            if (k + 1 < numCoefs)
            {
                const double c1 = coef[(std::size_t) k + 1];
                a1 = allPass (a1, c1, sa.upX[(std::size_t) k + 1], sa.upY[(std::size_t) k + 1]);
                if (two)
                    b1 = allPass (b1, c1, sb.upX[(std::size_t) k + 1], sb.upY[(std::size_t) k + 1]);
            }
        }
        outA[2 * i] = a0;
        outA[2 * i + 1] = a1;
        if (two)
        {
            outB[2 * i] = b0;
            outB[2 * i + 1] = b1;
        }
    }
}

void OversamplingStage::down (const double* inA, const double* inB, double* outA, double* outB, int n, OversamplingScratch& s) noexcept
{
    if (kind != Kind::PolyphaseIir)
    {
        downFir (stream[0], inA, outA, n, s);
        if (inB != nullptr)
            downFir (stream[1], inB, outB, n, s);
        return;
    }
    // y[n] = 0.5 (A0(z) v[2n+1] + A1(z) v[2n]): the odd phase, so the round trip is all-pass.
    auto& sa = stream[0];
    auto& sb = stream[1];
    const bool two = inB != nullptr;
    for (int i = 0; i < n; ++i)
    {
        double a0 = inA[2 * i + 1], a1 = inA[2 * i];
        double b0 = two ? inB[2 * i + 1] : 0.0, b1 = two ? inB[2 * i] : 0.0;
        for (int k = 0; k < numCoefs; k += 2)
        {
            const double c0 = coef[(std::size_t) k];
            a0 = allPass (a0, c0, sa.downX[(std::size_t) k], sa.downY[(std::size_t) k]);
            if (two)
                b0 = allPass (b0, c0, sb.downX[(std::size_t) k], sb.downY[(std::size_t) k]);
            if (k + 1 < numCoefs)
            {
                const double c1 = coef[(std::size_t) k + 1];
                a1 = allPass (a1, c1, sa.downX[(std::size_t) k + 1], sa.downY[(std::size_t) k + 1]);
                if (two)
                    b1 = allPass (b1, c1, sb.downX[(std::size_t) k + 1], sb.downY[(std::size_t) k + 1]);
            }
        }
        outA[i] = 0.5 * (a0 + a1);
        if (two)
            outB[i] = 0.5 * (b0 + b1);
    }
}

//==================================================================================================
Oversampler::StageSpec Oversampler::specFor (int s, OversamplingQuality q) noexcept
{
    // Stage s (0-based) runs between 2^s fs and 2^(s+1) fs. Later stages only need to reject
    // images above (2^s - 0.55) fs (docs/DSP_MATHEMATICS.md 3.2): wide transitions, short filters.
    // FIR half-bands: the centre c = 2p must be a multiple of 2^s so the round trip is an integer
    // number of base samples.
    s = std::clamp (s, 0, kMaxStages - 1);
    switch (q)
    {
        case OversamplingQuality::LowLatency:
        {
            static constexpr int ps[kMaxStages] = { 12, 4, 4, 4, 8 };
            return { 0, ps[s], 70.0, 0.0 };
        }
        case OversamplingQuality::MinimumPhase:
        {
            // Transition half-widths: passband to 0.45 fs at every stage.
            static constexpr int ns[kMaxStages] = { 10, 6, 6, 4, 4 };
            static constexpr double tw[kMaxStages] = { 0.025, 0.1375, 0.19375, 0.2219, 0.2359 };
            return { 2, ns[s], tw[s], 0.0 };
        }
        case OversamplingQuality::Ultra:
            if (s == 0)
                return { 1, 329, 120.0, 0.2375 }; // passband 0.45 fs, stopband from 0.5 fs (at 2 fs: 0.225 .. 0.25)
            [[fallthrough]];
        default:
        {
            static constexpr int ps[kMaxStages] = { 32, 8, 6, 4, 8 };
            return { 0, ps[s], 100.0, 0.0 };
        }
    }
}

double Oversampler::stageRoundTrip (const StageSpec& s) noexcept
{
    switch (s.kind)
    {
        case 0: return 2.0 * s.size;
        case 1: return 0.5 * (double) ((s.size | 1) - 1);
        default:
        {
            // Computed once (the first call happens in prepare(), off the audio thread).
            static const std::array<double, kMaxStages> iir = [] {
                std::array<double, kMaxStages> r {};
                for (int k = 0; k < kMaxStages; ++k)
                {
                    const auto sp = specFor (k, OversamplingQuality::MinimumPhase);
                    r[(std::size_t) k] = iirRoundTrip (sp.size, sp.parameter);
                }
                return r;
            }();
            for (int k = 0; k < kMaxStages; ++k)
            {
                const auto sp = specFor (k, OversamplingQuality::MinimumPhase);
                if (sp.size == s.size && sp.parameter == s.parameter)
                    return iir[(std::size_t) k];
            }
            return iirRoundTrip (s.size, s.parameter);
        }
    }
}

int Oversampler::latencyFor (int st, OversamplingQuality q) noexcept
{
    double total = 0.0;
    for (int s = 0; s < std::clamp (st, 0, kMaxStages); ++s)
        total += stageRoundTrip (specFor (s, q)) / (double) (1 << s); // low-rate samples of stage s
    return (int) std::lround (total);
}

void Oversampler::prepare (int maxBlockSize)
{
    maxBlock = std::max (1, maxBlockSize);
    for (int q = 0; q < (int) OversamplingQuality::Count; ++q)
        for (int s = 0; s < kMaxStages; ++s)
        {
            const auto spec = specFor (s, (OversamplingQuality) q);
            auto& st = stage[(std::size_t) q][(std::size_t) s];
            if (spec.kind == 0)
                st.prepareHalfBand (spec.size, spec.parameter);
            else if (spec.kind == 1)
                st.prepareLowPass (spec.size, spec.cutoff, spec.parameter);
            else
                st.preparePolyphaseIir (spec.size, spec.parameter);
        }
    const auto big = (std::size_t) (maxBlock << kMaxStages);
    for (auto& b : bufA)
        b.assign (big, 0.0);
    for (auto& b : bufB)
        b.assign (big, 0.0);
    int hist = 0;
    for (auto& qq : stage)
        for (auto& st : qq)
            hist = std::max (hist, st.maxHistory());
    scratch.prepare ((int) big, hist);
    (void) latencyFor (kMaxStages, OversamplingQuality::MinimumPhase); // initialise the table here
}

void Oversampler::reset() noexcept
{
    for (auto& qq : stage)
        for (auto& st : qq)
            st.reset();
}

void Oversampler::configure (int st, OversamplingQuality q) noexcept
{
    stages = std::clamp (st, 0, kMaxStages);
    quality = (int) q >= 0 && (int) q < (int) OversamplingQuality::Count ? q : OversamplingQuality::High;
    reset();
}

int Oversampler::getLatency() const noexcept { return latencyFor (stages, quality); }

void Oversampler::upsample2 (const double* inA, const double* inB, int n, double*& outA, double*& outB) noexcept
{
    const bool two = inB != nullptr;
    if (stages == 0)
    {
        std::copy (inA, inA + n, bufA[0].begin());
        if (two)
            std::copy (inB, inB + n, bufB[0].begin());
        outA = bufA[0].data();
        outB = two ? bufB[0].data() : nullptr;
        return;
    }
    auto& st = stage[(std::size_t) quality];
    const double* sa = inA;
    const double* sb = inB;
    int len = n;
    int which = 0;
    for (int s = 0; s < stages; ++s)
    {
        double* da = bufA[(std::size_t) which].data();
        double* db = two ? bufB[(std::size_t) which].data() : nullptr;
        st[(std::size_t) s].up (sa, sb, da, db, len, scratch);
        sa = da;
        sb = db;
        len *= 2;
        which ^= 1;
    }
    outA = const_cast<double*> (sa);
    outB = const_cast<double*> (sb);
}

void Oversampler::downsample2 (const double* inA, const double* inB, double* outA, double* outB, int n) noexcept
{
    const bool two = inB != nullptr;
    if (stages == 0)
    {
        std::copy (inA, inA + n, outA);
        if (two)
            std::copy (inB, inB + n, outB);
        return;
    }
    auto& st = stage[(std::size_t) quality];
    int len = n << stages;
    const double* sa = inA;
    const double* sb = inB;
    for (int s = stages - 1; s >= 0; --s)
    {
        len /= 2;
        // Decimation may run in place (outputs never overtake the inputs they need); the scratch
        // buffer is chosen not to alias the caller's input.
        double* da = s == 0 ? outA : (sa == bufA[0].data() ? bufA[1].data() : bufA[0].data());
        double* db = ! two ? nullptr : (s == 0 ? outB : (sb == bufB[0].data() ? bufB[1].data() : bufB[0].data()));
        st[(std::size_t) s].down (sa, sb, da, db, len, scratch);
        sa = da;
        sb = db;
    }
}

double* Oversampler::upsample (const double* in, int n) noexcept
{
    double* a = nullptr;
    double* b = nullptr;
    upsample2 (in, nullptr, n, a, b);
    return a;
}

void Oversampler::downsample (const double* in, double* out, int n) noexcept { downsample2 (in, nullptr, out, nullptr, n); }

} // namespace zygote::distort::dsp
