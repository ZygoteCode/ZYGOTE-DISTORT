// ZHIA engine: routing, latency, multiband, stereo, reconstruction, controllers, real-time
// contract (docs/ARCHITECTURE.md, docs/MEASUREMENT_PROTOCOL.md).
#include "DSP/Engine/BandWorkers.h"
#include "DSP/Engine/ZhiaEngine.h"
#include "DSP/Filters/Cabinet.h"
#include "Support/AllocationCounter.h"
#include "Support/Spectrum.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <cmath>
#include <memory>
#include <random>
#include <vector>

using namespace zygote::distort::dsp;
using namespace zygote::test;

namespace
{
constexpr double kFs = 48000.0;
using Stereo = std::vector<std::vector<float>>;

Stereo noiseSignal (std::size_t n, unsigned seed, double rms)
{
    std::mt19937 rng (seed);
    std::normal_distribution<double> d (0.0, rms);
    Stereo s (2, std::vector<float> (n));
    for (std::size_t i = 0; i < n; ++i)
    {
        s[0][i] = (float) d (rng);
        s[1][i] = (float) (0.6 * s[0][i] + 0.4 * d (rng));
    }
    return s;
}

Stereo sineSignal (std::size_t n, std::size_t binK, std::size_t frame, double amp)
{
    Stereo s (2, std::vector<float> (n));
    for (std::size_t i = 0; i < n; ++i)
        s[0][i] = s[1][i] = (float) (amp * std::sin (kTwoPi * (double) binK * (double) i / (double) frame));
    return s;
}

Stereo render (ZhiaEngine& e, Stereo x, int block, unsigned randomSeed = 0)
{
    std::mt19937 rng (randomSeed);
    std::uniform_int_distribution<int> len (1, 700);
    for (std::size_t off = 0; off < x[0].size();)
    {
        const int n = (int) std::min<std::size_t> ((std::size_t) (randomSeed ? len (rng) : block), x[0].size() - off);
        float* p[2] = { x[0].data() + off, x[1].data() + off };
        e.process (p, 2, n);
        off += (std::size_t) n;
    }
    return x;
}

std::unique_ptr<ZhiaEngine> makeEngine (const EngineParams& p)
{
    auto e = std::make_unique<ZhiaEngine>();
    e->setParameters (p);
    e->prepare (kFs, 512, 2);
    return e;
}

EngineParams fullParams()
{
    EngineParams p;
    p.distortion.common.enabled = true;
    p.distortion.common.driveDb = 12.0;
    p.distortion.type = DistortionType::TubeInspired;
    p.driver.common.enabled = true;
    p.driver.common.driveDb = 6.0;
    p.exciter.common.enabled = true;
    p.exciter.amount = 0.4;
    p.saturator.common.enabled = true;
    p.saturator.common.driveDb = 6.0;
    p.saturator.type = SaturatorType::Tape;
    p.bands = 3;
    p.zhia.intelligence = IntelligenceMode::Adaptive;
    p.zhia.budgetEnabled = true;
    p.zhia.conflict = ConflictMode::Guard;
    p.zhia.dynamicsAmount = 0.5;
    p.zhia.attackDriveDb = -6.0;
    p.zhia.transientMode = TransientMode::Punch;
    p.preEq.enabled = true;
    p.preEq.hpSlope = 2;
    p.postEq.enabled = true;
    p.postEq.highShelfDb = -2.0;
    p.autoGain = true;
    p.stereo = StereoMode::MidSide;
    p.harmonicSpread = 0.5;
    return p;
}
} // namespace

TEST_CASE ("With no module enabled the engine is an exact one-sample delay", "[engine][transparency]")
{
    EngineParams p;
    auto e = makeEngine (p);
    REQUIRE (e->getLatencySamples() == 1);
    const auto x = noiseSignal (6000, 1, 0.3);
    const auto y = render (*e, x, 256);
    for (int c = 0; c < 2; ++c)
        for (std::size_t i = 1; i < x[0].size(); ++i)
            REQUIRE (y[(std::size_t) c][i] == x[(std::size_t) c][i - 1]);
}

TEST_CASE ("Reported latency matches the measured delay for every topology", "[engine][latency]")
{
    const auto topo = GENERATE (Topology::Serial, Topology::Parallel, Topology::Split);
    // Modules with a flat linear response (the Driver's tone filters would move the impulse peak).
    EngineParams p;
    p.topology = topo;
    p.distortion.common.enabled = true;
    p.saturator.common.enabled = true;
    p.saturator.common.oversampling = 3; // 4x
    p.saturator.type = SaturatorType::Soft;
    p.exciter.common.enabled = true;
    p.exciter.common.oversampling = 2;   // 2x
    p.driveCompensation = 1.0;
    auto e = makeEngine (p);
    const int L = e->getLatencySamples();
    REQUIRE (L == e->latencyFor (p));
    Stereo x (2, std::vector<float> (4096, 0.0f));
    x[0][1000] = x[1][1000] = 1.0e-4f; // small: every stage is in its linear region
    const auto y = render (*e, x, 512);
    std::size_t peak = 0;
    for (std::size_t i = 0; i < y[0].size(); ++i)
        if (std::abs (y[0][i]) > std::abs (y[0][peak]))
            peak = i;
    INFO ("topology " << (int) topo << " latency " << L);
    REQUIRE ((int) peak - 1000 == L);
}

TEST_CASE ("Engine output does not depend on the host block size", "[engine][realtime]")
{
    const auto p = fullParams();
    const auto x = noiseSignal (12000, 3, 0.25);
    auto a = makeEngine (p);
    auto b = makeEngine (p);
    auto c = makeEngine (p);
    const auto ya = render (*a, x, 512);
    const auto yb = render (*b, x, 1);
    const auto yc = render (*c, x, 0, 99);
    REQUIRE (ya == yb);
    REQUIRE (ya == yc);
}

TEST_CASE ("Engine never allocates while processing", "[engine][realtime]")
{
    auto p = fullParams();
    p.bands = 4;
    auto e = makeEngine (p);
    auto x = noiseSignal (4800, 4, 0.3);
    ScopedAllocationCounter counter;
    for (std::size_t off = 0; off + 480 <= x[0].size(); off += 480)
    {
        float* ptr[2] = { x[0].data() + off, x[1].data() + off };
        e->setParameters (p);
        e->process (ptr, 2, 480);
    }
    REQUIRE (counter.allocations() == 0);
}

TEST_CASE ("Engine stays finite on pathological input", "[engine][stability]")
{
    auto p = fullParams();
    p.distortion.type = DistortionType::Feedback;
    p.distortion.feedback = 0.95;
    p.distortion.common.driveDb = 40.0;
    auto e = makeEngine (p);
    auto x = noiseSignal (8000, 5, 0.5);
    x[0][100] = std::numeric_limits<float>::quiet_NaN();
    x[1][200] = std::numeric_limits<float>::infinity();
    x[0][300] = 1.0e30f;
    x[1][301] = -1.0e30f;
    const auto y = render (*e, x, 333);
    for (const auto& ch : y)
        for (float v : ch)
        {
            REQUIRE (std::isfinite (v));
            REQUIRE (std::abs (v) < 100.0f);
        }
}

