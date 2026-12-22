// FFT, partitioned convolution, crossovers, graphic and dynamic EQ (docs/DSP_MATHEMATICS.md).
#include "DSP/Core/Fft.h"
#include "DSP/Filters/Crossover.h"
#include "DSP/Filters/DynamicEq.h"
#include "DSP/Filters/GraphicEq.h"
#include "DSP/Filters/PartitionedConvolver.h"
#include "Support/Spectrum.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <cmath>
#include <random>
#include <vector>

using namespace zygote::distort::dsp;

namespace
{
constexpr double kFs = 48000.0;

double sineGainDb (const std::vector<double>& y, const std::vector<double>& x, std::size_t from)
{
    double ey = 0.0, ex = 0.0;
    for (std::size_t i = from; i < x.size(); ++i)
    {
        ey += y[i] * y[i];
        ex += x[i] * x[i];
    }
    return 10.0 * std::log10 (ey / ex);
}
} // namespace

TEST_CASE ("FFT: complex and real transforms match the DFT and invert exactly", "[filters][fft]")
{
    const int n = GENERATE (8, 64, 1024);
    Fft fft;
    fft.prepare (n);
    std::mt19937 rng (1);
    std::normal_distribution<double> d (0.0, 1.0);
    std::vector<double> x ((std::size_t) n);
    for (auto& v : x)
        v = d (rng);
    std::vector<Fft::Complex> c (x.begin(), x.end());
    fft.forward (c.data());
    std::vector<Fft::Complex> r ((std::size_t) (n / 2 + 1)), scratch ((std::size_t) (n / 2));
    fft.forwardReal (x.data(), r.data(), scratch.data());
    for (int k = 0; k <= n / 2; k += std::max (1, n / 16))
    {
        Fft::Complex ref;
        for (int t = 0; t < n; ++t)
            ref += x[(std::size_t) t] * std::polar (1.0, -2.0 * 3.14159265358979323846 * k * t / n);
        REQUIRE (std::abs (c[(std::size_t) k] - ref) < 1.0e-9 * n);
        REQUIRE (std::abs (r[(std::size_t) k] - ref) < 1.0e-9 * n);
    }
    std::vector<double> back ((std::size_t) n);
    fft.inverseReal (r.data(), back.data(), scratch.data());
    fft.inverse (c.data());
    for (int t = 0; t < n; ++t)
    {
        REQUIRE (std::abs (back[(std::size_t) t] - x[(std::size_t) t]) < 1.0e-12);
        REQUIRE (std::abs (c[(std::size_t) t].real() - x[(std::size_t) t]) < 1.0e-12);
    }
}

TEST_CASE ("Partitioned convolution equals direct convolution, 32 samples late", "[filters][convolution]")
{
    const int taps = GENERATE (1, 31, 32, 33, 500, 1985);
    std::mt19937 rng ((unsigned) taps);
    std::normal_distribution<double> d (0.0, 1.0);
    std::vector<double> h ((std::size_t) taps), h2 ((std::size_t) taps);
    for (auto& v : h)
        v = d (rng) / std::sqrt ((double) taps);
    for (auto& v : h2)
        v = d (rng) / std::sqrt ((double) taps);
    PartitionedConvolver conv;
    conv.prepare (2048, 2);
    conv.setNumFilters (2);
    conv.setFilter (0, h.data(), taps);
    conv.setFilter (1, h2.data(), taps);
    std::vector<double> x (6000);
    for (auto& v : x)
        v = d (rng);
    std::vector<double> y0 (x.size()), y1 (x.size());
    for (std::size_t i = 0; i < x.size(); ++i)
    {
        double o[2];
        conv.process (x[i], o);
        y0[i] = o[0];
        y1[i] = o[1];
    }
    const int L = PartitionedConvolver::latency();
    double worst = 0.0;
    for (std::size_t i = (std::size_t) L; i < x.size(); ++i)
    {
        double r0 = 0.0, r1 = 0.0;
        const std::size_t t = i - (std::size_t) L;
        for (int k = 0; k < taps && (std::size_t) k <= t; ++k)
        {
            r0 += h[(std::size_t) k] * x[t - (std::size_t) k];
            r1 += h2[(std::size_t) k] * x[t - (std::size_t) k];
        }
        worst = std::max ({ worst, std::abs (y0[i] - r0), std::abs (y1[i] - r1) });
    }
    INFO ("taps " << taps << " worst error " << worst);
    REQUIRE (worst < 1.0e-10);
}

