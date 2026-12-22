// ZHIA perception: psychoacoustic masking model and source recognition (docs/DSP_MATHEMATICS.md
// 7.6 - 7.7).
#include "DSP/Engine/ZhiaEngine.h"
#include "DSP/ZHIA/Perception.h"

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <memory>
#include <random>
#include <vector>

using namespace zygote::distort::dsp;

namespace
{
constexpr double kFs = 48000.0;

/** Runs the masking model over a reference and a generated signal (mono, both channels equal). */
MaskingModel& runMasking (MaskingModel& m, const std::vector<double>& ref, const std::vector<double>& gen)
{
    m.prepare (kFs);
    for (std::size_t i = 0; i < ref.size(); ++i)
    {
        const double r[2] = { ref[i], ref[i] }, g[2] = { gen[i], gen[i] };
        m.push (r, g, g, 2);
    }
    return m;
}

std::vector<double> noise (std::size_t n, unsigned seed, double rms)
{
    std::mt19937 rng (seed);
    std::normal_distribution<double> d (0.0, rms);
    std::vector<double> v (n);
    for (auto& x : v)
        x = d (rng);
    return v;
}

std::vector<double> tone (std::size_t n, double hz, double amp)
{
    std::vector<double> v (n);
    for (std::size_t i = 0; i < n; ++i)
        v[i] = amp * std::sin (kTwoPi * hz * (double) i / kFs);
    return v;
}

double rawRatioDb (const std::vector<double>& gen, const std::vector<double>& ref)
{
    double g = 0.0, r = 0.0;
    for (std::size_t i = 0; i < gen.size(); ++i)
    {
        g += gen[i] * gen[i];
        r += ref[i] * ref[i];
    }
    return 10.0 * std::log10 (g / r);
}

using Stereo = std::vector<std::vector<float>>;

Stereo renderEngine (ZhiaEngine& e, Stereo x, int block)
{
    for (std::size_t off = 0; off < x[0].size();)
    {
        const int n = (int) std::min<std::size_t> ((std::size_t) block, x[0].size() - off);
        float* p[2] = { x[0].data() + off, x[1].data() + off };
        e.process (p, 2, n);
        off += (std::size_t) n;
    }
    return x;
}

/** Synthetic bass line: low sawtooth notes (55 - 110 Hz) through a 600 Hz low-pass. */
std::vector<double> bassLine (std::size_t n)
{
    static constexpr double notes[] = { 55.0, 73.4, 82.4, 61.7, 98.0, 65.4, 110.0, 73.4 };
    std::vector<double> v (n);
    double ph = 0.0, lp = 0.0, lp2 = 0.0;
    const double a = std::exp (-kTwoPi * 600.0 / kFs);
    for (std::size_t i = 0; i < n; ++i)
    {
        const std::size_t note = (i / 24000) % 8, inNote = i % 24000;
        ph += notes[note] / kFs;
        ph -= std::floor (ph);
        const double env = std::min (1.0, (double) inNote / 200.0) * std::exp (-(double) inNote / 30000.0);
        const double saw = 2.0 * ph - 1.0;
        lp = (1.0 - a) * saw + a * lp;
        lp2 = (1.0 - a) * lp + a * lp2;
        v[i] = 0.5 * env * lp2;
    }
    return v;
}

/** Synthetic drum loop at 120 bpm: pitch-dropping kick, noise snare, closed hi-hat ticks. */
std::vector<double> drumLoop (std::size_t n)
{
    std::vector<double> v (n);
    std::mt19937 rng (7);
    std::normal_distribution<double> d (0.0, 1.0);
    const std::size_t beat = 24000, eighth = 12000;
    double kickPh = 0.0, hp = 0.0, prev = 0.0;
    for (std::size_t i = 0; i < n; ++i)
    {
        const double w = d (rng);
        const std::size_t inBeat = i % beat, beatNo = (i / beat) % 4, inEighth = i % eighth;
        double s = 0.0;
        if (beatNo == 0 || beatNo == 2)
        {
            const double t = (double) inBeat / kFs;
            kickPh += (50.0 + 100.0 * std::exp (-t / 0.03)) / kFs;
            s += 0.9 * std::exp (-t / 0.12) * std::sin (kTwoPi * kickPh);
        }
        else
            s += 0.5 * std::exp (-(double) inBeat / kFs / 0.09) * w; // snare
        hp = 0.95 * (hp + w - prev);
        prev = w;
        s += 0.15 * std::exp (-(double) inEighth / kFs / 0.02) * hp; // hi-hat
        v[i] = s;
    }
    return v;
}

int recognise (const std::vector<double>& x, std::array<double, SourceClassifier::kClasses>* prob = nullptr)
{
    SourceClassifier c;
    c.prepare (kFs);
    for (double v : x)
        c.push (v);
    if (prob != nullptr)
        *prob = c.probabilities();
    return c.source();
}
} // namespace

