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

TEST_CASE ("Second antiderivatives: Li2, F2' = F, F2(0) = 0 for every curve that has one", "[shapers][adaa2]")
{
    // Dilogarithm against its defining series (|z| <= 1/2) and Li2(-1) = -pi^2 / 12.
    for (double z : { -0.5, -0.3, -0.1, -1.0e-3, -1.0e-9 })
    {
        double direct = 0.0, zk = 1.0;
        for (int k = 1; k < 400; ++k)
        {
            zk *= z;
            direct += zk / ((double) k * k);
        }
        REQUIRE (std::abs (shapes::li2Negative (z) - direct) < 1.0e-15);
    }
    REQUIRE (std::abs (shapes::li2Negative (-1.0) + kPi * kPi / 12.0) < 1.0e-14);
    ShapeParams p;
    p.knee = 0.3;
    p.asym = 0.45;
    p.cheb[2] = 0.2;
    p.cheb[3] = -0.1;
    p.cheb[5] = 0.05;
    p.cheb[6] = 0.03;
    for (int t = 0; t < kNumShapeTypes; ++t)
    {
        const auto type = (ShapeType) t;
        if (! hasAntiderivative2 (type))
            continue;
        INFO (shapeName (type));
        REQUIRE (std::abs (shapeAntiderivative2 (type, 0.0, p)) < 1.0e-14);
        for (double u = -6.03; u < 6.0; u += 0.0731)
        {
            const double h = 1.0e-4;
            const double d = (shapeAntiderivative2 (type, u + h, p) - shapeAntiderivative2 (type, u - h, p)) / (2.0 * h);
            const double f1 = shapeAntiderivative (type, u, p);
            INFO ("u = " << u << ": dF2 " << d << ", F " << f1);
            REQUIRE (std::abs (d - f1) < 1.0e-6 * (1.0 + std::abs (f1)));
        }
    }
}

TEST_CASE ("Second-order ADAA: transparent in the linear region, less aliasing than first order", "[shapers][adaa2]")
{
    auto run = [] (ShapeType type, int order, double amp, double drive, std::size_t binK, double bias = 0.0) {
        HarmonicShaper sh;
        HarmonicShaper::Settings st;
        st.type = type;
        st.drive = drive;
        st.bias = bias;
        st.antialias = true;
        st.adaaOrder = order;
        st.compensation = 0.0;
        st.version = HarmonicShaper::nextVersion();
        const std::size_t n = 16384;
        std::vector<double> y (2 * n);
        for (std::size_t i = 0; i < 2 * n; ++i)
            y[i] = sh.process (amp * std::sin (kTwoPi * (double) binK * (double) i / (double) n), st);
        return std::vector<double> (y.begin() + (long) n, y.end());
    };
    // Linear region: second order equals the first order and the plain curve (one-sample delay).
    const auto lin2 = run (ShapeType::HardClip, 2, 0.5, 1.0, 101), lin1 = run (ShapeType::HardClip, 1, 0.5, 1.0, 101);
    for (std::size_t i = 0; i < lin2.size(); ++i)
        REQUIRE (std::abs (lin2[i] - lin1[i]) < 1.0e-10); // rounding of the F2 differences
    // A 5.9 kHz tone (at 48 kHz, no oversampling), driven hard.
    for (auto type : { ShapeType::HardClip, ShapeType::Tanh, ShapeType::TriangleFold, ShapeType::AsymSoft })
    {
        const double drive = type == ShapeType::TriangleFold ? 3.0 : 4.0;
        const auto y1 = run (type, 1, 0.9, drive, 2015), y2 = run (type, 2, 0.9, drive, 2015);
        const double a1 = analyseTone (y1.data(), y1.size(), 2015).inharmonicDb();
        const double a2 = analyseTone (y2.data(), y2.size(), 2015).inharmonicDb();
        WARN (shapeName (type) << ": aliasing ADAA1 " << a1 << " dB, ADAA2 " << a2 << " dB");
        // The first-order path already averages its residuals over two samples (a two-sample box
        // kernel); the second order makes that kernel triangular: about 3 dB less aliasing on
        // clippers at this frequency, about 10 dB on the folder.
        REQUIRE (a2 < a1 - (type == ShapeType::TriangleFold ? 8.0 : 2.0));
        for (double v : y2)
            REQUIRE (std::isfinite (v));
    }
    // A moving bias (dynamic operating point) stays finite and close to first order.
    const auto b2 = run (ShapeType::AsymSoft, 2, 0.6, 3.0, 301, 0.2);
    for (double v : b2)
        REQUIRE (std::isfinite (v));
}