TEST_CASE ("Butterworth crossovers: BW6 sums to the input, BW18 to an all-pass", "[filters][crossover]")
{
    for (auto t : { CrossoverType::BW6, CrossoverType::BW18 })
    {
        CrossoverSplit sp;
        sp.setup (1000.0, t, kFs);
        std::vector<double> x (16384, 0.0), y (x.size());
        x[0] = 1.0;
        for (std::size_t i = 0; i < x.size(); ++i)
        {
            double lo, hi;
            sp.process (x[i], lo, hi);
            y[i] = lo + hi;
        }
        if (t == CrossoverType::BW6)
        {
            REQUIRE (std::abs (y[0] - 1.0) < 1.0e-12);
            for (std::size_t i = 1; i < y.size(); ++i)
                REQUIRE (std::abs (y[i]) < 1.0e-12);
        }
        std::vector<zygote::test::Complex> spec (y.begin(), y.end());
        zygote::test::fft (spec);
        double worst = 0.0;
        for (std::size_t k = 1; k < 8000; ++k)
            worst = std::max (worst, std::abs (20.0 * std::log10 (std::abs (spec[k]))));
        INFO ("type " << (int) t << " worst " << worst);
        REQUIRE (worst < 1.0e-6);
    }
}

TEST_CASE ("Graphic EQ: Accurate mode lands every band on its slider", "[filters][geq]")
{
    const int layout = GENERATE (0, 1, 2);
    GraphicEq eq;
    eq.prepare (kFs);
    GraphicEq::Settings s;
    s.enabled = true;
    s.layout = layout;
    s.accurate = true;
    std::mt19937 rng ((unsigned) layout + 3);
    std::uniform_real_distribution<double> g (-12.0, 12.0);
    for (int k = 0; k < GraphicEq::kBands; ++k)
        s.gainDb[(std::size_t) k] = g (rng);
    eq.configure (s);
    REQUIRE (eq.isActive());
    double worst = 0.0;
    for (int k = 0; k < GraphicEq::kBands; ++k)
    {
        if (! GraphicEq::inLayout (k, layout) || GraphicEq::centreHz (k) >= 0.45 * kFs)
            continue;
        const double err = eq.responseDb (GraphicEq::centreHz (k)) - s.gainDb[(std::size_t) k];
        worst = std::max (worst, std::abs (err));
    }
    INFO ("layout " << layout << " worst centre error " << worst << " dB");
    REQUIRE (worst < 0.25);
    // Without correction the overlap shows (documented behaviour of plain graphic EQs).
    s.accurate = false;
    eq.configure (s);
    double plain = 0.0;
    for (int k = 0; k < GraphicEq::kBands; ++k)
        if (GraphicEq::inLayout (k, layout) && GraphicEq::centreHz (k) < 0.45 * kFs)
            plain = std::max (plain, std::abs (eq.responseDb (GraphicEq::centreHz (k)) - s.gainDb[(std::size_t) k]));
    REQUIRE (plain > worst);
}

TEST_CASE ("Graphic EQ: response matches the measured filter and is exact at 0 dB", "[filters][geq]")
{
    GraphicEq eq;
    eq.prepare (kFs);
    GraphicEq::Settings s;
    s.enabled = true;
    s.layout = 2;
    s.gainDb[17] = 6.0; // 1 kHz
    s.gainDb[24] = -9.0; // 5 kHz
    eq.configure (s);
    for (double f : { 1000.0, 5000.0, 2500.0 })
    {
        const std::size_t frame = 16384, bin = (std::size_t) std::lround (f * (double) frame / kFs);
        std::vector<double> x (frame * 2), y (x.size());
        for (std::size_t i = 0; i < x.size(); ++i)
            x[i] = 0.25 * std::sin (2.0 * 3.14159265358979323846 * (double) bin * (double) i / (double) frame);
        eq.reset();
        for (std::size_t i = 0; i < x.size(); ++i)
            y[i] = eq.process (0, x[i]);
        const double measured = sineGainDb (y, x, frame);
        INFO ("f " << f << " measured " << measured << " predicted " << eq.responseDb ((double) bin * kFs / (double) frame));
        REQUIRE (std::abs (measured - eq.responseDb ((double) bin * kFs / (double) frame)) < 0.01);
    }
    s.gainDb.fill (0.0);
    eq.configure (s);
    REQUIRE (! eq.isActive());
    REQUIRE (eq.process (0, 0.123) == 0.123);
}