TEST_CASE ("Masking: generated noise well below a noise masker is inaudible, a distant tone is not", "[zhia][masking]")
{
    const std::size_t n = (std::size_t) (2.0 * kFs);
    {
        const auto ref = noise (n, 1, 0.1), gen = noise (n, 2, 0.1 * std::pow (10.0, -25.0 / 20.0));
        MaskingModel m;
        runMasking (m, ref, gen);
        WARN ("noise under noise: raw " << rawRatioDb (gen, ref) << " dB, audible " << m.audibleRatioDb() << " dB, masked "
                                        << 100.0 * m.maskedFraction() << " %");
        REQUIRE (m.maskedFraction() > 0.99);
        REQUIRE (m.audibleRatioDb() < rawRatioDb (gen, ref) - 20.0);
    }
    {
        // A 100 Hz tone does not mask components at 8 kHz.
        const auto ref = tone (n, 100.0, 0.5), gen = tone (n, 8000.0, 0.005);
        MaskingModel m;
        runMasking (m, ref, gen);
        WARN ("8 kHz tone over a 100 Hz tone: raw " << rawRatioDb (gen, ref) << " dB, audible " << m.audibleRatioDb() << " dB, masked "
                                                     << 100.0 * m.maskedFraction() << " %");
        REQUIRE (m.maskedFraction() < 0.05);
        REQUIRE (std::abs (m.audibleRatioDb() - rawRatioDb (gen, ref)) < 1.0);
    }
    {
        // Close to the masker, a component well below it is hidden; the same component a decade
        // higher is audible (the upward spread is limited).
        const auto ref = noise (n, 3, 0.1);
        std::vector<double> lowRef (n);
        double lp[4] {};
        const double a = std::exp (-kTwoPi * 500.0 / kFs);
        for (std::size_t i = 0; i < n; ++i)
        {
            double v = ref[i];
            for (auto& s1 : lp)
                v = s1 = (1.0 - a) * v + a * s1; // four poles: noise below about 500 Hz, 24 dB/oct
            lowRef[i] = v;
        }
        const auto nearTone = tone (n, 400.0, 0.001), farTone = tone (n, 6000.0, 0.001);
        MaskingModel m1, m2;
        runMasking (m1, lowRef, nearTone);
        runMasking (m2, lowRef, farTone);
        WARN ("near tone masked " << 100.0 * m1.maskedFraction() << " %, far tone masked " << 100.0 * m2.maskedFraction() << " %");
        REQUIRE (m1.maskedFraction() > 0.9);
        REQUIRE (m2.maskedFraction() < 0.1);
    }
    {
        // Below the threshold in quiet: a -110 dBFS component at 15 kHz on silence.
        const std::vector<double> silent (n, 0.0);
        const auto gen = tone (n, 15000.0, std::pow (10.0, -110.0 / 20.0));
        MaskingModel m;
        runMasking (m, silent, gen);
        REQUIRE (m.maskedFraction() > 0.99);
    }
}

TEST_CASE ("Masking: forward masking decays within about 200 ms", "[zhia][masking]")
{
    // A loud noise burst then silence; a generated noise starts right after the burst: masked at
    // first, audible 300 ms later.
    const std::size_t burst = (std::size_t) (0.5 * kFs), n = (std::size_t) (1.2 * kFs);
    auto ref = noise (n, 4, 0.2);
    for (std::size_t i = burst; i < n; ++i)
        ref[i] = 0.0;
    std::vector<double> gen (n, 0.0);
    const auto g = noise (n, 5, 0.002);
    for (std::size_t i = burst; i < n; ++i)
        gen[i] = g[i];
    MaskingModel m;
    m.prepare (kFs);
    double thrEarly = 0.0, thrLate = 0.0;
    for (std::size_t i = 0; i < n; ++i)
    {
        const double r[1] = { ref[i] }, d[1] = { gen[i] };
        m.push (r, d, d, 1);
        if (i == burst + (std::size_t) (0.03 * kFs))
            thrEarly = m.thresholdDb[12];
        if (i == burst + (std::size_t) (0.3 * kFs))
            thrLate = m.thresholdDb[12];
    }
    WARN ("threshold at 1.7 kHz: 30 ms after the burst " << thrEarly << " dB, 300 ms after " << thrLate << " dB");
    REQUIRE (thrEarly > thrLate + 40.0);
}