TEST_CASE ("Multiband split reconstructs a flat magnitude (all-pass compensated)", "[engine][multiband]")
{
    const int bandsN = GENERATE (2, 4, 8);
    const int type = GENERATE (0, 1, 2, 3, 4); // LR4, LR8, BW6, BW18, Linear Phase
    EngineParams p;
    p.bands = bandsN;
    p.crossoverType = type;
    auto e = makeEngine (p);
    const int L = e->getLatencySamples();
    REQUIRE (L == e->latencyFor (p));
    Stereo x (2, std::vector<float> (65536, 0.0f));
    x[0][4096] = x[1][4096] = 1.0f; // after the linear-phase filters have been designed
    const auto y = render (*e, x, 512);
    std::vector<Complex> spec (y[0].begin(), y[0].end());
    fft (spec);
    double worst = 0.0;
    for (std::size_t k = 28; k < 27307; ++k) // 20 Hz .. 20 kHz
        worst = std::max (worst, std::abs (20.0 * std::log10 (std::abs (spec[k]))));
    WARN (bandsN << " bands, crossover type " << type << ": worst deviation " << worst << " dB, latency " << L);
    REQUIRE (worst < 0.01);
    if (type == 4)
    {
        // Linear phase: the sum of the bands is a pure delay (impulse at 4096 + L, nothing else).
        REQUIRE (std::abs (y[0][(std::size_t) (4096 + L)] - 1.0f) < 1.0e-5f);
        double rest = 0.0;
        for (std::size_t i = 0; i < y[0].size(); ++i)
            if (i != (std::size_t) (4096 + L))
                rest += (double) y[0][i] * (double) y[0][i];
        REQUIRE (rest < 1.0e-9);
    }
}

TEST_CASE ("Mid/Side domain round trip is transparent", "[engine][stereo]")
{
    EngineParams p;
    p.stereo = StereoMode::MidSide;
    auto e = makeEngine (p);
    const auto x = noiseSignal (6000, 6, 0.3);
    const auto y = render (*e, x, 256);
    for (int c = 0; c < 2; ++c)
        for (std::size_t i = 1; i < x[0].size(); ++i)
            REQUIRE (std::abs (y[(std::size_t) c][i] - x[(std::size_t) c][i - 1]) < 1.0e-6f);
}

TEST_CASE ("Harmonics monitor and Harmonics amount separate the generated components", "[engine][reconstruction]")
{
    EngineParams p;
    p.saturator.common.enabled = true;
    p.saturator.common.driveDb = 18.0;
    p.saturator.type = SaturatorType::Soft;
    p.driveCompensation = 1.0;
    const auto x = sineSignal (32768, 101, 16384, 0.4);
    auto eNormal = makeEngine (p);
    const auto yN = render (*eNormal, x, 512);
    p.monitor = MonitorMode::Harmonics;
    auto eHarm = makeEngine (p);
    const auto yH = render (*eHarm, x, 512);
    p.monitor = MonitorMode::Normal;
    p.zhia.harmonics = 0.0;
    auto eLin = makeEngine (p);
    const auto yL = render (*eLin, x, 512);
    const int L = eNormal->getLatencySamples();
    // Normal = linear reference + generated; with unity small-signal gain the reference is the
    // delayed input, so Normal - Harmonics and the Harmonics-amount-0 output both null against it.
    double e1 = 0.0, e2 = 0.0, ref = 0.0;
    for (std::size_t i = 8192; i < x[0].size(); ++i)
    {
        const double xd = x[0][i - (std::size_t) L];
        e1 += std::pow ((double) yN[0][i] - (double) yH[0][i] - xd, 2.0);
        e2 += std::pow ((double) yL[0][i] - xd, 2.0);
        ref += xd * xd;
    }
    WARN ("null Normal-Harmonics vs input " << 10.0 * std::log10 (e1 / ref) << " dB, harmonics=0 " << 10.0 * std::log10 (e2 / ref) << " dB");
    REQUIRE (10.0 * std::log10 (e1 / ref) < -60.0);
    REQUIRE (10.0 * std::log10 (e2 / ref) < -60.0);
    // ...and the generated part is substantial at this drive.
    const auto th = analyseTone (std::vector<double> (yN[0].begin() + 16384, yN[0].end()).data(), 16384, 101);
    REQUIRE (th.thdDb() > -40.0);
}

TEST_CASE ("Harmonic budget holds the generated energy near the budget", "[engine][zhia]")
{
    EngineParams p;
    p.distortion.common.enabled = true;
    p.distortion.common.driveDb = 30.0;
    p.distortion.type = DistortionType::HardClip;
    p.driveCompensation = 1.0;
    p.zhia.intelligence = IntelligenceMode::Adaptive;
    p.zhia.budgetEnabled = false;
    const auto x = sineSignal (48000 * 3, 101, 16384, 0.4);
    auto free = makeEngine (p);
    render (*free, x, 512);
    const float freeRatio = free->getMeters().harmonicRatioDb;
    p.zhia.budgetEnabled = true;
    p.zhia.budgetDb = -30.0;
    auto limited = makeEngine (p);
    render (*limited, x, 512);
    const float limRatio = limited->getMeters().harmonicRatioDb;
    WARN ("free " << freeRatio << " dB, budget -30: " << limRatio << " dB, reduction " << limited->getMeters().budgetReductionDb << " dB");
    REQUIRE (freeRatio > -20.0f);
    REQUIRE (limRatio < -26.0f);
    // Manual mode never changes anything automatically.
    p.zhia.intelligence = IntelligenceMode::Manual;
    auto manual = makeEngine (p);
    render (*manual, x, 512);
    REQUIRE (manual->getMeters().budgetReductionDb == 0.0f);
}

TEST_CASE ("Harmonic budget holds even when the drive reduction alone cannot reach it", "[engine][zhia]")
{
    // A two-stage Warm driver: its curve has curvature at the origin and the stages share the
    // drive, so 24 dB of drive reduction lowers the generated energy by much less than 24 dB; the
    // trim of the generated components must make up the rest.
    EngineParams p;
    p.saturator.common.enabled = false;
    p.driver.common.enabled = true;
    p.driver.common.driveDb = 9.0;
    p.driver.mode = DriverMode::Warm;
    p.driver.stages = 2;
    p.zhia.intelligence = IntelligenceMode::Adaptive;
    p.zhia.budgetEnabled = true;
    p.zhia.budgetDb = -30.0;
    const auto x = sineSignal (48000 * 3, 101, 16384, 0.3);
    auto e = makeEngine (p);
    render (*e, x, 512);
    const auto& m = e->getMeters();
    WARN ("generated " << m.harmonicRatioDb << " dB, drive reduction " << m.budgetReductionDb << " dB, trim " << m.budgetTrimDb << " dB");
    REQUIRE (m.harmonicRatioDb < -28.5f);
    REQUIRE (m.budgetTrimDb <= 0.0f);
    // Assisted mode measures but never acts.
    p.zhia.intelligence = IntelligenceMode::Assisted;
    auto a = makeEngine (p);
    render (*a, x, 512);
    REQUIRE (a->getMeters().budgetReductionDb == 0.0f);
    REQUIRE (a->getMeters().budgetTrimDb == 0.0f);
}