TEST_CASE ("Dynamic EQ cuts a loud band and leaves quiet material alone", "[filters][deq]")
{
    DynamicEq eq;
    eq.prepare (kFs);
    DynamicEq::Settings s;
    s.enabled = true;
    s.band[0] = { true, 3000.0, 2.0, -12.0, -30.0, 2.0, 100.0 };
    eq.setSettings (s);
    auto run = [&] (double amp) {
        eq.reset();
        const std::size_t frame = 16384, bin = 1024; // 3 kHz
        std::vector<double> x (frame * 3), y (x.size());
        for (std::size_t i = 0; i < x.size(); ++i)
        {
            if (i % 32 == 0)
                eq.controlTick();
            x[i] = amp * std::sin (2.0 * 3.14159265358979323846 * (double) bin * (double) i / (double) frame);
            double v[1] = { x[i] };
            eq.process (v, 1);
            y[i] = v[0];
        }
        return sineGainDb (y, x, frame * 2);
    };
    const double loud = run (0.5);   // -6 dBFS peak: far above the threshold
    const double quiet = run (0.001); // -60 dBFS: below
    WARN ("dynamic EQ gain: loud " << loud << " dB, quiet " << quiet << " dB");
    REQUIRE (loud < -10.0);
    REQUIRE (std::abs (quiet) < 0.05);
}

TEST_CASE ("Linear-phase crossovers: the bands sum to a pure delay; the low-latency one is a quarter as long",
           "[filters][crossover]")
{
    const double fs = 48000.0;
    const double hz[7] = { 120.0, 400.0, 1200.0, 3000.0, 6000.0, 10000.0, 15000.0 };
    for (auto type : { CrossoverType::LinearPhase, CrossoverType::LinearPhaseLow })
    {
        MultibandSplitter sp;
        sp.prepare (fs);
        sp.setup (8, hz, type, fs);
        sp.reset();
        const int lat = MultibandSplitter::latencyFor (8, type, fs);
        REQUIRE (sp.latency() == lat);
        std::mt19937 rng (5);
        std::normal_distribution<double> d (0.0, 0.3);
        std::vector<double> x (20000), y (20000);
        for (auto& v : x)
            v = d (rng);
        double out[8];
        for (std::size_t i = 0; i < x.size(); ++i)
        {
            sp.process (x[i], out);
            double s = 0.0;
            for (double v : out)
                s += v;
            y[i] = s;
        }
        double err = 0.0;
        for (std::size_t i = 4000; i < x.size(); ++i)
            err = std::max (err, std::abs (y[i] - x[i - (std::size_t) lat]));
        INFO ((type == CrossoverType::LinearPhase ? "standard" : "low latency") << ": latency " << lat << ", max error " << err);
        REQUIRE (err < 1.0e-12);
    }
    REQUIRE (MultibandSplitter::latencyFor (8, CrossoverType::LinearPhaseLow, 48000.0) == 255 + 32);
    REQUIRE (MultibandSplitter::latencyFor (8, CrossoverType::LinearPhaseLow, 96000.0) == 511 + 32);
    REQUIRE (MultibandSplitter::latencyFor (8, CrossoverType::LinearPhaseLow, 192000.0) == 1023 + 32);
    // Separation of a two-band low-latency split at 2 kHz: 300 Hz and 10 kHz tones each stay in
    // their own band.
    MultibandSplitter sp;
    sp.prepare (fs);
    const double f2[1] = { 2000.0 };
    sp.setup (2, f2, CrossoverType::LinearPhaseLow, fs);
    sp.reset();
    for (double tone : { 300.0, 10000.0 })
    {
        double e0 = 0.0, e1 = 0.0, out[8];
        for (int i = 0; i < 24000; ++i)
        {
            sp.process (std::sin (kTwoPi * tone * i / fs), out);
            if (i > 4000)
            {
                e0 += out[0] * out[0];
                e1 += out[1] * out[1];
            }
        }
        const double leak = tone < 2000.0 ? 10.0 * std::log10 (e1 / e0) : 10.0 * std::log10 (e0 / e1);
        WARN ("low-latency split at 2 kHz, " << tone << " Hz tone: leakage into the other band " << leak << " dB");
        REQUIRE (leak < -60.0);
    }
}