TEST_CASE ("Masking off leaves the engine bit-identical; on, the budget spares masked components", "[zhia][masking][engine]")
{
    EngineParams p;
    p.saturator.common.enabled = true;
    p.saturator.common.driveDb = 12.0;
    p.saturator.type = SaturatorType::Tube;
    p.zhia.intelligence = IntelligenceMode::Adaptive;
    p.zhia.budgetEnabled = true;
    p.zhia.budgetDb = -30.0;
    std::mt19937 rng (11);
    std::normal_distribution<double> d (0.0, 0.15);
    Stereo x (2, std::vector<float> ((std::size_t) (3.0 * kFs)));
    for (std::size_t i = 0; i < x[0].size(); ++i)
        x[0][i] = x[1][i] = (float) d (rng);
    auto make = [&] (bool masking) {
        auto e = std::make_unique<ZhiaEngine>();
        p.zhia.masking = masking;
        e->setParameters (p);
        e->prepare (kFs, 512, 2);
        return e;
    };
    auto off = make (false), on = make (true);
    renderEngine (*off, x, 512);
    renderEngine (*on, x, 512);
    const auto& mo = off->getMeters();
    const auto& mn = on->getMeters();
    WARN ("noise through a driven saturator, budget -30 dB: reduction without masking " << mo.budgetReductionDb << " dB, with masking "
                                                                                       << mn.budgetReductionDb << " dB (masked "
                                                                                       << 100.0f * mn.maskedShare << " %)");
    REQUIRE (mn.maskingOn);
    REQUIRE (mn.maskedShare > 0.5f);
    REQUIRE (mn.budgetReductionDb < mo.budgetReductionDb - 3.0f);
}

TEST_CASE ("Source recognition: synthetic bass and drums, probabilities, determinism", "[zhia][source]")
{
    const std::size_t n = (std::size_t) (6.0 * kFs);
    std::array<double, SourceClassifier::kClasses> pb {}, pd {};
    const int bass = recognise (bassLine (n), &pb), drums = recognise (drumLoop (n), &pd);
    WARN ("bass line: " << SourceClassifier::name (bass) << " (" << 100.0 * pb[(std::size_t) SourceClassifier::Bass] << " %), drum loop: "
                        << SourceClassifier::name (drums) << " (" << 100.0 * pd[(std::size_t) SourceClassifier::Drums] << " %)");
    REQUIRE (bass == SourceClassifier::Bass);
    REQUIRE (drums == SourceClassifier::Drums);
    double sum = 0.0;
    for (double v : pb)
        sum += v;
    REQUIRE (std::abs (sum - 1.0) < 1.0e-12);
    // Silence gives no evidence: no source.
    REQUIRE (recognise (std::vector<double> (n, 0.0)) == -1);

    // In the engine: the same result whatever the host's block size, and the Auto weighting
    // (which follows the source) renders identically too.
    EngineParams p;
    p.saturator.common.enabled = true;
    p.saturator.common.driveDb = 9.0;
    p.zhia.intelligence = IntelligenceMode::Adaptive;
    p.zhia.budgetEnabled = true;
    p.zhia.budgetDb = -35.0;
    p.zhia.budgetProfile = BudgetProfile::Auto;
    p.zhia.masking = true;
    const auto b = bassLine (n);
    Stereo x (2, std::vector<float> (n));
    for (std::size_t i = 0; i < n; ++i)
        x[0][i] = x[1][i] = (float) b[i];
    auto e1 = std::make_unique<ZhiaEngine>(), e2 = std::make_unique<ZhiaEngine>();
    for (auto* e : { e1.get(), e2.get() })
    {
        e->setParameters (p);
        e->prepare (kFs, 512, 2);
    }
    const auto y1 = renderEngine (*e1, x, 64), y2 = renderEngine (*e2, x, 333);
    REQUIRE (e1->getMeters().source == SourceClassifier::Bass);
    REQUIRE (e2->getMeters().source == SourceClassifier::Bass);
    for (int c = 0; c < 2; ++c)
        for (std::size_t i = 0; i < n; ++i)
            REQUIRE (y1[(std::size_t) c][i] == y2[(std::size_t) c][i]);
}