TEST_CASE ("The output ceiling is never exceeded", "[engine]")
{
    // Sharp-edged material (rectified, folded, hard-clipped noise at high level) is where the
    // antialiased knee overshoots; the ceiling must still hold.
    EngineParams p;
    p.saturator.common.enabled = false;
    p.distortion.common.enabled = true;
    p.distortion.common.driveDb = 24.0;
    p.distortion.type = DistortionType::FullWave;
    p.outputDb = 12.0;
    p.ceilingEnabled = true;
    p.ceilingDb = -1.0;
    auto e = makeEngine (p);
    const auto y = render (*e, noiseSignal (48000, 9, 0.5), 512);
    double peak = 0.0;
    for (const auto& ch : y)
        for (float v : ch)
            peak = std::max (peak, (double) std::abs (v));
    WARN ("peak " << 20.0 * std::log10 (peak) << " dBFS with the ceiling at -1 dBFS");
    REQUIRE (peak <= std::pow (10.0, -1.0 / 20.0) + 1.0e-6);
}

TEST_CASE ("Budget weighting is per channel and the generated meter matches it", "[engine][zhia]")
{
    // Identical channels must measure exactly like one channel: before the fix the single
    // weighting filter received L and R alternately.
    EngineParams p;
    p.saturator.common.enabled = true;
    p.saturator.common.driveDb = 18.0;
    p.zhia.budgetProfile = BudgetProfile::Presence;
    const auto x = sineSignal (48000, 101, 16384, 0.3);
    auto stereo = makeEngine (p);
    render (*stereo, x, 512);
    auto mono = std::make_unique<ZhiaEngine>();
    mono->setParameters (p);
    mono->prepare (kFs, 512, 1);
    auto xm = x[0];
    for (std::size_t off = 0; off < xm.size(); off += 512)
    {
        float* ptr[1] = { xm.data() + off };
        mono->process (ptr, 1, (int) std::min<std::size_t> (512, xm.size() - off));
    }
    WARN ("weighted ratio stereo " << stereo->getMeters().budgetRatioDb << " dB, mono " << mono->getMeters().budgetRatioDb << " dB");
    REQUIRE (std::abs (stereo->getMeters().budgetRatioDb - mono->getMeters().budgetRatioDb) < 0.05f);
    // With the flat weighting (and no trim) the displayed generated value equals the budget ratio.
    p.zhia.budgetProfile = BudgetProfile::Flat;
    auto flat = makeEngine (p);
    render (*flat, x, 512);
    REQUIRE (std::abs (flat->getMeters().generatedDb - flat->getMeters().budgetRatioDb) < 0.05f);
}

TEST_CASE ("Side-only generated components reach the stereo taps", "[engine]")
{
    EngineParams p;
    p.stereo = StereoMode::MidSide;
    p.saturator.common.enabled = true;
    p.saturator.common.driveDb = 18.0;
    p.saturator.common.target = ChannelTarget::Second; // side only
    auto e = makeEngine (p);
    // Wide material: L and R differ, so the side signal is driven.
    auto x = sineSignal (48000, 101, 16384, 0.3);
    for (std::size_t i = 0; i < x[1].size(); ++i)
        x[1][i] = -0.5f * x[1][i];
    std::vector<float> gl (512), gr (512);
    double side = 0.0, mid = 0.0;
    for (std::size_t off = 0; off < x[0].size(); off += 512)
    {
        const int n = (int) std::min<std::size_t> (512, x[0].size() - off);
        float* ptr[2] = { x[0].data() + off, x[1].data() + off };
        ZhiaEngine::Tap tap;
        tap.generated = { gl.data(), gr.data() };
        e->process (ptr, 2, n, &tap);
        if (off > 24000)
            for (int i = 0; i < n; ++i)
            {
                side += 0.25 * (gl[(std::size_t) i] - gr[(std::size_t) i]) * (gl[(std::size_t) i] - gr[(std::size_t) i]);
                mid += 0.25 * (gl[(std::size_t) i] + gr[(std::size_t) i]) * (gl[(std::size_t) i] + gr[(std::size_t) i]);
            }
    }
    WARN ("generated side energy " << 10.0 * std::log10 (side + 1e-30) << " dB, mid " << 10.0 * std::log10 (mid + 1e-30) << " dB");
    REQUIRE (side > 1.0e-3);
    REQUIRE (mid < side * 1.0e-6); // the processing touched the side only
}

TEST_CASE ("Auto gain matches the output loudness to the input (BS.1770)", "[engine][loudness]")
{
    EngineParams p;
    p.saturator.common.enabled = true;
    p.saturator.common.driveDb = 18.0;
    p.saturator.type = SaturatorType::Soft;
    p.driveCompensation = 0.0; // raw gain: the processed signal is much louder
    p.autoGain = true;
    auto e = makeEngine (p);
    // 30 s: the matching loop (3 s gated loudness, 1 s smoothing) and the 3 s short-term meter
    // that checks it have both settled.
    const auto x = noiseSignal (48000 * 30, 8, 0.05);
    render (*e, x, 512);
    const auto& m = e->getMeters();
    WARN ("in " << m.inLufsS << " LUFS, out " << m.outLufsS << " LUFS, auto gain " << m.autoGainDb << " dB");
    REQUIRE (std::abs (m.outLufsS - m.inLufsS) < 0.25f);
}

TEST_CASE ("Engine bypass outputs the input delayed by the latency", "[engine][transparency]")
{
    auto p = fullParams();
    p.bypass = true;
    auto e = makeEngine (p);
    const auto x = noiseSignal (8000, 9, 0.3);
    const auto y = render (*e, x, 256);
    const int L = e->getLatencySamples();
    for (int c = 0; c < 2; ++c)
        for (std::size_t i = 2000; i < x[0].size(); ++i)
            REQUIRE (y[(std::size_t) c][i] == x[(std::size_t) c][i - (std::size_t) L]);
}

TEST_CASE ("Structural changes update the latency without invalid output", "[engine][realtime]")
{
    EngineParams p;
    auto e = makeEngine (p);
    auto x = noiseSignal (9600, 10, 0.3);
    REQUIRE (e->getLatencySamples() == 1);
    p.distortion.common.enabled = true;
    p.distortion.common.oversampling = 3;
    e->setParameters (p);
    const auto y = render (*e, x, 480);
    REQUIRE (e->getLatencySamples() == e->latencyFor (p));
    REQUIRE (e->getLatencySamples() > 1);
    for (const auto& ch : y)
        for (float v : ch)
            REQUIRE (std::isfinite (v));
}


namespace
{
/** Parameters with every ZHIA controller off: outputs depend on the modules only. */
EngineParams plainParams()
{
    EngineParams p;
    p.zhia.intelligence = IntelligenceMode::Manual;
    p.zhia.conflict = ConflictMode::Off;
    p.zhia.budgetEnabled = false;
    p.zhia.dynamicsAmount = 0.0;
    p.zhia.transientMode = TransientMode::Off;
    return p;
}

double rmsDb (const std::vector<float>& v, std::size_t from, std::size_t to)
{
    double s = 0.0;
    for (std::size_t i = from; i < to; ++i)
        s += (double) v[i] * (double) v[i];
    return 10.0 * std::log10 (std::max (s / (double) std::max<std::size_t> (1, to - from), 1.0e-30));
}

double diffDb (const std::vector<float>& a, const std::vector<float>& b, std::size_t from, std::size_t to, int shiftB = 0)
{
    double e = 0.0, r = 0.0;
    for (std::size_t i = from; i < to; ++i)
    {
        const double bv = (double) b[(std::size_t) ((long long) i - shiftB)];
        e += std::pow ((double) a[i] - bv, 2.0);
        r += bv * bv;
    }
    return 10.0 * std::log10 (std::max (e, 1.0e-30) / std::max (r, 1.0e-30));
}
} // namespace

