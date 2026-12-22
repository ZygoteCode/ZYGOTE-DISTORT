// The four engines on the common module frame (docs/DSP_MATHEMATICS.md 4-5).
#include "DSP/Engine/ModuleGroup.h"
#include "DSP/Modules/DistortionModule.h"
#include "DSP/Modules/DriverModule.h"
#include "DSP/Modules/ExciterModule.h"
#include "DSP/Modules/SaturatorModule.h"
#include "DSP/Nonlinear/CircuitModels.h"
#include "DSP/Nonlinear/TriodeWdf.h"
#include "Support/Spectrum.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/generators/catch_generators_range.hpp>

#include <cmath>
#include <map>
#include <memory>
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

/** Modules run inside a ModuleGroup (one up/down sampling around them): one group per module. */
std::map<const ModuleBase*, std::unique_ptr<ModuleGroup>>& harnesses()
{
    static std::map<const ModuleBase*, std::unique_ptr<ModuleGroup>> h;
    return h;
}

void configureOversampling (ModuleBase& m, int stages, OversamplingQuality q)
{
    auto g = std::make_unique<ModuleGroup>();
    g->prepare (kFs);
    ModuleBase* mods[1] = { &m };
    const ModuleId ids[1] = { ModuleId::Distortion }; // the id only labels the member
    g->configure (mods, ids, 1, stages, q, false);
    harnesses()[&m] = std::move (g);
}

int latencyOf (const ModuleBase& m) { return harnesses().at (&m)->getLatency(); }

