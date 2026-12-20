// Multistage half-band oversampling (docs/DSP_MATHEMATICS.md 3).
#include "DSP/Oversampling/FirKernels.h"
#include "DSP/Oversampling/Oversampler.h"
#include "Support/Spectrum.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cmath>
#include <random>
#include <vector>

using namespace zygote::distort::dsp;
using namespace zygote::test;

namespace
{
std::vector<double> roundTrip (Oversampler& os, const std::vector<double>& in, int block)
{
    std::vector<double> out (in.size());
    for (std::size_t off = 0; off < in.size(); off += (std::size_t) block)
    {
        const int n = (int) std::min<std::size_t> ((std::size_t) block, in.size() - off);
        double* up = os.upsample (in.data() + off, n);
        os.downsample (up, out.data() + off, n);
    }
    return out;
}
} // namespace

TEST_CASE ("Half-band design: centre 0.5, zero even taps, unity DC gain, symmetric", "[oversampling]")
{
    const auto h = designHalfBand (32, 100.0);
    REQUIRE (h.size() == 129);
    REQUIRE (h[64] == 0.5);
    double sum = 0.0;
    for (std::size_t i = 0; i < h.size(); ++i)
    {
        sum += h[i];
        REQUIRE (std::abs (h[i] - h[h.size() - 1 - i]) < 1.0e-15);
        if (i != 64 && ((int) i - 64) % 2 == 0)
            REQUIRE (h[i] == 0.0);
    }
    REQUIRE (std::abs (sum - 1.0) < 1.0e-12);
}

TEST_CASE ("Oversampler latency is an integer and matches the impulse response centre", "[oversampling]")
{
    const int stages = GENERATE (0, 1, 2, 3, 4, 5);
    const auto quality = GENERATE (OversamplingQuality::High, OversamplingQuality::LowLatency, OversamplingQuality::Ultra);
    Oversampler os;
    os.prepare (64);
    os.configure (stages, quality);
    std::vector<double> x (1024, 0.0);
    x[200] = 1.0;
    const auto y = roundTrip (os, x, 64);
    INFO ("stages " << stages << " quality " << (int) quality << " latency " << os.getLatency());
    const auto peak = std::distance (y.begin(), std::max_element (y.begin(), y.end()));
    REQUIRE (peak == 200 + os.getLatency());
    // Linear phase: the impulse response is symmetric about its centre.
    const int c = 200 + os.getLatency();
    for (int k = 1; k < 40; ++k)
        REQUIRE (std::abs (y[(std::size_t) (c + k)] - y[(std::size_t) (c - k)]) < 1.0e-9);
}

TEST_CASE ("Oversampler passband: tones pass with flat gain and exact delay (null test)", "[oversampling]")
{
    const int stages = GENERATE (1, 2, 3, 4, 5);
    Oversampler os;
    os.prepare (128);
    os.configure (stages, OversamplingQuality::High);
    const double fs = 48000.0;
    for (double f : { 100.0, 1000.0, 10000.0, 20000.0 })
    {
        os.reset();
        std::vector<double> x (16384);
        for (std::size_t i = 0; i < x.size(); ++i)
            x[i] = 0.5 * std::sin (kTwoPi * f * (double) i / fs);
        const auto y = roundTrip (os, x, 128);
        const int L = os.getLatency();
        double err = 0.0, ref = 0.0;
        for (std::size_t i = 4096; i < x.size(); ++i)
        {
            const double d = y[i] - x[i - (std::size_t) L];
            err += d * d;
            ref += x[i] * x[i];
        }
        const double nullDb = 10.0 * std::log10 (err / ref);
        if (f == 20000.0)
            WARN ((1 << stages) << "x null test at 20 kHz: " << nullDb << " dB");
        REQUIRE (nullDb < -80.0); // passband ripple and delay error both below -80 dB up to 20 kHz
    }
}