TEST_CASE ("Send/Return: zero return is lane A alone, the return adds lane B", "[engine][routing]")
{
    auto p = plainParams();
    p.topology = Topology::SendReturn;
    p.distortion.common.enabled = true;
    p.distortion.common.driveDb = 24.0;
    p.distortion.type = DistortionType::HardClip;
    p.lane = { 1, 0, 0, 0 };            // only the Distortion, in lane B; lane A is empty
    p.returnAmount = 0.0;
    const auto x = noiseSignal (9600, 21, 0.3);
    for (auto point : { SendPoint::Pre, SendPoint::Post })
    {
        p.sendPoint = point;
        auto e = makeEngine (p);
        const auto y = render (*e, x, 256);
        const int L = e->getLatencySamples();
        INFO ("send point " << (int) point << " latency " << L);
        for (int c = 0; c < 2; ++c)
            for (std::size_t i = 4800; i < x[0].size(); ++i)
                REQUIRE (std::abs (y[(std::size_t) c][i] - x[(std::size_t) c][i - (std::size_t) L]) < 1.0e-6f);
    }
    p.sendPoint = SendPoint::Pre;
    p.returnAmount = 1.0;
    auto e = makeEngine (p);
    const auto y = render (*e, x, 256);
    const int L = e->getLatencySamples();
    REQUIRE (diffDb (y[0], x[0], 4800, x[0].size(), L) > -30.0);
}

TEST_CASE ("Reported latency matches the measured delay with Send/Return (pre and post)", "[engine][latency][routing]")
{
    const auto point = GENERATE (SendPoint::Pre, SendPoint::Post);
    EngineParams p;
    p.topology = Topology::SendReturn;
    p.sendPoint = point;
    p.returnAmount = 1.0;
    p.distortion.common.enabled = true;
    p.saturator.common.enabled = true;
    p.saturator.common.oversampling = 3; // 4x, lane B
    p.saturator.type = SaturatorType::Soft;
    p.exciter.common.enabled = true;
    p.exciter.common.oversampling = 2;   // 2x, lane B
    p.lane = { 0, 0, 1, 1 };
    p.driveCompensation = 1.0;
    auto e = makeEngine (p);
    const int L = e->getLatencySamples();
    REQUIRE (L == e->latencyFor (p));
    Stereo x (2, std::vector<float> (4096, 0.0f));
    x[0][1000] = x[1][1000] = 1.0e-4f;
    const auto y = render (*e, x, 512);
    std::size_t peak = 0;
    for (std::size_t i = 0; i < y[0].size(); ++i)
        if (std::abs (y[0][i]) > std::abs (y[0][peak]))
            peak = i;
    INFO ("send point " << (int) point << " latency " << L);
    REQUIRE ((int) peak - 1000 == L);
}

TEST_CASE ("Structural changes crossfade between configurations without a dropout", "[engine][realtime]")
{
    auto p = plainParams();
    p.saturator.common.enabled = true;
    p.saturator.common.driveDb = 6.0;
    p.saturator.common.oversampling = 2; // 2x
    p.driveCompensation = 1.0;
    auto e = makeEngine (p);
    const auto x = noiseSignal (48000, 22, 0.25);
    Stereo y = x;
    const int before = e->getLatencySamples();
    for (std::size_t off = 0; off < x[0].size(); off += 256)
    {
        if (off == 12032)
        {
            p.saturator.common.oversampling = 4; // 8x: another latency, another graph
            p.bands = 3;
            e->setParameters (p);
        }
        float* io[2] = { y[0].data() + off, y[1].data() + off };
        e->process (io, 2, (int) std::min<std::size_t> (256, x[0].size() - off));
    }
    REQUIRE (e->getLatencySamples() != before);
    REQUIRE (! e->inTransition());
    // A fade-out/fade-in would drop to silence; the crossfade keeps the level (two decorrelated
    // versions mixed with complementary gains: at most 3 dB down).
    const double steady = rmsDb (y[0], 4000, 12000);
    double worst = 0.0;
    for (std::size_t w0 = 11000; w0 + 240 < 20000; w0 += 60)
        worst = std::min (worst, rmsDb (y[0], w0, w0 + 240) - steady);
    WARN ("worst 5 ms level during the change " << worst << " dB");
    REQUIRE (worst > -4.5);
    for (const auto& ch : y)
        for (float v : ch)
            REQUIRE (std::isfinite (v));
}

TEST_CASE ("Feedback stays bounded and decays", "[engine][stability][routing]")
{
    auto p = plainParams();
    p.distortion.common.enabled = true;
    p.distortion.common.driveDb = 30.0;
    p.distortion.type = DistortionType::Foldback;
    p.saturator.common.enabled = true;
    p.saturator.common.driveDb = 18.0;
    p.feedback = 0.95;
    p.feedbackDelayMs = 0.0;
    p.feedbackToneHz = 16000.0;
    auto e = makeEngine (p);
    auto x = noiseSignal (96000, 23, 0.5);
    for (std::size_t i = 48000; i < x[0].size(); ++i)
        x[0][i] = x[1][i] = 0.0f;
    const auto y = render (*e, x, 333);
    float peak = 0.0f;
    for (const auto& ch : y)
        for (float v : ch)
        {
            REQUIRE (std::isfinite (v));
            peak = std::max (peak, std::abs (v));
        }
    WARN ("feedback peak " << peak << ", tail " << rmsDb (y[0], 90000, 96000) << " dB");
    REQUIRE (peak < 8.0f);
    // The loop is limited (|fb * tanh| < 1) but may sustain while the modules have gain: after the
    // input stops it must not grow.
    REQUIRE (rmsDb (y[0], 90000, 96000) <= rmsDb (y[0], 40000, 48000) + 1.0);
}

TEST_CASE ("A muted band is skipped and comes back cleanly", "[engine][multiband]")
{
    auto p = plainParams();
    p.bands = 2;
    p.saturator.common.enabled = true;
    p.saturator.common.driveDb = 12.0;
    p.saturator.type = SaturatorType::Tape;
    p.band[1].mute = true;
    const auto x = noiseSignal (96000, 24, 0.25);
    auto e = makeEngine (p);
    Stereo y = x;
    for (std::size_t off = 0; off < x[0].size(); off += 512)
    {
        if (off == 24064)
        {
            p.band[1].mute = false;
            e->setParameters (p);
        }
        float* io[2] = { y[0].data() + off, y[1].data() + off };
        e->process (io, 2, (int) std::min<std::size_t> (512, x[0].size() - off));
    }
    for (const auto& ch : y)
        for (float v : ch)
            REQUIRE (std::isfinite (v));
    p.band[1].mute = false;
    auto ref = makeEngine (p);
    const auto yr = render (*ref, x, 512);
    // After the restart the band converges to the never-muted engine.
    const double d = diffDb (y[0], yr[0], 72000, 96000);
    WARN ("muted-band restart vs reference " << d << " dB");
    REQUIRE (d < -40.0);
}

