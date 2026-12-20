// Harmonic Generation Engine core: curves, antiderivatives, even/odd decomposition, ADAA
// (docs/DSP_MATHEMATICS.md 2).
#include "DSP/Nonlinear/HarmonicShaper.h"
#include "DSP/Oversampling/Oversampler.h"
#include "Support/Spectrum.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <cmath>
#include <random>
#include <vector>

using namespace zygote::distort::dsp;
using namespace zygote::test;

namespace
{
ShapeParams testParams()
{
    ShapeParams p;
    p.knee = 0.4;
    p.asym = 0.6;
    p.cheb[2] = 0.12;
    p.cheb[3] = 0.08;
    p.cheb[4] = 0.03;
    p.cheb[5] = 0.02;
    p.cheb[6] = 0.01;
    return p;
}

/** Renders a coherent sine through a shaper at `stages` of oversampling and analyses it. */
ToneAnalysis renderTone (HarmonicShaper::Settings s, int stages, double amplitude, std::size_t binK, std::size_t n = 16384)
{
    Oversampler os;
    os.prepare ((int) n);
    os.configure (stages, OversamplingQuality::High);
    HarmonicShaper shaper;
    std::vector<double> x (2 * n), y (2 * n);
    for (std::size_t i = 0; i < x.size(); ++i)
        x[i] = amplitude * std::sin (kTwoPi * (double) binK * (double) i / (double) n);
    double* up = os.upsample (x.data(), (int) x.size());
    const int len = (int) x.size() << stages;
    for (int i = 0; i < len; ++i)
        up[i] = shaper.process (up[i], s);
    os.downsample (up, y.data(), (int) x.size());
    return analyseTone (y.data() + n, n, binK);
}
} // namespace

TEST_CASE ("Every curve: F' = f and f' matches the analytic slope (numerical check)", "[shaper]")
{
    const auto p = testParams();
    std::mt19937 rng (1);
    std::uniform_real_distribution<double> d (-3.0, 3.0);
    for (int t = 0; t < kNumShapeTypes; ++t)
    {
        const auto type = (ShapeType) t;
        REQUIRE (shapeValue (type, 0.0, p) == (type == ShapeType::Chebyshev ? shapes::chebP (0.0, p) : 0.0));
        REQUIRE (std::abs (shapeAntiderivative (type, 0.0, p)) < 1.0e-12);
        for (int i = 0; i < 400; ++i)
        {
            const double u = d (rng);
            const double h = 1.0e-5;
            // Skip points within h of a corner (hard clip, folds, rectifiers, Chebyshev clamp).
            bool nearCorner = std::abs (u) < 2 * h || std::abs (std::abs (u) - 1.0) < 2 * h || std::abs (std::abs (u) - 3.0) < 2 * h
                              || std::abs (std::abs (u) - 1.5) < 2 * h;
            if (type == ShapeType::Quantizer)
            {
                const double q = std::abs (u) / p.step;
                nearCorner = nearCorner || std::abs (q - std::floor (q) - 0.5) < 4 * h / p.step;
            }
            if (nearCorner)
                continue;
            const double dF = (shapeAntiderivative (type, u + h, p) - shapeAntiderivative (type, u - h, p)) / (2 * h);
            INFO (shapeName (type) << " u=" << u);
            REQUIRE (std::abs (dF - shapeValue (type, u, p)) < 1.0e-6);
            if (type == ShapeType::Quantizer)
                continue; // the staircase has zero slope almost everywhere; its declared small-signal gain is statistical
            const double df = (shapeValue (type, u + h, p) - shapeValue (type, u - h, p)) / (2 * h);
            REQUIRE (std::abs (df - shapeSlope (type, u, p)) < 1.0e-5);
        }
    }
}

TEST_CASE ("Small signals pass with an exact one-sample delay (linear path)", "[shaper]")
{
    const auto type = GENERATE (ShapeType::Tanh, ShapeType::KneeClip, ShapeType::DiodeAsym, ShapeType::AsymSoft, ShapeType::SineFold);
    const auto adaa = GENERATE (false, true);
    HarmonicShaper::Settings s;
    s.type = type;
    s.params = testParams();
    s.drive = 1.0;
    s.compensation = 1.0;
    s.antialias = adaa;
    HarmonicShaper shaper;
    std::vector<double> x (2000), y (2000);
    for (std::size_t i = 0; i < x.size(); ++i)
        x[i] = 1.0e-5 * std::sin (0.05 * (double) i);
    for (std::size_t i = 0; i < x.size(); ++i)
        y[i] = shaper.process (x[i], s);
    for (std::size_t i = 10; i < x.size(); ++i)
        REQUIRE (std::abs (y[i] - x[i - 1]) < 1.0e-9);
}

