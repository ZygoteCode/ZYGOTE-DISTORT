// The four engines on the common module frame (docs/DSP_MATHEMATICS.md 4-5).
#include "DSP/Modules/DistortionModule.h"
#include "DSP/Modules/DriverModule.h"
#include "DSP/Modules/ExciterModule.h"
#include "DSP/Modules/SaturatorModule.h"
#include "Support/Spectrum.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/generators/catch_generators_range.hpp>

#include <cmath>
#include <random>
#include <vector>

using namespace zygote::distort::dsp;
using namespace zygote::test;

namespace
{
constexpr double kFs = 48000.0;

struct Rendered
{
    std::vector<double> y, twin;
};

/** Runs a mono signal through a module (and its linear reference) in sub-blocks of 32. */
Rendered run (ModuleBase& m, const std::vector<double>& x)
{
    Rendered r { x, x };
    ModuleControl ctl;
    for (std::size_t off = 0; off < x.size(); off += kSubBlock)
    {
        const int n = (int) std::min<std::size_t> (kSubBlock, x.size() - off);
        double* pw[2] = { r.y.data() + off, nullptr };
        double* pt[2] = { r.twin.data() + off, nullptr };
        m.process (pw, 1, n, ctl);
        m.processLinear (pt, 1, n);
    }
    return r;
}

std::vector<double> sine (double amp, std::size_t binK, std::size_t frame, std::size_t length)
{
    std::vector<double> x (length);
    for (std::size_t i = 0; i < length; ++i)
        x[i] = amp * std::sin (kTwoPi * (double) binK * (double) i / (double) frame);
    return x;
}

double nullDb (const std::vector<double>& a, const std::vector<double>& b, std::size_t from)
{
    double e = 0.0, r = 0.0;
    for (std::size_t i = from; i < a.size(); ++i)
    {
        e += (a[i] - b[i]) * (a[i] - b[i]);
        r += b[i] * b[i];
    }
    return 10.0 * std::log10 (std::max (e, 1.0e-30) / std::max (r, 1.0e-30));
}

ModuleCommonParams enabledCommon (int oversampling)
{
    ModuleCommonParams c;
    c.enabled = true;
    c.oversampling = oversampling;
    return c;
}
} // namespace

TEST_CASE ("Distortion: small signals follow the linear reference exactly (latency and twin)", "[modules][twin]")
{
    const int t = GENERATE (range (0, (int) DistortionType::Count));
    const auto type = (DistortionType) t;
    // Algorithms whose small-signal behaviour is not linear by design.
    if (type == DistortionType::Rectifier || type == DistortionType::FullWave || type == DistortionType::HalfWave
        || type == DistortionType::Quantization || type == DistortionType::BitReduction || type == DistortionType::SampleRateReduction
        || type == DistortionType::Feedback || type == DistortionType::FrequencyModulation)
        return;
    const int stages = GENERATE (0, 2);
    DistortionModule m;
    DistortionParams p;
    p.common = enabledCommon (0);
    p.type = type;
    p.shape = type == DistortionType::RingModulation ? 0.0 : 0.5;
    m.setShaping (true, 0.5);
    m.setParameters (p);
    m.prepare (kFs);
    m.configureOversampling (stages, OversamplingQuality::High);
    m.setCommon (p.common, 0.0, false);
    const auto x = sine (1.0e-4, 101, 16384, 16384);
    const auto r = run (m, x);
    const double nd = nullDb (r.y, r.twin, 4096);
    INFO (distortionTypeName (type) << " stages " << stages << " null " << nd << " dB");
    REQUIRE (nd < -60.0);
}

TEST_CASE ("Saturator and Driver: small signals follow the linear reference", "[modules][twin]")
{
    const int stages = GENERATE (0, 1);
    for (int t = 0; t < (int) SaturatorType::Count; ++t)
    {
        SaturatorModule m;
        SaturatorParams p;
        p.common = enabledCommon (0);
        p.type = (SaturatorType) t;
        m.setShaping (true, 0.5);
        m.setParameters (p);
        m.prepare (kFs);
        m.configureOversampling (stages, OversamplingQuality::High);
        m.setCommon (p.common, 0.0, false);
        const auto r = run (m, sine (1.0e-4, 101, 16384, 16384));
        const double nd = nullDb (r.y, r.twin, 4096);
        INFO (saturatorTypeName ((SaturatorType) t) << " stages " << stages << " null " << nd << " dB");
        REQUIRE (nd < -60.0);
    }
    for (int md = 0; md < (int) DriverMode::Count; ++md)
    {
        DriverModule m;
        DriverParams p;
        p.common = enabledCommon (0);
        p.mode = (DriverMode) md;
        p.stageGainDb = 0.0;
        m.setShaping (true, 0.5);
        m.setParameters (p);
        m.prepare (kFs);
        m.configureOversampling (stages, OversamplingQuality::High);
        m.setCommon (p.common, 0.0, false);
        const auto r = run (m, sine (1.0e-5, 101, 16384, 16384));
        const double nd = nullDb (r.y, r.twin, 4096);
        INFO (driverModeName ((DriverMode) md) << " stages " << stages << " null " << nd << " dB");
        REQUIRE (nd < -50.0);
    }
}