TEST_CASE ("Band stereo override: an M/S band leaves a mono input mono", "[engine][stereo]")
{
    auto p = plainParams();
    p.saturator.common.enabled = true;
    p.saturator.common.driveDb = 18.0;
    p.saturator.common.target = ChannelTarget::Second; // R in L/R, Side in M/S
    auto x = noiseSignal (9600, 25, 0.3);
    x[1] = x[0]; // mono: no side
    auto lr = makeEngine (p);
    const auto yLr = render (*lr, x, 256);
    p.band[0].stereo = BandStereo::MidSide;
    auto ms = makeEngine (p);
    const auto yMs = render (*ms, x, 256);
    double maxLr = 0.0, maxMs = 0.0;
    for (std::size_t i = 2000; i < x[0].size(); ++i)
    {
        maxLr = std::max (maxLr, (double) std::abs (yLr[0][i] - yLr[1][i]));
        maxMs = std::max (maxMs, (double) std::abs (yMs[0][i] - yMs[1][i]));
    }
    REQUIRE (maxLr > 1.0e-2); // R processed, L not
    REQUIRE (maxMs < 1.0e-6); // side processed: it is silent
}

TEST_CASE ("Per-module Harmonics, Low Preserve and module monitor", "[engine][reconstruction]")
{
    auto p = plainParams();
    p.distortion.common.enabled = true;
    p.distortion.common.driveDb = 12.0;
    p.distortion.type = DistortionType::HardClip;
    p.saturator.common.enabled = true;
    p.saturator.common.driveDb = 18.0;
    p.saturator.type = SaturatorType::Soft;
    p.driveCompensation = 1.0;
    const auto x = sineSignal (32768, 41, 16384, 0.4);

    SECTION ("Harmonics 0 on every module leaves the linear reference")
    {
        p.distortion.common.harmonics = 0.0;
        p.saturator.common.harmonics = 0.0;
        auto e = makeEngine (p);
        const auto y = render (*e, x, 512);
        const double d = diffDb (y[0], x[0], 16384, 32768, e->getLatencySamples());
        WARN ("all module harmonics 0: null " << d << " dB");
        REQUIRE (d < -60.0);
    }
    SECTION ("The module monitor isolates one module's generated part")
    {
        p.monitor = MonitorMode::ModuleHarmonics;
        p.saturator.common.harmonics = 0.0;
        p.monitorModule = ModuleId::Saturator;
        auto eSat = makeEngine (p);
        const auto ySat = render (*eSat, x, 512);
        p.monitorModule = ModuleId::Distortion;
        auto eDist = makeEngine (p);
        const auto yDist = render (*eDist, x, 512);
        const double xDb = rmsDb (x[0], 16384, 32768);
        WARN ("monitor saturator (harmonics 0) " << rmsDb (ySat[0], 16384, 32768) - xDb << " dB, distortion "
                                                 << rmsDb (yDist[0], 16384, 32768) - xDb << " dB");
        REQUIRE (rmsDb (ySat[0], 16384, 32768) - xDb < -100.0);
        REQUIRE (rmsDb (yDist[0], 16384, 32768) - xDb > -40.0);
    }
    SECTION ("A single module's monitor equals the global Harmonics monitor")
    {
        p.distortion.common.enabled = false;
        p.monitor = MonitorMode::Harmonics;
        auto eAll = makeEngine (p);
        const auto yAll = render (*eAll, x, 512);
        p.monitor = MonitorMode::ModuleHarmonics;
        p.monitorModule = ModuleId::Saturator;
        auto eMod = makeEngine (p);
        const auto yMod = render (*eMod, x, 512);
        const double d = diffDb (yMod[0], yAll[0], 16384, 32768);
        WARN ("module monitor vs harmonics monitor " << d << " dB");
        REQUIRE (d < -60.0);
    }
    SECTION ("Low Preserve removes the module's generated part below its frequency")
    {
        p.distortion.common.enabled = false;
        auto e0 = makeEngine (p);
        const auto y0 = render (*e0, x, 512);
        p.saturator.common.lowPreserveHz = 2000.0;
        auto e1 = makeEngine (p);
        const auto y1 = render (*e1, x, 512);
        const auto t0 = analyseTone (std::vector<double> (y0[0].begin() + 16384, y0[0].end()).data(), 16384, 41);
        const auto t1 = analyseTone (std::vector<double> (y1[0].begin() + 16384, y1[0].end()).data(), 16384, 41);
        WARN ("H3 " << t0.harmonicDb (3) << " -> " << t1.harmonicDb (3) << " dB");
        REQUIRE (t1.harmonicDb (3) < t0.harmonicDb (3) - 40.0);
        // The saturation's compression of the fundamental is part of its generated part: below
        // the Low Preserve frequency the signal is the clean linear reference (unity gain here).
        WARN ("fundamental " << 20.0 * std::log10 (t0.fundamental / 0.4) << " -> " << 20.0 * std::log10 (t1.fundamental / 0.4) << " dB");
        REQUIRE (std::abs (20.0 * std::log10 (t1.fundamental / 0.4)) < 0.5);
    }
}

TEST_CASE ("Cabinet: built-in and user responses, 32 samples of latency, no generated part", "[engine][cabinet]")
{
    auto p = plainParams();
    p.cabinetModel = 1; // Open 1x12
    auto e = makeEngine (p);
    REQUIRE (e->getLatencySamples() == 1 + Cabinet::latency());
    REQUIRE (e->getLatencySamples() == e->latencyFor (p));
    Stereo x (2, std::vector<float> (16384, 0.0f));
    x[0][2000] = x[1][2000] = 0.5f;
    const auto y = render (*e, x, 256);
    std::vector<double> ir (8192);
    Cabinet::renderBuiltIn (1, kFs, ir.data(), Cabinet::maxTapsFor (kFs));
    const int L = e->getLatencySamples();
    double err = 0.0, ref = 0.0;
    for (int k = 0; k < Cabinet::maxTapsFor (kFs); ++k)
    {
        const double want = 0.5 * ir[(std::size_t) k];
        err += std::pow ((double) y[0][(std::size_t) (2000 + L + k)] - want, 2.0);
        ref += want * want;
    }
    WARN ("cabinet impulse null " << 10.0 * std::log10 (err / ref) << " dB");
    REQUIRE (10.0 * std::log10 (err / ref) < -100.0);
    REQUIRE (e->getMeters().harmonicRatioDb < -100.0f); // same convolution on both paths
    // A user response replaces it.
    const float user[4] = { 0.0f, 1.0f, 0.0f, -0.5f };
    e->submitUserCabinet (user, 4);
    p.cabinetModel = 6;
    e->setParameters (p);
    Stereo x2 (2, std::vector<float> (16384, 0.0f));
    x2[0][9000] = x2[1][9000] = 1.0f;
    const auto y2 = render (*e, x2, 256);
    const int L2 = e->getLatencySamples();
    REQUIRE (std::abs (y2[0][(std::size_t) (9000 + L2 + 1)] - 1.0f) < 1.0e-5f);
    REQUIRE (std::abs (y2[0][(std::size_t) (9000 + L2 + 3)] + 0.5f) < 1.0e-5f);
}