/** Runs a mono signal through a module (and its linear reference) in sub-blocks of 32. */
Rendered run (ModuleBase& m, const std::vector<double>& x)
{
    Rendered r { x, x };
    ModuleControl ctl;
    auto& g = *harnesses().at (&m);
    for (std::size_t off = 0; off < x.size(); off += kSubBlock)
    {
        const int n = (int) std::min<std::size_t> (kSubBlock, x.size() - off);
        double* pw[2] = { r.y.data() + off, nullptr };
        double* pt[2] = { r.twin.data() + off, nullptr };
        g.process (pw, pt, 1, n, ctl, nullptr);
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
    // FFT Spectral is scale-invariant (no small-signal regime): at 0 dB drive with no smear it
    // must be transparent instead (exact STFT round trip).
    p.shape = (type == DistortionType::RingModulation || type == DistortionType::FftSpectral) ? 0.0 : 0.5;
    m.setShaping (true, 0.5);
    m.setParameters (p);
    m.prepare (kFs);
    configureOversampling (m, stages, OversamplingQuality::High);
    m.setCommon (p.common, 0.0, false);
    const auto x = sine (1.0e-4, 101, 16384, 16384);
    const auto r = run (m, x);
    const double nd = nullDb (r.y, r.twin, 4096);
    INFO (distortionTypeName (type) << " stages " << stages << " null " << nd << " dB");
    // Two coupled transistor stages: their linear model is the ideal small-signal circuit, about
    // 50 dB below the signal at the highest rates.
    REQUIRE (nd < (type == DistortionType::TransistorFuzz ? -45.0 : -60.0));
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
        configureOversampling (m, stages, OversamplingQuality::High);
        m.setCommon (p.common, 0.0, false);
        const auto r = run (m, sine (1.0e-4, 101, 16384, 16384));
        const double nd = nullDb (r.y, r.twin, 4096);
        INFO (saturatorTypeName ((SaturatorType) t) << " stages " << stages << " null " << nd << " dB");
        // Magnetic hysteresis stays lossy and nonlinear at any level (Rayleigh region): its
        // linear model is the in-phase small-signal gain, about 50 dB below the signal.
        REQUIRE (nd < ((SaturatorType) t == SaturatorType::TapeHysteresis ? -45.0 : -60.0));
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
        configureOversampling (m, stages, OversamplingQuality::High);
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
        configureOversampling (m, 1, OversamplingQuality::High);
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
        configureOversampling (m, 1, OversamplingQuality::High);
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
        configureOversampling (m, 1, OversamplingQuality::High);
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
        configureOversampling (m, 1, OversamplingQuality::High);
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
    configureOversampling (m, 2, OversamplingQuality::High);
    m.setCommon (p.common, 0.0, false);
    m.reset(); // snap the smoothed wet level to its (bypassed) target
    const auto x = sine (0.5, 101, 16384, 4096);
    const auto r = run (m, x);
    const int L = latencyOf (m);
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
    configureOversampling (m, 2, OversamplingQuality::High);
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
        configureOversampling (m, 1, OversamplingQuality::High);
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
    p.amount = 0.8;
    p.saturation = 0.6;
    p.dynamicSensitivity = 0.0;
    m.setShaping (true, 0.5);
    m.setParameters (p);
    m.prepare (kFs);
    configureOversampling (m, 1, OversamplingQuality::High);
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

TEST_CASE ("Exciter modes generate in different bands", "[modules][harmonics]")
{
    // Generated energy (output minus the delayed input) for a tone, per mode.
    auto generated = [] (ExciterMode mode, std::size_t bin) {
        ExciterModule m;
        ExciterParams p;
        p.common = enabledCommon (0);
        p.mode = mode;
        p.amount = 0.8;
        p.saturation = 0.6;
        p.dynamicSensitivity = 0.0;
        m.setShaping (true, 0.5);
        m.setParameters (p);
        m.prepare (kFs);
        configureOversampling (m, 1, OversamplingQuality::High);
        m.setCommon (p.common, 0.0, false);
        const auto x = sine (0.3, bin, 16384, 65536);
        const auto r = run (m, x);
        const auto t = analyseTone (r.y.data() + 65536 - 16384, 16384, bin);
        return t.thdDb();
    };
    const std::size_t k300 = 102, k2k = 683, k8k = 2731; // ~300 Hz, 2 kHz, 8 kHz
    const double body300 = generated (ExciterMode::Body, k300), presence300 = generated (ExciterMode::Presence, k300);
    const double presence2k = generated (ExciterMode::Presence, k2k), air2k = generated (ExciterMode::Air, k2k), body2k = generated (ExciterMode::Body, k2k);
    const double air8k = generated (ExciterMode::Air, k8k);
    WARN ("300 Hz: Body " << body300 << " / Presence " << presence300 << " dB; 2 kHz: Presence " << presence2k << " / Air " << air2k
                          << " / Body " << body2k << " dB; 8 kHz: Air " << air8k << " dB");
    REQUIRE (body300 > presence300 + 20.0);
    REQUIRE (presence2k > air2k + 20.0);
    REQUIRE (presence2k > body2k + 20.0);
    REQUIRE (air8k > -60.0);
}

namespace
{
/** Music-like test material: two tones with a swelling envelope, plus a decaying noise burst. */
std::vector<double> mixedMaterial()
{
    std::vector<double> x (32768);
    std::mt19937 rng (11);
    std::normal_distribution<double> d (0.0, 1.0);
    for (std::size_t i = 0; i < x.size(); ++i)
    {
        const double t = (double) i / kFs;
        const double env = 0.25 + 0.2 * std::sin (kTwoPi * 3.0 * t);
        x[i] = env * (std::sin (kTwoPi * 220.0 * t) + 0.5 * std::sin (kTwoPi * 2900.0 * t));
        if (i > 16384 && i < 20000)
            x[i] += 0.3 * std::exp (-(double) (i - 16384) / 1500.0) * d (rng);
    }
    return x;
}

/** Every pair of outputs must differ by more than -50 dB (relative energy of the difference). */
void requireAllDistinct (const std::vector<std::vector<double>>& outs, const char* what)
{
    for (std::size_t a = 0; a < outs.size(); ++a)
        for (std::size_t b = a + 1; b < outs.size(); ++b)
        {
            INFO (what << " " << a << " vs " << b);
            REQUIRE (nullDb (outs[a], outs[b], 4096) > -50.0);
        }
}
} // namespace

TEST_CASE ("Every algorithm of every engine sounds different with default settings", "[modules]")
{
    const auto x = mixedMaterial();
    {
        std::vector<std::vector<double>> outs;
        for (int t = 0; t < (int) DistortionType::Count; ++t)
        {
            DistortionModule m;
            DistortionParams p;
            p.common = enabledCommon (2);
            p.common.driveDb = 12.0;
            p.type = (DistortionType) t;
            m.setShaping (true, 0.5);
            m.setParameters (p);
            m.prepare (kFs);
            configureOversampling (m, 2, OversamplingQuality::High);
            m.setCommon (p.common, 0.0, false);
            outs.push_back (run (m, x).y);
        }
        requireAllDistinct (outs, "distortion");
    }
    {
        std::vector<std::vector<double>> outs;
        for (int t = 0; t < (int) DriverMode::Count; ++t)
        {
            DriverModule m;
            DriverParams p;
            p.common = enabledCommon (1);
            p.common.driveDb = 12.0;
            p.mode = (DriverMode) t;
            m.setShaping (true, 0.5);
            m.setParameters (p);
            m.prepare (kFs);
            configureOversampling (m, 1, OversamplingQuality::High);
            m.setCommon (p.common, 0.0, false);
            outs.push_back (run (m, x).y);
        }
        requireAllDistinct (outs, "driver");
    }
    {
        std::vector<std::vector<double>> outs;
        for (int t = 0; t < (int) ExciterMode::Count; ++t)
        {
            ExciterModule m;
            ExciterParams p;
            p.common = enabledCommon (1);
            p.mode = (ExciterMode) t;
            p.amount = 0.6;
            m.setShaping (true, 0.5);
            m.setParameters (p);
            m.prepare (kFs);
            configureOversampling (m, 1, OversamplingQuality::High);
            m.setCommon (p.common, 0.0, false);
            outs.push_back (run (m, x).y);
        }
        requireAllDistinct (outs, "exciter");
    }
    {
        std::vector<std::vector<double>> outs;
        for (int t = 0; t < (int) SaturatorType::Count; ++t)
        {
            SaturatorModule m;
            SaturatorParams p;
            p.common = enabledCommon (1);
            p.common.driveDb = 12.0;
            p.type = (SaturatorType) t;
            m.setShaping (true, 0.5);
            m.setParameters (p);
            m.prepare (kFs);
            configureOversampling (m, 1, OversamplingQuality::High);
            m.setCommon (p.common, 0.0, false);
            outs.push_back (run (m, x).y);
        }
        requireAllDistinct (outs, "saturator");
    }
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
        configureOversampling (m, 1, OversamplingQuality::High);
        m.setCommon (p.common, 0.0, false);
        const auto r = run (m, sine (0.5, 101, 16384, 32768));
        double s = 0.0;
        for (std::size_t i = 16384; i < r.y.size(); ++i)
            s += r.y[i] * r.y[i];
        return 10.0 * std::log10 (s / 16384.0);
    };
    REQUIRE (rmsOut (1.0) < rmsOut (0.0) - 1.0);
}



TEST_CASE ("FFT Spectral: transparent at 0 dB, scale-invariant when driven, energy kept", "[modules][spectral]")
{
    auto make = [] (DistortionModule& m, double driveDb, double shape) {
        DistortionParams p;
        p.common = enabledCommon (0);
        p.common.driveDb = driveDb;
        p.type = DistortionType::FftSpectral;
        p.shape = shape;
        m.setShaping (true, 0.0);
        m.setParameters (p);
        m.prepare (kFs);
        configureOversampling (m, 0, OversamplingQuality::High);
        m.setCommon (p.common, 0.0, false);
        m.reset();
    };
    std::mt19937 rng (4);
    std::normal_distribution<double> d (0.0, 0.05);
    std::vector<double> x (32768);
    for (std::size_t i = 0; i < x.size(); ++i)
        x[i] = 0.3 * std::sin (kTwoPi * 440.0 * (double) i / kFs) + d (rng);
    DistortionModule a, b;
    make (a, 18.0, 0.3);
    make (b, 18.0, 0.3);
    std::vector<double> xs (x.size());
    for (std::size_t i = 0; i < x.size(); ++i)
        xs[i] = 0.01 * x[i];
    const auto ya = run (a, x);
    const auto yb = run (b, xs);
    // Driven: the spectrum is reshaped (far from the linear reference)...
    REQUIRE (nullDb (ya.y, ya.twin, 8192) > -20.0);
    // ...but the process is homogeneous: 40 dB less input, exactly 40 dB less output.
    std::vector<double> scaled (yb.y.size());
    for (std::size_t i = 0; i < scaled.size(); ++i)
        scaled[i] = 100.0 * yb.y[i];
    const double hom = nullDb (scaled, ya.y, 8192);
    WARN ("FFT Spectral homogeneity null " << hom << " dB");
    REQUIRE (hom < -80.0);
    // Frame energy is kept (within the ceiling's gentle knee).
    double ex = 0.0, ey = 0.0;
    for (std::size_t i = 8192; i < x.size(); ++i)
    {
        ex += ya.twin[i] * ya.twin[i];
        ey += ya.y[i] * ya.y[i];
    }
    WARN ("FFT Spectral energy change " << 10.0 * std::log10 (ey / ex) << " dB");
    REQUIRE (std::abs (10.0 * std::log10 (ey / ex)) < 1.5);
}

TEST_CASE ("Chebyshev Level Lock keeps the harmonic amounts independent of the level", "[modules][harmonics]")
{
    auto h3At = [] (bool lock, double amp) {
        DistortionModule m;
        DistortionParams p;
        p.common = enabledCommon (1);
        p.type = DistortionType::Chebyshev;
        p.harmonics = { 0.0, 0.0, 0.0, 0.3, 0.0, 0.0, 0.0 };
        p.chebyshevLevelLock = lock;
        m.setShaping (true, 0.5);
        m.setParameters (p);
        m.prepare (kFs);
        configureOversampling (m, 1, OversamplingQuality::High);
        m.setCommon (p.common, 0.0, false);
        const auto r = run (m, sine (amp, 101, 16384, 32768));
        const auto t = analyseTone (r.y.data() + 16384, 16384, 101);
        return t.harmonicDb (3);
    };
    const double lockLoud = h3At (true, 0.5), lockQuiet = h3At (true, 0.03);
    const double freeLoud = h3At (false, 0.5), freeQuiet = h3At (false, 0.03);
    WARN ("H3 locked " << lockLoud << " / " << lockQuiet << " dB, free " << freeLoud << " / " << freeQuiet << " dB");
    REQUIRE (std::abs (lockLoud - lockQuiet) < 1.0);
    REQUIRE (freeLoud - freeQuiet > 10.0);
}

TEST_CASE ("Tape Hysteresis: odd harmonics grow with drive; wow and flutter reach the linear paths", "[modules][tape]")
{
    auto render = [] (double driveDb, double wow, double flutter, double amp) {
        SaturatorModule m;
        SaturatorParams p;
        p.common = enabledCommon (2);
        p.common.driveDb = driveDb;
        p.type = SaturatorType::TapeHysteresis;
        p.wow = wow;
        p.flutter = flutter;
        m.setShaping (true, 0.5);
        m.setParameters (p);
        m.prepare (kFs);
        configureOversampling (m, 2, OversamplingQuality::High);
        m.setCommon (p.common, 0.0, false);
        return run (m, sine (amp, 101, 16384, 32768));
    };
    const auto soft = render (0.0, 0.0, 0.0, 0.03), hard = render (18.0, 0.0, 0.0, 0.03);
    const auto ts = analyseTone (soft.y.data() + 16384, 16384, 101), th = analyseTone (hard.y.data() + 16384, 16384, 101);
    WARN ("tape H3 " << ts.harmonicDb (3) << " -> " << th.harmonicDb (3) << " dB, H2 " << th.harmonicDb (2) << " dB");
    REQUIRE (th.harmonicDb (3) > ts.harmonicDb (3) + 6.0);
    REQUIRE (th.harmonicDb (2) < th.harmonicDb (3) - 20.0); // symmetric loop: odd harmonics
    // With wow and flutter the processed path and its reference share the modulated delay.
    const auto wobble = render (0.0, 1.0, 1.0, 1.0e-4);
    const double nd = nullDb (wobble.y, wobble.twin, 8192);
    WARN ("tape with wow/flutter small-signal null " << nd << " dB");
    REQUIRE (nd < -40.0);
    for (double v : render (24.0, 1.0, 1.0, 0.9).y)
        REQUIRE (std::isfinite (v));
}

TEST_CASE ("Triode WDF: plausible operating point, unity small-signal gain, asymmetric overdrive", "[modules][triode]")
{
    TriodeWdf t;
    t.prepare (96000.0);
    WARN ("12AX7 stage: Vp " << t.platePlateDc() << " V, Vk " << t.cathodeDc() << " V, gain " << t.smallSignalGain());
    REQUIRE (t.platePlateDc() > 120.0);
    REQUIRE (t.platePlateDc() < 220.0);
    REQUIRE (t.cathodeDc() > 0.4);
    REQUIRE (t.cathodeDc() < 2.5);
    REQUIRE (t.smallSignalGain() < -30.0);
    REQUIRE (t.smallSignalGain() > -80.0);
    // Small grid signal: the normalised output follows it (1 kHz, after the coupling high-pass settles).
    std::vector<double> x (96000), y (x.size());
    for (std::size_t i = 0; i < x.size(); ++i)
    {
        x[i] = 0.001 * std::sin (kTwoPi * 1000.0 * (double) i / 96000.0);
        y[i] = t.process (x[i]);
    }
    REQUIRE (nullDb (y, x, 48000) < -30.0);
    // Large swing: cut-off and grid conduction clip the two half-waves differently (even harmonics).
    t.reset();
    const std::size_t frame = 16384, bin = 171; // ~1 kHz at 96 kHz
    std::vector<double> big (frame * 2), out (big.size());
    for (std::size_t i = 0; i < big.size(); ++i)
    {
        big[i] = 4.0 * std::sin (kTwoPi * (double) bin * (double) i / (double) frame);
        out[i] = t.process (big[i]);
        REQUIRE (std::isfinite (out[i]));
    }
    const auto a = analyseTone (out.data() + frame, frame, bin);
    WARN ("triode overdrive H2 " << a.harmonicDb (2) << " dB, H3 " << a.harmonicDb (3) << " dB");
    REQUIRE (a.harmonicDb (2) > -30.0);
}

TEST_CASE ("Driver Triode (WDF) mode follows its linear reference at small levels", "[modules][triode]")
{
    DriverModule m;
    DriverParams p;
    p.common = enabledCommon (2);
    p.mode = DriverMode::TriodeWdf;
    p.stageGainDb = 0.0;
    m.setShaping (true, 0.5);
    m.setParameters (p);
    m.prepare (kFs);
    configureOversampling (m, 1, OversamplingQuality::High);
    m.setCommon (p.common, 0.0, false);
    const auto r = run (m, sine (1.0e-5, 101, 16384, 16384));
    const double nd = nullDb (r.y, r.twin, 8192);
    double ey = 0.0, et = 0.0, ex = 0.0, dc = 0.0;
    for (std::size_t i = 8192; i < r.y.size(); ++i)
    {
        ey += r.y[i] * r.y[i];
        et += r.twin[i] * r.twin[i];
        dc += r.y[i];
    }
    for (double v : sine (1.0e-5, 101, 16384, 16384))
        ex += v * v;
    WARN ("Triode (WDF) small-signal null " << nd << " dB; rms y " << std::sqrt (ey / 8192) << " twin " << std::sqrt (et / 8192)
                                            << " in " << std::sqrt (ex / 16384) << " mean y " << dc / 8192);
    REQUIRE (nd < -50.0);
    for (double v : run (m, sine (0.9, 101, 16384, 16384)).y)
        REQUIRE (std::isfinite (v));
}




namespace
{
DistortionModule& makeDistortion (DistortionModule& m, DistortionType t, double driveDb, double shape = 0.5, double symmetry = 0.0,
                                  double bias = 0.0)
{
    DistortionParams p;
    p.common = enabledCommon (2);
    p.common.driveDb = driveDb;
    p.type = t;
    p.shape = shape;
    p.symmetry = symmetry;
    p.bias = bias;
    m.setShaping (true, 0.5);
    m.setParameters (p);
    m.prepare (kFs);
    configureOversampling (m, 2, OversamplingQuality::High);
    m.setCommon (p.common, 0.0, false);
    return m;
}
} // namespace

TEST_CASE ("Circuit solvers: Wright omega start, exact roots", "[modules][circuits]")
{
    // w + ln w = x across the range the solvers use.
    for (double x = -40.0; x <= 400.0; x += 0.37)
    {
        const double w = circuit::wrightOmega (x);
        REQUIRE (w > 0.0);
        REQUIRE (std::abs (w + std::log (w) - x) < 1.0e-12 * std::max (1.0, std::abs (x)));
    }
    // The diode pair's root matches a bisection to 1e-12 V, symmetric and asymmetric.
    for (double vr : { 1.752 * circuit::kVt, 3.0 * 1.752 * circuit::kVt })
    {
        circuit::DiodePair d;
        d.vr = vr;
        for (double r0 : { 100.0, 2200.0, 47000.0 })
            for (double a = -12.0; a <= 12.0; a += 0.0137)
            {
                double lo = std::min (0.0, a), hi = std::max (0.0, a);
                for (int k = 0; k < 200; ++k)
                {
                    const double m = 0.5 * (lo + hi);
                    (m + r0 * d.current (m) - a > 0.0 ? hi : lo) = m;
                }
                const double v = d.solve (a, r0, 0.0);
                REQUIRE (std::abs (v - 0.5 * (lo + hi)) < 1.0e-12);
            }
    }
}

TEST_CASE ("Diode clipper: symmetric pair gives odd harmonics, asymmetric adds even ones", "[modules][circuits]")
{
    DistortionModule a, b;
    makeDistortion (a, DistortionType::DiodeClipper, 12.0, 0.6, 0.0);
    makeDistortion (b, DistortionType::DiodeClipper, 12.0, 0.6, 0.8);
    const auto x = sine (0.5, 101, 16384, 32768);
    const auto ta = analyseTone (run (a, x).y.data() + 16384, 16384, 101);
    const auto tb = analyseTone (run (b, x).y.data() + 16384, 16384, 101);
    WARN ("diode clipper H2/H3: symmetric " << ta.harmonicDb (2) << " / " << ta.harmonicDb (3) << " dB, asymmetric " << tb.harmonicDb (2)
                                           << " / " << tb.harmonicDb (3) << " dB");
    REQUIRE (ta.harmonicDb (3) > -40.0);
    REQUIRE (ta.harmonicDb (2) < ta.harmonicDb (3) - 40.0);
    REQUIRE (tb.harmonicDb (2) > -40.0);
}

TEST_CASE ("Op-amp clipper: the gain pot sets the distortion; output bounded", "[modules][circuits]")
{
    DistortionModule lo, hi;
    makeDistortion (lo, DistortionType::OpAmpClipper, 0.0, 0.0);
    makeDistortion (hi, DistortionType::OpAmpClipper, 0.0, 1.0);
    const auto x = sine (0.3, 101, 16384, 32768);
    const auto tl = analyseTone (run (lo, x).y.data() + 16384, 16384, 101);
    const auto th = analyseTone (run (hi, x).y.data() + 16384, 16384, 101);
    WARN ("op-amp clipper THD: low gain " << tl.thdDb() << " dB, high gain " << th.thdDb() << " dB");
    REQUIRE (th.thdDb() > tl.thdDb() + 6.0);
    for (double v : run (hi, sine (1.0, 101, 16384, 16384)).y)
        REQUIRE (std::abs (v) < 8.0);
}

TEST_CASE ("Transistor fuzz: heavy clipping and bias shift after loud passages", "[modules][circuits]")
{
    DistortionModule m;
    makeDistortion (m, DistortionType::TransistorFuzz, 24.0, 0.5, 0.0, 0.0);
    const auto x = sine (0.5, 101, 16384, 32768);
    const auto r = run (m, x);
    const auto t = analyseTone (r.y.data() + 16384, 16384, 101);
    WARN ("fuzz THD " << t.thdDb() << " dB");
    REQUIRE (t.thdDb() > -15.0);
    for (double v : r.y)
        REQUIRE (std::isfinite (v));
    // A burst charges the coupling capacitors through the base-emitter junctions: right after it
    // a small tone sees shifted operating points (memory), and the circuit recovers within about
    // 100 ms (the coupling time constants).
    DistortionModule rest, hit;
    makeDistortion (rest, DistortionType::TransistorFuzz, 24.0);
    makeDistortion (hit, DistortionType::TransistorFuzz, 24.0);
    std::vector<double> quiet (9600), burst (9600);
    for (std::size_t i = 0; i < quiet.size(); ++i)
    {
        const double s = std::sin (kTwoPi * 220.0 * (double) i / kFs);
        quiet[i] = 0.01 * s;
        burst[i] = i < 2400 ? 1.0 * s : 0.01 * s;
    }
    const auto yq = run (rest, quiet).y, yb = run (hit, burst).y;
    auto ratioDb = [&] (std::size_t a, std::size_t b) {
        double eq = 0.0, eb = 0.0;
        for (std::size_t i = a; i < b; ++i)
        {
            eq += yq[i] * yq[i];
            eb += yb[i] * yb[i];
        }
        return 10.0 * std::log10 (eb / eq);
    };
    WARN ("fuzz small tone after a burst: " << ratioDb (2600, 3600) << " dB vs rested, 150 ms later " << ratioDb (8600, 9600) << " dB");
    REQUIRE (std::abs (ratioDb (2600, 3600)) > 1.0);
    REQUIRE (std::abs (ratioDb (8600, 9600)) < 1.0);
}

TEST_CASE ("Power amp: sag compresses loud passages; linear reference at small levels", "[modules][circuits]")
{
    auto make = [] (DriverModule& m, double sag, double driveDb) {
        DriverParams p;
        p.common = enabledCommon (1);
        p.common.driveDb = driveDb;
        p.mode = DriverMode::PowerAmp;
        p.stageGainDb = 0.0;
        p.sag = sag;
        m.setShaping (true, 0.5);
        m.setParameters (p);
        m.prepare (kFs);
        configureOversampling (m, 1, OversamplingQuality::High);
        m.setCommon (p.common, 0.0, false);
        m.reset(); // snap the drive smoothing: the level change below is the sag alone
    };
    DriverModule small;
    make (small, 0.5, 0.0);
    const auto r = run (small, sine (1.0e-4, 101, 16384, 16384));
    const double nd = nullDb (r.y, r.twin, 8192);
    WARN ("power amp small-signal null " << nd << " dB");
    REQUIRE (nd < -50.0);
    DriverModule dry, sag;
    make (dry, 0.0, 9.0);
    make (sag, 1.0, 9.0);
    const auto x = sine (0.8, 101, 16384, 24000);
    const auto yd = run (dry, x).y, ys = run (sag, x).y;
    auto rmsAt = [] (const std::vector<double>& y, std::size_t a, std::size_t b) {
        double e = 0.0;
        for (std::size_t i = a; i < b; ++i)
            e += y[i] * y[i];
        return 10.0 * std::log10 (e / (double) (b - a));
    };
    // 162-sample period. The onset passes almost untouched; the sustained tone sags ("bloom").
    const double onset = rmsAt (ys, 0, 324) - rmsAt (yd, 0, 324);
    const double held = rmsAt (ys, 21600, 22086) - rmsAt (yd, 21600, 22086);
    WARN ("power amp with full sag vs none: onset " << onset << " dB, after 0.45 s " << held << " dB");
    REQUIRE (onset > -0.5);
    REQUIRE (held < -1.5);
    const auto t = analyseTone (yd.data() + 7600, 16384, 101);
    REQUIRE (t.harmonicDb (2) < t.harmonicDb (3) - 20.0); // push-pull: even harmonics cancel
}

TEST_CASE ("Transformer hysteresis: low frequencies saturate first", "[modules][circuits]")
{
    auto thdAt = [] (std::size_t bin) {
        SaturatorModule m;
        SaturatorParams p;
        p.common = enabledCommon (1);
        p.common.driveDb = 9.0;
        p.type = SaturatorType::TransformerHysteresis;
        m.setShaping (true, 0.5);
        m.setParameters (p);
        m.prepare (kFs);
        configureOversampling (m, 1, OversamplingQuality::High);
        m.setCommon (p.common, 0.0, false);
        const auto r = run (m, sine (0.5, bin, 16384, 32768));
        return analyseTone (r.y.data() + 16384, 16384, bin).thdDb();
    };
    const double low = thdAt (17), high = thdAt (683); // about 50 Hz and 2 kHz
    WARN ("transformer hysteresis THD: 50 Hz " << low << " dB, 2 kHz " << high << " dB");
    REQUIRE (low > high + 15.0);
}