TEST_CASE ("Every module and algorithm stays finite and bounded at extreme drive", "[modules][stability]")
{
    std::mt19937 rng (7);
    std::normal_distribution<double> nd (0.0, 0.7);
    std::vector<double> x (8192);
    for (auto& v : x)
        v = nd (rng);
    x[100] = 1.0e6;
    x[200] = -1.0e6;
    auto check = [&] (ModuleBase& m, const char* name) {
        const auto r = run (m, x);
        for (std::size_t i = 0; i < x.size(); ++i)
        {
            INFO (name << " i=" << i << " y=" << r.y[i]);
            REQUIRE (std::isfinite (r.y[i]));
            REQUIRE (std::isfinite (r.twin[i]));
            REQUIRE (std::abs (r.y[i]) < 1.0e7);
        }
    };
    for (int t = 0; t < (int) DistortionType::Count; ++t)
    {
        DistortionModule m;
        DistortionParams p;
        p.common = enabledCommon (2);
        p.common.driveDb = 40.0;
        p.type = (DistortionType) t;
        p.feedback = 0.9;
        p.bias = 0.8;
        m.setShaping (true, 0.5);
        m.setParameters (p);
        m.prepare (kFs);
        m.configureOversampling (1, OversamplingQuality::High);
        m.setCommon (p.common, 0.0, false);
        check (m, distortionTypeName ((DistortionType) t));
    }
    for (int t = 0; t < (int) SaturatorType::Count; ++t)
    {
        SaturatorModule m;
        SaturatorParams p;
        p.common = enabledCommon (2);
        p.common.driveDb = 40.0;
        p.type = (SaturatorType) t;
        p.bias = 0.8;
        p.noiseDb = -60.0;
        m.setShaping (true, 0.5);
        m.setParameters (p);
        m.prepare (kFs);
        m.configureOversampling (1, OversamplingQuality::High);
        m.setCommon (p.common, 0.0, false);
        check (m, saturatorTypeName ((SaturatorType) t));
    }
    for (int md = 0; md < (int) DriverMode::Count; ++md)
    {
        DriverModule m;
        DriverParams p;
        p.common = enabledCommon (2);
        p.common.driveDb = 40.0;
        p.mode = (DriverMode) md;
        p.stages = 4;
        p.sag = 1.0;
        p.compression = 1.0;
        m.setShaping (true, 0.5);
        m.setParameters (p);
        m.prepare (kFs);
        m.configureOversampling (1, OversamplingQuality::High);
        m.setCommon (p.common, 0.0, false);
        check (m, driverModeName ((DriverMode) md));
    }
    for (int md = 0; md < (int) ExciterMode::Count; ++md)
    {
        ExciterModule m;
        ExciterParams p;
        p.common = enabledCommon (2);
        p.common.driveDb = 40.0;
        p.mode = (ExciterMode) md;
        p.amount = 1.0;
        p.saturation = 1.0;
        m.setShaping (true, 0.5);
        m.setParameters (p);
        m.prepare (kFs);
        m.configureOversampling (1, OversamplingQuality::High);
        m.setCommon (p.common, 0.0, false);
        check (m, exciterModeName ((ExciterMode) md));
    }
}

TEST_CASE ("Module bypass outputs the input delayed by the module latency (bit-exact)", "[modules]")
{
    SaturatorModule m;
    SaturatorParams p;
    p.common = enabledCommon (0);
    p.common.bypass = true;
    p.common.driveDb = 24.0;
    m.setShaping (true, 0.5);
    m.setParameters (p);
    m.prepare (kFs);
    m.configureOversampling (2, OversamplingQuality::High);
    m.setCommon (p.common, 0.0, false);
    m.reset(); // snap the smoothed wet level to its (bypassed) target
    const auto x = sine (0.5, 101, 16384, 4096);
    const auto r = run (m, x);
    const int L = m.getLatency();
    for (std::size_t i = (std::size_t) L; i < x.size(); ++i)
        REQUIRE (r.y[i] == x[i - (std::size_t) L]);
}