TEST_CASE ("LFO and envelope modulate the drive", "[engine][modulation]")
{
    auto p = plainParams();
    p.saturator.common.enabled = true;
    p.saturator.common.driveDb = 6.0;
    const auto x = sineSignal (96000, 1001, 16384, 0.3);
    auto spread = [&] (const EngineParams& q) {
        auto e = makeEngine (q);
        auto y = x;
        double lo = 1.0e9, hi = -1.0e9;
        for (std::size_t off = 0; off < x[0].size(); off += 2400)
        {
            float* io[2] = { y[0].data() + off, y[1].data() + off };
            e->process (io, 2, 2400);
            if (off >= 24000)
            {
                const double g = e->getMeters().harmonicRatioDb;
                lo = std::min (lo, g);
                hi = std::max (hi, g);
            }
        }
        return hi - lo;
    };
    const double still = spread (p);
    p.modulation.lfoRateHz = 2.0;
    p.modulation.lfoDriveDb = 12.0;
    const double moving = spread (p);
    WARN ("generated level spread: static " << still << " dB, LFO " << moving << " dB");
    REQUIRE (still < 1.0);
    REQUIRE (moving > 6.0);
}

TEST_CASE ("Side-chain detection drives the dynamic drive", "[engine][sidechain]")
{
    auto p = plainParams();
    p.saturator.common.enabled = true;
    p.saturator.common.driveDb = 3.0;
    p.zhia.dynamicsAmount = 1.0;
    p.zhia.attackDriveDb = 18.0;
    const auto x = sineSignal (48000, 1001, 16384, 0.2);
    Stereo sc (2, std::vector<float> (48000, 0.0f));
    for (std::size_t i = 4800; i < sc[0].size(); i += 4800)
        for (std::size_t k = 0; k < 64; ++k)
            sc[0][i + k] = sc[1][i + k] = 0.9f; // clicks
    auto spread = [&] (bool useSc) {
        auto q = p;
        q.sidechain = useSc;
        auto e = makeEngine (q);
        auto y = x;
        double lo = 1.0e9, hi = -1.0e9;
        for (std::size_t off = 0; off < x[0].size(); off += 240)
        {
            float* io[2] = { y[0].data() + off, y[1].data() + off };
            const float* s[2] = { sc[0].data() + off, sc[1].data() + off };
            e->process (io, 2, 240, nullptr, s, 2);
            if (off >= 9600)
            {
                lo = std::min (lo, (double) e->getMeters().harmonicRatioDb);
                hi = std::max (hi, (double) e->getMeters().harmonicRatioDb);
            }
        }
        return hi - lo;
    };
    const double internal = spread (false), external = spread (true);
    WARN ("generated spread: input detection " << internal << " dB, side-chain clicks " << external << " dB");
    REQUIRE (external > internal + 6.0);
}

TEST_CASE ("Band workers back off after unprofitable calls and come back", "[engine][threads]")
{
    REQUIRE_FALSE (BandWorkers::unprofitable (0, 0));
    REQUIRE_FALSE (BandWorkers::unprofitable (1000, 1400));
    REQUIRE (BandWorkers::unprofitable (1000, 1600));
    BandWorkers w;
    w.start (2);
    // Profitable calls never back off; a profitable call resets the count of unprofitable ones.
    for (int k = 0; k < 100; ++k)
        w.judgeCall (1000, 200);
    REQUIRE_FALSE (w.backedOff());
    for (int k = 0; k < BandWorkers::kBadCallsToBackOff - 1; ++k)
        w.judgeCall (1000, 5000);
    w.judgeCall (1000, 100);
    for (int k = 0; k < BandWorkers::kBadCallsToBackOff - 1; ++k)
        w.judgeCall (1000, 5000);
    REQUIRE_FALSE (w.backedOff());
    w.judgeCall (1000, 5000);
    REQUIRE (w.backedOff());
    // Backed off: the workers stay asleep and the caller runs every job, in order.
    std::vector<int> order;
    auto job = [] (void* ctx, int j) noexcept { static_cast<std::vector<int>*> (ctx)->push_back (j); };
    for (int k = 0; k < BandWorkers::kBackOffCalls; ++k)
    {
        w.beginCall();
        REQUIRE_FALSE (w.awake());
        order.clear();
        w.run (5, job, &order);
        REQUIRE (order == std::vector<int> { 0, 1, 2, 3, 4 });
        w.endCall();
    }
    REQUIRE_FALSE (w.backedOff());
    w.beginCall();
    REQUIRE (w.awake()); // tried again
    w.endCall();
    w.stop();
}

TEST_CASE ("Multithreaded bands give bit-identical output, whatever the block size", "[engine][threads]")
{
    auto p = fullParams();
    p.bands = 8;
    p.distortion.type = DistortionType::DiodeClipper;
    p.driver.mode = DriverMode::PowerAmp;
    p.band[2].driveDb = 6.0;
    p.band[5].mute = true;
    p.feedback = 0.3;
    const auto x = noiseSignal (48000, 21, 0.25);
    p.multithreading = false;
    auto single = makeEngine (p);
    const auto ref = render (*single, x, 512);
    p.multithreading = true;
    for (int block : { 512, 37, 1024 })
    {
        auto e = makeEngine (p);
        const auto y = render (*e, x, block);
        for (int c = 0; c < 2; ++c)
            REQUIRE (y[(std::size_t) c] == ref[(std::size_t) c]);
    }
    // Random block sizes, and a structural change in the middle (two slots at once).
    auto e = makeEngine (p);
    auto first = x;
    for (auto& ch : first)
        ch.resize (24000);
    auto second = x;
    for (auto& ch : second)
        ch.erase (ch.begin(), ch.begin() + 24000);
    auto a = render (*e, first, 0, 99);
    p.bands = 5;
    e->setParameters (p);
    auto b = render (*e, second, 0, 7);
    p.multithreading = false;
    p.bands = 8;
    auto s2 = makeEngine (p);
    auto a2 = render (*s2, first, 0, 5);
    p.bands = 5;
    s2->setParameters (p);
    auto b2 = render (*s2, second, 0, 3);
    for (int c = 0; c < 2; ++c)
    {
        REQUIRE (a[(std::size_t) c] == a2[(std::size_t) c]);
        REQUIRE (b[(std::size_t) c] == b2[(std::size_t) c]);
    }
}

TEST_CASE ("Max Quality Offline: identical unless asked; when asked, more oversampling, less aliasing", "[engine][offline]")
{
    EngineParams p;
    p.distortion.common.enabled = true;
    p.distortion.common.driveDb = 24.0;
    p.distortion.type = DistortionType::HardClip;
    p.antialias = false;
    const auto x = sineSignal (49152, 2321, 16384, 0.5); // 6.8 kHz, coherent: its harmonics fold back
    auto rt = makeEngine (p);
    const auto yRt = render (*rt, x, 512);
    // Offline without the setting: bit-identical.
    auto e = std::make_unique<ZhiaEngine>();
    e->setParameters (p);
    e->setNonRealtime (true);
    e->prepare (kFs, 512, 2);
    REQUIRE_FALSE (e->offlineBoostActive());
    REQUIRE (e->getLatencySamples() == rt->getLatencySamples());
    REQUIRE (render (*e, x, 512)[0] == yRt[0]);
    // With it: longer filters, higher Auto factor, lower aliasing.
    p.offlineMaxQuality = true;
    auto off = std::make_unique<ZhiaEngine>();
    off->setParameters (p);
    off->setNonRealtime (true);
    off->prepare (kFs, 512, 2);
    REQUIRE (off->offlineBoostActive());
    REQUIRE (off->getLatencySamples() > rt->getLatencySamples());
    const auto yOff = render (*off, x, 512);
    auto aliasDb = [] (const std::vector<float>& y) {
        const std::vector<double> v (y.begin() + 32768, y.begin() + 49152);
        return analyseTone (v.data(), v.size(), 2321).inharmonicDb();
    };
    const double aRt = aliasDb (yRt[0]), aOff = aliasDb (yOff[0]);
    WARN ("hard clip of a 6.8 kHz tone, aliasing: real time " << aRt << " dB, offline max quality " << aOff << " dB");
    REQUIRE (aOff < aRt - 10.0);
}