TEST_CASE ("Oversampler rejects images when upsampling and aliases when decimating", "[oversampling]")
{
    const double fs = 48000.0;
    const std::size_t n = 32768;
    Oversampler os;
    os.prepare ((int) n);
    os.configure (1, OversamplingQuality::High);

    // Upsampling: a tone at bin k (0.30 fs) creates an image at fs - f in the 2x domain.
    const std::size_t k = 4915; // 4915 / 16384 * fs ~ 0.30 fs (coherent at the base length 16384)
    std::vector<double> x (16384 * 2);
    for (std::size_t i = 0; i < x.size(); ++i)
        x[i] = std::sin (kTwoPi * (double) k * (double) i / 16384.0);
    double* up = os.upsample (x.data(), (int) x.size());
    std::vector<double> hi (up + 32768, up + 65536); // last 32768 oversampled samples (steady state)
    std::vector<Complex> spec (hi.begin(), hi.end());
    fft (spec);
    const double fund = std::abs (spec[k]);
    const double image = std::abs (spec[16384 - k]);
    WARN ("2x image rejection " << 20.0 * std::log10 (image / fund) << " dB");
    REQUIRE (20.0 * std::log10 (image / fund) < -95.0);

    // Decimation: a tone at 0.70 fs in the 2x domain must not alias to 0.30 fs.
    os.reset();
    std::vector<double> osIn (65536);
    const std::size_t kHi = 16384 - k; // bin in a 32768-point frame at 2 fs
    for (std::size_t i = 0; i < osIn.size(); ++i)
        osIn[i] = std::sin (kTwoPi * (double) kHi * (double) i / 32768.0);
    std::vector<double> lo (32768);
    os.downsample (osIn.data(), lo.data(), 32768);
    double rms = 0.0;
    for (std::size_t i = 16384; i < lo.size(); ++i)
        rms += lo[i] * lo[i];
    rms = std::sqrt (rms / 16384.0);
    WARN ("2x decimation alias rejection " << 20.0 * std::log10 (rms * std::sqrt (2.0)) << " dB");
    REQUIRE (20.0 * std::log10 (rms * std::sqrt (2.0)) < -95.0);
    (void) n;
    (void) fs;
}

TEST_CASE ("Oversampler output does not depend on the block partition", "[oversampling][realtime]")
{
    Oversampler a, b;
    a.prepare (512);
    b.prepare (512);
    a.configure (3, OversamplingQuality::High);
    b.configure (3, OversamplingQuality::High);
    std::mt19937 rng (5);
    std::normal_distribution<double> d (0.0, 0.3);
    std::vector<double> x (6000);
    for (auto& v : x)
        v = d (rng);
    const auto ya = roundTrip (a, x, 512);
    std::vector<double> yb (x.size());
    std::uniform_int_distribution<int> len (1, 300);
    for (std::size_t off = 0; off < x.size();)
    {
        const int n = (int) std::min<std::size_t> ((std::size_t) len (rng), x.size() - off);
        double* up = b.upsample (x.data() + off, n);
        b.downsample (up, yb.data() + off, n);
        off += (std::size_t) n;
    }
    REQUIRE (ya == yb);
}

namespace
{
/** |H(f)| of the polyphase IIR half-band H(z) = 0.5 (A0(z^2) + z^-1 A1(z^2)), f in cycles/sample. */
double iirMagnitude (const std::vector<double>& c, double f)
{
    const Complex z2 = std::polar (1.0, -2.0 * kTwoPi * f); // z^-2
    Complex a0 (1.0, 0.0), a1 (1.0, 0.0);
    for (std::size_t k = 0; k < c.size(); ++k)
    {
        const Complex sec = (c[k] + z2) / (1.0 + c[k] * z2);
        (k % 2 == 0 ? a0 : a1) *= sec;
    }
    return std::abs (0.5 * (a0 + std::polar (1.0, -kTwoPi * f) * a1));
}

double toneLevelDb (const std::vector<double>& y, std::size_t from, std::size_t n, std::size_t bin)
{
    std::vector<Complex> spec (y.begin() + (std::ptrdiff_t) from, y.begin() + (std::ptrdiff_t) (from + n));
    fft (spec);
    return 20.0 * std::log10 (std::max (2.0 * std::abs (spec[bin]) / (double) n, 1.0e-20));
}
} // namespace

