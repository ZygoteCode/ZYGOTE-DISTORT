// Multistage half-band oversampling (docs/DSP_MATHEMATICS.md 3).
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
    const auto quality = GENERATE (OversamplingQuality::High, OversamplingQuality::LowLatency);
    Oversampler os;
    os.prepare (64);
    os.configure (stages, quality);
    std::vector<double> x (1024, 0.0);
    x[200] = 1.0;
    const auto y = roundTrip (os, x, 64);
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