TEST_CASE ("Zero Latency: no delay, the linear part lines up with the dry signal, same character", "[engine][latency]")
{
    // Delay of y against x: the peak of their cross-correlation (lags -16 .. 160).
    auto lagOf = [] (const std::vector<float>& x, const std::vector<float>& y) {
        int best = 0;
        double bestC = -1.0;
        for (int lag = -16; lag <= 160; ++lag)
        {
            double c = 0.0;
            for (std::size_t i = 200; i + 200 < x.size(); ++i)
                c += (double) x[i] * (double) y[(std::size_t) ((int) i + lag)];
            if (std::abs (c) > bestC)
            {
                bestC = std::abs (c);
                best = lag;
            }
        }
        return best;
    };
    auto corr = [] (const std::vector<float>& a, const std::vector<float>& b, int shift) {
        double ab = 0.0, aa = 0.0, bb = 0.0;
        for (std::size_t i = 4096; i + 4096 < a.size(); ++i)
        {
            const double u = a[i], v = b[i + (std::size_t) shift];
            ab += u * v;
            aa += u * u;
            bb += v * v;
        }
        return ab / std::sqrt (aa * bb + 1.0e-30);
    };
    const auto x = noiseSignal (48000, 11, 0.1);
    struct Case { const char* name; EngineParams p; };
    std::vector<Case> cases;
    auto add = [&] (const char* name, auto&& f) {
        EngineParams p;
        p.distortion.common.enabled = p.driver.common.enabled = p.exciter.common.enabled = p.saturator.common.enabled = false;
        f (p);
        cases.push_back ({ name, p });
    };
    add ("distortion tube", [] (EngineParams& p) { p.distortion.common.enabled = true; p.distortion.type = DistortionType::TubeInspired; p.distortion.common.driveDb = 12.0; });
    add ("distortion multi-stage", [] (EngineParams& p) { p.distortion.common.enabled = true; p.distortion.type = DistortionType::MultiStage; p.distortion.common.driveDb = 9.0; });
    add ("distortion diode", [] (EngineParams& p) { p.distortion.common.enabled = true; p.distortion.type = DistortionType::DiodeClipper; p.distortion.common.driveDb = 9.0; });
    add ("driver", [] (EngineParams& p) { p.driver.common.enabled = true; p.driver.common.driveDb = 9.0; });
    add ("exciter", [] (EngineParams& p) { p.exciter.common.enabled = true; });
    add ("saturator tape", [] (EngineParams& p) { p.saturator.common.enabled = true; p.saturator.type = SaturatorType::Tape; p.saturator.common.driveDb = 9.0; });
    add ("saturator transformer", [] (EngineParams& p) { p.saturator.common.enabled = true; p.saturator.type = SaturatorType::Transformer; p.saturator.common.driveDb = 9.0; });
    add ("all four, ADAA 2", [] (EngineParams& p) {
        p.distortion.common.enabled = p.driver.common.enabled = p.exciter.common.enabled = p.saturator.common.enabled = true;
        p.adaaOrder = 2;
    });
    add ("all four, no ADAA, cabinet", [] (EngineParams& p) {
        p.distortion.common.enabled = p.driver.common.enabled = p.exciter.common.enabled = p.saturator.common.enabled = true;
        p.antialias = false;
        p.cabinetModel = 3;
    });
    for (auto& c : cases)
    {
        auto std0 = makeEngine (c.p);
        const int L = std0->getLatencySamples();
        const auto yStd = render (*std0, x, 512);
        c.p.zeroLatency = true;
        auto zero = makeEngine (c.p);
        REQUIRE (zero->getLatencySamples() == 0);
        const auto yZero = render (*zero, x, 512);
        // The zero-latency output is the standard one without its compensated delay: the same
        // correlation peak (filters that belong to the sound keep theirs), L samples earlier.
        const int lag = lagOf (x[0], yZero[0]), lagStd = lagOf (x[0], yStd[0]);
        const double r = corr (yZero[0], yStd[0], L);
        WARN (c.name << ": standard latency " << L << " (peak at " << lagStd << "), zero latency: peak at " << lag
                     << ", correlation with the standard output " << r);
        REQUIRE (lag == lagStd - L);
        // White noise is the worst case for the price of the mode (Auto runs at 1x: aliasing and
        // the top octave that the oversampling filters remove): the character stays the same.
        REQUIRE (r > 0.95);
    }
    // Effects that need time by nature keep it (and report it).
    EngineParams sp;
    sp.distortion.common.enabled = true;
    sp.distortion.type = DistortionType::FftSpectral;
    sp.zeroLatency = true;
    REQUIRE (makeEngine (sp)->getLatencySamples() > 0);
    // Explicit oversampling: minimum-phase filters, still no reported delay.
    EngineParams op;
    op.distortion.common.enabled = true;
    op.distortion.common.oversampling = 2; // 4x
    op.zeroLatency = true;
    REQUIRE (makeEngine (op)->getLatencySamples() == 0);
    // Without oversampling the shapers' ADAA still lowers the aliasing.
    EngineParams ap;
    ap.distortion.common.enabled = true;
    ap.distortion.common.driveDb = 24.0;
    ap.distortion.type = DistortionType::HardClip;
    ap.zeroLatency = true;
    const auto tone = sineSignal (49152, 2321, 16384, 0.5);
    auto aliasDb = [] (const std::vector<float>& y) {
        const std::vector<double> v (y.begin() + 32768, y.begin() + 49152);
        return analyseTone (v.data(), v.size(), 2321).inharmonicDb();
    };
    const double withAdaa = aliasDb (render (*makeEngine (ap), tone, 512)[0]);
    ap.antialias = false;
    const double without = aliasDb (render (*makeEngine (ap), tone, 512)[0]);
    WARN ("zero latency, hard clip at 1x: aliasing " << withAdaa << " dB with ADAA, " << without << " dB without");
    REQUIRE (withAdaa < without - 6.0);
}

TEST_CASE ("Explicit oversampling: the processing rate stays at or below 32 x 48 kHz", "[engine][oversampling]")
{
    EngineParams p;
    p.saturator.common.enabled = false;
    p.distortion.common.enabled = true;
    for (int choice : { 4, 5, 6 }) // 8x, 16x, 32x
        for (double fs : { 44100.0, 48000.0, 88200.0, 96000.0, 176400.0, 192000.0 })
        {
            p.distortion.common.oversampling = choice;
            auto e = std::make_unique<ZhiaEngine>();
            e->setParameters (p);
            e->prepare (fs, 512, 2);
            const int asked = 1 << (choice - 1);
            const int got = e->oversamplingFactor (ModuleId::Distortion, 0);
            CAPTURE (fs, asked, got);
            REQUIRE (got <= asked);
            REQUIRE (fs * got <= 32.0 * 48000.0 * 1.0001);
            REQUIRE ((got == asked || fs * got * 2.0 > 32.0 * 48000.0)); // capped only when needed
            if (fs <= 48000.0)
                REQUIRE (got == asked);
        }
}