TEST_CASE ("Symmetric curves generate no even harmonics; asymmetric ones do", "[shaper][harmonics]")
{
    HarmonicShaper::Settings s;
    s.params = testParams();
    s.drive = 4.0;
    s.antialias = false;
    s.type = ShapeType::Tanh;
    auto sym = renderTone (s, 3, 0.5, 173);
    REQUIRE (sym.harmonicDb (2) < -200.0);
    REQUIRE (sym.harmonicDb (3) > -30.0);
    s.type = ShapeType::DiodeAsym;
    auto asym = renderTone (s, 3, 0.5, 173);
    REQUIRE (asym.harmonicDb (2) > -40.0);
    s.type = ShapeType::Tanh;
    s.bias = 0.3; // an operating-point offset makes a symmetric curve asymmetric
    auto biased = renderTone (s, 3, 0.5, 173);
    REQUIRE (biased.harmonicDb (2) > -40.0);
}

TEST_CASE ("Even/odd gains separate the residuals exactly", "[shaper][harmonics]")
{
    HarmonicShaper::Settings s;
    s.params = testParams();
    s.type = ShapeType::DiodeAsym;
    s.drive = 4.0;
    s.antialias = false;
    s.evenGain = 0.0;
    auto oddOnly = renderTone (s, 3, 0.5, 173);
    for (int m = 2; m <= 10; m += 2)
        REQUIRE (oddOnly.harmonicDb (m) < -200.0);
    REQUIRE (oddOnly.harmonicDb (3) > -40.0);
    s.evenGain = 1.0;
    s.oddGain = 0.0;
    auto evenOnly = renderTone (s, 3, 0.5, 173);
    for (int m = 3; m <= 9; m += 2)
        REQUIRE (evenOnly.harmonicDb (m) < -200.0);
    REQUIRE (evenOnly.harmonicDb (2) > -40.0);
}

TEST_CASE ("Chebyshev targeting is exact for a unit-amplitude sine", "[shaper][harmonics]")
{
    HarmonicShaper::Settings s;
    s.type = ShapeType::Chebyshev;
    s.params = testParams();
    s.drive = 1.0;
    s.compensation = 0.0;
    s.antialias = false;
    // Amplitude 1 through 8x oversampling (bin 101 of 16384: f ~ 0.006 fs, every harmonic well
    // inside the passband).
    auto t = renderTone (s, 3, 1.0, 101);
    for (int m = 2; m <= 6; ++m)
    {
        const double expectedDb = 20.0 * std::log10 (s.params.cheb[(std::size_t) m]);
        INFO ("H" << m << " " << t.harmonicDb (m) << " expected " << expectedDb);
        REQUIRE (std::abs (t.harmonicDb (m) - expectedDb) < 0.01);
    }
    REQUIRE (t.harmonicDb (7) < -150.0);
}

TEST_CASE ("ADAA reduces aliasing of a hard clipper at 1x and 2x", "[shaper][aliasing]")
{
    const int stages = GENERATE (0, 1);
    HarmonicShaper::Settings s;
    s.type = ShapeType::HardClip;
    s.drive = 8.0;
    s.compensation = 1.0;
    // ~5 kHz at 48 kHz (bin 1709 of 16384).
    s.antialias = false;
    const auto plain = renderTone (s, stages, 0.5, 1709);
    s.antialias = true;
    const auto adaa = renderTone (s, stages, 0.5, 1709);
    WARN ("hard clip x8, 5 kHz @ 48 kHz, " << (1 << stages) << "x: inharmonic plain " << plain.inharmonicDb()
          << " dB, ADAA " << adaa.inharmonicDb() << " dB; THD " << adaa.thdDb() << " dB");
    REQUIRE (adaa.inharmonicDb() < plain.inharmonicDb() - 8.0);
}

TEST_CASE ("Shaper output stays finite and bounded for extreme inputs", "[shaper][stability]")
{
    const auto p = testParams();
    for (int t = 0; t < kNumShapeTypes; ++t)
    {
        HarmonicShaper::Settings s;
        s.type = (ShapeType) t;
        s.params = p;
        s.drive = 1000.0;
        s.compensation = 1.0;
        s.antialias = true;
        HarmonicShaper shaper;
        for (double x : { 0.0, 1.0e6, -1.0e6, 1.0e-300, 3.0, -3.0, 1.0e6, 1.0e6, 0.0 })
        {
            const double y = shaper.process (x, s);
            INFO (shapeName ((ShapeType) t) << " x=" << x << " y=" << y);
            REQUIRE (std::isfinite (y));
            REQUIRE (std::abs (y) < 1.0e7);
        }
    }
}