TEST_CASE ("Polyphase IIR half-band: designed attenuation, flat passband", "[oversampling]")
{
    struct Spec { int n; double tw; double minDb; };
    for (auto sp : { Spec { 10, 0.025, 108.0 }, Spec { 6, 0.1375, 119.0 }, Spec { 6, 0.19375, 140.0 }, Spec { 4, 0.2219, 106.0 }, Spec { 4, 0.2359, 110.0 } })
    {
        std::vector<double> c ((std::size_t) sp.n);
        designPolyphaseIir (c.data(), sp.n, sp.tw);
        double worstStop = -1.0e9, worstPass = 0.0;
        for (int i = 0; i <= 20000; ++i)
        {
            const double f = 0.5 * (double) i / 20000.0;
            const double m = 20.0 * std::log10 (std::max (iirMagnitude (c, f), 1.0e-300));
            if (f >= 0.25 + sp.tw)
                worstStop = std::max (worstStop, m);
            if (f <= 0.25 - sp.tw)
                worstPass = std::max (worstPass, std::abs (m));
        }
        INFO ("n " << sp.n << " transition " << sp.tw << ": stopband " << worstStop << " dB, closed form "
                   << -polyphaseIirAttenuation (sp.n, sp.tw) << " dB, passband ripple " << worstPass << " dB");
        REQUIRE (worstStop < -sp.minDb);
        REQUIRE (worstPass < 1.0e-6);
        REQUIRE (std::abs (worstStop + polyphaseIirAttenuation (sp.n, sp.tw)) < 3.0);
        for (double v : c)
            REQUIRE ((v > 0.0 && v < 1.0));
    }
}

TEST_CASE ("Minimum phase oversampling: all-pass round trip, low latency", "[oversampling]")
{
    const int stages = GENERATE (1, 2, 3, 4, 5);
    Oversampler os;
    os.prepare (128);
    os.configure (stages, OversamplingQuality::MinimumPhase);
    REQUIRE (os.getLatency() <= 8);
    const std::size_t frame = 16384;
    for (std::size_t bin : { (std::size_t) 34, (std::size_t) 341, (std::size_t) 3413, (std::size_t) 6826 }) // ~100 Hz .. 20 kHz at 48 kHz
    {
        os.reset();
        std::vector<double> x (frame * 2);
        for (std::size_t i = 0; i < x.size(); ++i)
            x[i] = 0.5 * std::sin (kTwoPi * (double) bin * (double) i / (double) frame);
        const auto y = roundTrip (os, x, 128);
        const double g = toneLevelDb (y, frame, frame, bin) - toneLevelDb (x, frame, frame, bin);
        INFO ((1 << stages) << "x bin " << bin << " gain " << g << " dB");
        REQUIRE (std::abs (g) < 0.001); // the round trip is an all-pass: no ripple at all
    }
    // At low frequencies the delay is the reported latency (within a sample).
    os.reset();
    std::vector<double> x (frame * 2);
    for (std::size_t i = 0; i < x.size(); ++i)
        x[i] = 0.5 * std::sin (kTwoPi * 34.0 * (double) i / (double) frame);
    const auto y = roundTrip (os, x, 128);
    const int L = os.getLatency();
    double err = 0.0, ref = 0.0;
    for (std::size_t i = frame; i < x.size(); ++i)
    {
        err += std::pow (y[i] - x[i - (std::size_t) L], 2.0);
        ref += x[i] * x[i];
    }
    REQUIRE (10.0 * std::log10 (err / ref) < -40.0);
}

TEST_CASE ("Image rejection of every quality, including the band just above fs/2", "[oversampling]")
{
    // A tone at 0.46 fs leaves an image at 0.54 fs in the 2x domain: inside the transition band of
    // the half-band filters, in the stopband of Ultra's first stage.
    struct Case { OversamplingQuality q; double at030; double at046; };
    for (auto cs : { Case { OversamplingQuality::High, -95.0, -10.0 }, Case { OversamplingQuality::MinimumPhase, -100.0, -10.0 },
                     Case { OversamplingQuality::Ultra, -115.0, -115.0 } })
    {
        for (std::size_t k : { (std::size_t) 4915, (std::size_t) 7537 })
        {
            Oversampler os;
            os.prepare (32768);
            os.configure (1, cs.q);
            std::vector<double> x (32768);
            for (std::size_t i = 0; i < x.size(); ++i)
                x[i] = std::sin (kTwoPi * (double) k * (double) i / 16384.0);
            double* up = os.upsample (x.data(), (int) x.size());
            std::vector<double> hi (up + 32768, up + 65536);
            std::vector<Complex> spec (hi.begin(), hi.end());
            fft (spec);
            const double rej = 20.0 * std::log10 (std::abs (spec[16384 - k]) / std::abs (spec[k]));
            const double limit = k == 4915 ? cs.at030 : cs.at046;
            INFO ("quality " << (int) cs.q << " bin " << k << " image " << rej << " dB");
            REQUIRE (rej < limit);
        }
    }
}