TEST_CASE ("Zero Latency switched while running: the latency follows both ways", "[engine][latency]")
{
    EngineParams p;
    p.saturator.common.driveDb = 12.0;
    auto e = makeEngine (p);
    const auto x = noiseSignal (24000, 3, 0.1);
    render (*e, x, 256);
    const int standard = e->getLatencySamples();
    REQUIRE (standard > 0);
    p.zeroLatency = true;
    e->setParameters (p);
    render (*e, x, 256);
    CHECK (e->getLatencySamples() == 0);
    p.zeroLatency = false;
    e->setParameters (p);
    render (*e, x, 256);
    CHECK (e->getLatencySamples() == standard);
}

TEST_CASE ("Zero-latency cabinet: the same response, 32 samples earlier", "[engine][cabinet][latency]")
{
    for (int model : { 1, 3, 5 })
    {
        Cabinet a, b;
        a.prepare (kFs);
        b.prepare (kFs);
        b.setZeroLatency (true);
        a.setModel (model);
        b.setModel (model);
        double worst = 0.0, peak = 0.0;
        std::vector<double> ha (6000), hb (6000);
        for (int n = 0; n < 6000; ++n)
        {
            double ya = n == 0 ? 1.0 : 0.0, ra = ya, yb = ya, rb = ya;
            a.process (0, ya, ra);
            b.process (1, yb, rb);
            ha[(std::size_t) n] = ya;
            hb[(std::size_t) n] = yb;
            REQUIRE (ra == ya);
            REQUIRE (rb == yb);
        }
        for (int n = 0; n + Cabinet::latency() < 6000; ++n)
        {
            worst = std::max (worst, std::abs (hb[(std::size_t) n] - ha[(std::size_t) (n + Cabinet::latency())]));
            peak = std::max (peak, std::abs (ha[(std::size_t) (n + Cabinet::latency())]));
        }
        REQUIRE (peak > 0.01);
        REQUIRE (worst < 1.0e-9 * peak);
    }
}

TEST_CASE ("True peak: inter-sample peaks of a sine at fs/4 sampled 45 degrees off its crests", "[engine][meters]")
{
    TruePeakMeter tp;
    tp.prepare (kFs);
    std::vector<double> x (48000), y (48000);
    for (std::size_t i = 0; i < x.size(); ++i)
        x[i] = y[i] = std::sin (kTwoPi * 0.25 * (double) i + 0.25 * kPi); // samples at +-0.707
    const double* p[2] = { x.data(), y.data() };
    tp.process (p, 2, (int) x.size());
    const double tpDb = amplitudeToDb (tp.take());
    WARN ("fs/4 sine, sample peak -3.01 dBFS: true peak " << tpDb << " dBTP");
    REQUIRE (std::abs (tpDb) < 0.3);
    tp.reset();
    for (std::size_t i = 0; i < x.size(); ++i)
        x[i] = y[i] = 0.5 * std::sin (kTwoPi * 997.0 * (double) i / kFs);
    tp.process (p, 2, (int) x.size());
    REQUIRE (std::abs (amplitudeToDb (tp.take()) + 6.02) < 0.05);
}

TEST_CASE ("Integrated loudness follows BS.1770-4 gating (EBU Tech 3341 cases)", "[engine][meters]")
{
    // Case 1: stereo 1 kHz at -23 dBFS for 20 s: -23.0 LUFS.
    // Case 3: -36 / -23 / -36 dBFS, 10 / 60 / 10 s: the quiet parts fall below the relative
    // gate: -23.0 LUFS.
    auto run = [] (const std::vector<std::pair<double, double>>& parts) {
        EngineParams p;
        auto e = makeEngine (p);
        for (const auto& [dbfs, seconds] : parts)
        {
            const auto n = (std::size_t) (seconds * kFs);
            Stereo x (2, std::vector<float> (n));
            const double a = std::pow (10.0, dbfs / 20.0);
            for (std::size_t i = 0; i < n; ++i)
                x[0][i] = x[1][i] = (float) (a * std::sin (kTwoPi * 1000.0 * (double) i / kFs));
            render (*e, x, 1024);
        }
        return e->getMeters().outLufsI;
    };
    const float c1 = run ({ { -23.0, 20.0 } });
    const float c3 = run ({ { -36.0, 10.0 }, { -23.0, 60.0 }, { -36.0, 10.0 } });
    WARN ("integrated loudness: case 1 " << c1 << " LUFS, case 3 " << c3 << " LUFS");
    REQUIRE (std::abs (c1 + 23.0f) < 0.1f);
    REQUIRE (std::abs (c3 + 23.0f) < 0.1f);
}

TEST_CASE ("Analysis tap: band and module views never change the output", "[engine][analysis]")
{
    EngineParams p;
    p.saturator.common.enabled = true;
    p.saturator.common.driveDb = 9.0;
    p.distortion.common.enabled = true;
    p.distortion.common.driveDb = 6.0;
    p.bands = 3;
    const auto x = noiseSignal (24000, 8, 0.2);
    auto runWith = [&] (ZhiaEngine::AnalysisKind kind, int band, int module, Stereo& analysis) {
        auto e = makeEngine (p);
        e->setAnalysisTarget (kind, band, module);
        auto y = x;
        analysis.assign (2, std::vector<float> (x[0].size(), 0.0f));
        std::vector<float> in (512), out (512), gen (512), in2 (512), out2 (512), gen2 (512);
        for (std::size_t off = 0; off < x[0].size(); off += 512)
        {
            const int n = (int) std::min<std::size_t> (512, x[0].size() - off);
            ZhiaEngine::Tap tap;
            tap.input = { in.data(), in2.data() };
            tap.output = { out.data(), out2.data() };
            tap.generated = { gen.data(), gen2.data() };
            tap.analysis = { analysis[0].data() + off, analysis[1].data() + off };
            float* ptr[2] = { y[0].data() + off, y[1].data() + off };
            e->process (ptr, 2, n, &tap);
        }
        return y;
    };
    Stereo a0, a1, a2, a3;
    const auto y0 = runWith (ZhiaEngine::AnalysisKind::Output, -1, 0, a0);
    const auto y1 = runWith (ZhiaEngine::AnalysisKind::BandOutput, 1, 0, a1);
    const auto y2 = runWith (ZhiaEngine::AnalysisKind::BandGenerated, 2, 0, a2);
    const auto y3 = runWith (ZhiaEngine::AnalysisKind::ModuleGenerated, 1, (int) ModuleId::Saturator, a3);
    for (int c = 0; c < 2; ++c)
    {
        REQUIRE (y1[(std::size_t) c] == y0[(std::size_t) c]);
        REQUIRE (y2[(std::size_t) c] == y0[(std::size_t) c]);
        REQUIRE (y3[(std::size_t) c] == y0[(std::size_t) c]);
    }
    auto energy = [] (const std::vector<float>& v) {
        double e = 0.0;
        for (float s : v)
            e += (double) s * s;
        return e;
    };
    // The output view is the output; the band and module views carry their own, smaller signals.
    REQUIRE (a0[0] == y0[0]);
    REQUIRE (energy (a1[0]) > 0.0);
    REQUIRE (energy (a1[0]) < energy (y0[0]));
    REQUIRE (energy (a2[0]) > 0.0);
    REQUIRE (energy (a3[0]) > 0.0);
    REQUIRE (energy (a3[0]) < energy (y0[0]));
}