TEST_CASE ("Distortion even/odd control: odd-only output has no even harmonics", "[modules][harmonics]")
{
    DistortionModule m;
    DistortionParams p;
    p.common = enabledCommon (0);
    p.common.driveDb = 12.0;
    p.type = DistortionType::AsymmetricClip;
    p.evenOdd = -1.0;
    m.setShaping (false, 0.5);
    m.setParameters (p);
    m.prepare (kFs);
    m.configureOversampling (2, OversamplingQuality::High);
    m.setCommon (p.common, 0.0, false);
    const auto r = run (m, sine (0.5, 101, 16384, 32768));
    const auto t = analyseTone (r.y.data() + 16384, 16384, 101);
    REQUIRE (t.harmonicDb (3) > -60.0);
    REQUIRE (t.harmonicDb (2) < -100.0);
    REQUIRE (t.harmonicDb (4) < -100.0);
}

TEST_CASE ("Transformer saturation acts on low frequencies first", "[modules][harmonics]")
{
    auto thdAt = [] (std::size_t bin) {
        SaturatorModule m;
        SaturatorParams p;
        p.common = enabledCommon (0);
        p.common.driveDb = 18.0;
        p.type = SaturatorType::Transformer;
        m.setShaping (true, 1.0);
        m.setParameters (p);
        m.prepare (kFs);
        m.configureOversampling (1, OversamplingQuality::High);
        m.setCommon (p.common, 0.0, false);
        const auto r = run (m, sine (0.25, bin, 16384, 65536));
        return analyseTone (r.y.data() + 65536 - 16384, 16384, bin).thdDb();
    };
    const double low = thdAt (17);   // ~50 Hz
    const double high = thdAt (683); // ~2 kHz
    WARN ("THD 50 Hz " << low << " dB, 2 kHz " << high << " dB");
    REQUIRE (low > high + 10.0);
}

TEST_CASE ("Exciter adds components above its band and leaves the fundamental untouched", "[modules][harmonics]")
{
    ExciterModule m;
    ExciterParams p;
    p.common = enabledCommon (0);
    p.mode = ExciterMode::Presence;
    p.lowLimitHz = 1500.0;
    p.highLimitHz = 12000.0;
    p.focusHz = 2500.0;
    p.amount = 0.8;
    p.saturation = 0.6;
    p.dynamicSensitivity = 0.0;
    m.setShaping (true, 0.5);
    m.setParameters (p);
    m.prepare (kFs);
    m.configureOversampling (1, OversamplingQuality::High);
    m.setCommon (p.common, 0.0, false);
    // 2 kHz tone (bin 683 of 16384): harmonics appear at 4 and 6 kHz, the fundamental stays.
    const auto x = sine (0.3, 683, 16384, 65536);
    const auto r = run (m, x);
    const auto tin = analyseTone (x.data() + 65536 - 16384, 16384, 683);
    const auto tout = analyseTone (r.y.data() + 65536 - 16384, 16384, 683);
    WARN ("fundamental change " << 20.0 * std::log10 (tout.fundamental / tin.fundamental) << " dB, H2 " << tout.harmonicDb (2)
                                << " dB, H3 " << tout.harmonicDb (3) << " dB");
    REQUIRE (std::abs (20.0 * std::log10 (tout.fundamental / tin.fundamental)) < 0.5);
    REQUIRE (std::max (tout.harmonicDb (2), tout.harmonicDb (3)) > -40.0);
    // A low tone outside the band gets nothing added.
    m.reset();
    const auto xl = sine (0.3, 34, 16384, 65536); // ~100 Hz
    const auto rl = run (m, xl);
    const auto tl = analyseTone (rl.y.data() + 65536 - 16384, 16384, 34);
    REQUIRE (tl.thdDb() < -60.0);
}

TEST_CASE ("Driver sag compresses loud passages", "[modules]")
{
    auto rmsOut = [] (double sag) {
        DriverModule m;
        DriverParams p;
        p.common = enabledCommon (0);
        p.common.driveDb = 12.0;
        p.mode = DriverMode::Tube;
        p.sag = sag;
        m.setShaping (true, 0.0);
        m.setParameters (p);
        m.prepare (kFs);
        m.configureOversampling (1, OversamplingQuality::High);
        m.setCommon (p.common, 0.0, false);
        const auto r = run (m, sine (0.5, 101, 16384, 32768));
        double s = 0.0;
        for (std::size_t i = 16384; i < r.y.size(); ++i)
            s += r.y[i] * r.y[i];
        return 10.0 * std::log10 (s / 16384.0);
    };
    REQUIRE (rmsOut (1.0) < rmsOut (0.0) - 1.0);
}