TEST_CASE ("Dual-stream oversampling runs both streams through identical filters", "[oversampling]")
{
    const auto quality = GENERATE (OversamplingQuality::High, OversamplingQuality::LowLatency, OversamplingQuality::MinimumPhase,
                                   OversamplingQuality::Ultra);
    Oversampler dual, single;
    dual.prepare (64);
    single.prepare (64);
    dual.configure (3, quality);
    single.configure (3, quality);
    std::mt19937 rng (9);
    std::normal_distribution<double> d (0.0, 0.3);
    std::vector<double> a (4096), b (4096), ya (4096), yb (4096), ys (4096);
    for (std::size_t i = 0; i < a.size(); ++i)
    {
        const double t = (double) i;
        a[i] = d (rng);
        b[i] = 0.3 * std::sin (kTwoPi * 0.01 * t) + 0.2 * std::sin (kTwoPi * 0.137 * t) + 0.1 * std::sin (kTwoPi * 0.31 * t);
    }
    for (std::size_t off = 0; off < a.size(); off += 64)
    {
        double* ua = nullptr;
        double* ub = nullptr;
        dual.upsample2 (a.data() + off, b.data() + off, 64, ua, ub);
        for (int j = 0; j < 64 * 8; ++j)
            ua[j] = std::tanh (2.0 * ua[j]); // something nonlinear in between
        dual.downsample2 (ua, ub, ya.data() + off, yb.data() + off, 64);
        double* us = single.upsample (a.data() + off, 64);
        for (int j = 0; j < 64 * 8; ++j)
            us[j] = std::tanh (2.0 * us[j]);
        single.downsample (us, ys.data() + off, 64);
    }
    REQUIRE (ya == ys); // stream A is bit-identical to the single-stream path
    // Stream B went through the same linear filters: a pure delay of the latency for High/Ultra.
    if (quality == OversamplingQuality::High || quality == OversamplingQuality::Ultra)
    {
        const int L = dual.getLatency();
        double err = 0.0, ref = 0.0;
        for (std::size_t i = 1024; i < b.size(); ++i)
        {
            err += std::pow (yb[i] - b[i - (std::size_t) L], 2.0);
            ref += b[i] * b[i];
        }
        INFO ("stream B null " << 10.0 * std::log10 (err / ref) << " dB");
        REQUIRE (10.0 * std::log10 (err / ref) < -80.0);
    }
}

TEST_CASE ("SSE2 and AVX2 FIR kernels agree", "[oversampling]")
{
    const auto* avx = fir::avx2Kernels();
    WARN ("FIR kernels in use: " << fir::kernels().name);
    if (avx == nullptr)
        return; // nothing to compare on this CPU
    std::mt19937 rng (13);
    std::normal_distribution<double> d (0.0, 0.5);
    for (int len : { 1, 7, 16, 33, 64, 165 })
        for (int n : { 1, 5, 16, 31, 512 })
        {
            std::vector<double> x ((std::size_t) (len + n + fir::kPadding)), taps ((std::size_t) len);
            for (auto& v : x) v = d (rng);
            for (auto& v : taps) v = d (rng);
            std::vector<double> a ((std::size_t) n), b ((std::size_t) n);
            fir::sse2Kernels().firBlock (x.data(), taps.data(), len, a.data(), n);
            avx->firBlock (x.data(), taps.data(), len, b.data(), n);
            for (int i = 0; i < n; ++i)
            {
                double ref = 0.0;
                for (int k = 0; k < len; ++k)
                    ref += taps[(std::size_t) k] * x[(std::size_t) (i + k)];
                INFO ("len " << len << " n " << n << " i " << i);
                REQUIRE (std::abs (a[(std::size_t) i] - ref) < 1.0e-12);
                REQUIRE (std::abs (b[(std::size_t) i] - ref) < 1.0e-12);
            }
        }
}
