// Clean Chords: the splitter (streams, resonators, decisions) and its place in the engine
// (docs/DSP_MATHEMATICS.md 11).
#include "DSP/Chords/ChordSplitter.h"
#include "DSP/Engine/ZhiaEngine.h"
#include "Support/AllocationCounter.h"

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

/** Notes with harmonics 1/h (up to 8 kHz), each at `amp` on its fundamental. */
std::vector<double> chord (std::initializer_list<double> notes, double seconds, double amp, double start = 0.0)
{
    std::vector<double> x ((std::size_t) (seconds * kFs), 0.0);
    int seed = 1;
    for (double f0 : notes)
    {
        ++seed;
        for (int h = 1; h * f0 < 8000.0; ++h)
        {
            const double w = kTwoPi * h * f0 / kFs, ph = 0.7 * h * seed;
            for (std::size_t i = (std::size_t) (start * kFs); i < x.size(); ++i)
                x[i] += amp / h * std::sin (w * (double) i + ph);
        }
    }
    const std::size_t fade = 480;
    for (std::size_t i = 0; i < fade; ++i)
        x[(std::size_t) (start * kFs) + i] *= (double) i / (double) fade;
    return x;
}

/** Amplitude of one frequency over the last `n` samples. */
double level (const std::vector<double>& x, double hz, std::size_t n = 24000)
{
    double re = 0.0, im = 0.0, w = 0.0;
    for (std::size_t i = x.size() - n; i < x.size(); ++i)
    {
        const double h = 0.5 - 0.5 * std::cos (kTwoPi * (double) (i - (x.size() - n)) / (double) n);
        re += h * x[i] * std::cos (kTwoPi * hz * (double) i / kFs);
        im += h * x[i] * std::sin (kTwoPi * hz * (double) i / kFs);
        w += h;
    }
    return 2.0 * std::sqrt (re * re + im * im) / w;
}

struct Streams
{
    std::array<std::vector<double>, ChordSplitter::kStreams> u;
    std::vector<double> trust;
};
Streams splitMono (ChordSplitter& s, const std::vector<double>& x, unsigned randomSeed = 0)
{
    Streams r;
    for (auto& u : r.u)
        u.resize (x.size());
    r.trust.resize (x.size());
    std::mt19937 rng (randomSeed);
    std::uniform_int_distribution<int> len (1, 90);
    for (std::size_t off = 0; off < x.size();)
    {
        const int n = (int) std::min<std::size_t> (randomSeed ? (std::size_t) len (rng) : 32, x.size() - off);
        const double* in[2] = { x.data() + off, nullptr };
        double* const out[ChordSplitter::kStreams][2] = { { r.u[0].data() + off, nullptr }, { r.u[1].data() + off, nullptr }, { r.u[2].data() + off, nullptr } };
        s.process (in, 1, n, out, r.trust.data() + off);
        off += (std::size_t) n;
    }
    return r;
}

Stereo stereoOf (const std::vector<double>& x)
{
    Stereo s (2, std::vector<float> (x.size()));
    for (std::size_t i = 0; i < x.size(); ++i)
    {
        s[0][i] = (float) x[i];
        s[1][i] = (float) (0.8 * x[i]);
    }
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
std::unique_ptr<ZhiaEngine> makeEngine (const EngineParams& p, double fs = kFs)
{
    auto e = std::make_unique<ZhiaEngine>();
    e->setParameters (p);
    e->prepare (fs, 512, 2);
    return e;
}
EngineParams driven (double amount)
{
    EngineParams p;
    p.distortion.common.enabled = true;
    p.distortion.type = DistortionType::HardClip;
    p.distortion.common.driveDb = 18.0;
    p.chords.amount = amount;
    return p;
}
std::vector<double> channel (const Stereo& y, int c = 0) { return { y[(std::size_t) c].begin(), y[(std::size_t) c].end() }; }
} // namespace

TEST_CASE ("Chord splitter: the streams always add up to the input", "[chords]")
{
    const int look = GENERATE (0, 4096);
    auto s = std::make_unique<ChordSplitter>();
    s->prepare (kFs, look);
    auto x = chord ({ 130.81, 164.81, 196.0 }, 1.2, 0.1);
    std::mt19937 rng (4);
    std::normal_distribution<double> d (0.0, 0.02);
    for (auto& v : x)
        v += d (rng);
    const auto r = splitMono (*s, x);
    REQUIRE (s->latency() == look);
    double worst = 0.0;
    for (std::size_t i = 0; i < x.size(); ++i)
        worst = std::max (worst, std::abs (r.u[0][i] + r.u[1][i] + r.u[2][i] - (i >= (std::size_t) look ? x[i - (std::size_t) look] : 0.0)));
    REQUIRE (worst < 1.0e-14);
}

TEST_CASE ("Chord splitter: a third leaves the first stream, octaves and fifths stay together", "[chords]")
{
    auto s = std::make_unique<ChordSplitter>();
    s->prepare (kFs, 0);
    const double c3 = 130.81, e3 = 164.81, g3 = 196.0, c4 = 261.63;
    const auto r = splitMono (*s, chord ({ c3, e3, g3, c4 }, 2.0, 0.1));
    auto streamOf = [&] (double hz) {
        int best = 0;
        double top = 0.0, all = 0.0;
        for (int k = 0; k < ChordSplitter::kStreams; ++k)
        {
            const double a = level (r.u[(std::size_t) k], hz);
            all += a;
            if (a > top)
            {
                top = a;
                best = k;
            }
        }
        INFO (hz << " Hz: " << top / all << " of it in stream " << best);
        REQUIRE (top > 0.97 * all); // a partial is in one place
        return best;
    };
    REQUIRE (streamOf (c3) == streamOf (g3));
    REQUIRE (streamOf (c3) == streamOf (2.0 * c3));
    REQUIRE (streamOf (e3) != streamOf (c3));
    for (int h = 2; h <= 6; ++h)
    {
        REQUIRE (streamOf (h * e3) == streamOf (e3));
        if (h != 5) // 5 c3 = 654.05 and 4 e3 = 659.24 are neighbours: checked on their own below
            REQUIRE (streamOf (h * c3) == streamOf (c3));
    }
    // Two partials 5.2 Hz apart: the shared error separates them.
    const auto a = (std::size_t) streamOf (c3), b = (std::size_t) streamOf (e3);
    REQUIRE (level (r.u[b], 5.0 * c3) < 0.2 * level (r.u[a], 5.0 * c3));
    REQUIRE (level (r.u[a], 4.0 * e3) < 0.2 * level (r.u[b], 4.0 * e3));
    REQUIRE (r.trust.back() > 0.95);
    REQUIRE (s->isSplit());
}

TEST_CASE ("Chord splitter: Split Fifths separates a power chord, the default keeps it whole", "[chords]")
{
    const bool fifths = GENERATE (false, true);
    auto s = std::make_unique<ChordSplitter>();
    s->prepare (kFs, 0);
    s->setSplitFifths (fifths);
    (void) splitMono (*s, chord ({ 82.41, 123.47, 164.81 }, 1.5, 0.1));
    REQUIRE (s->isSplit() == fifths);
}

TEST_CASE ("Chord splitter: a single note, noise and silence stay in the first stream", "[chords]")
{
    auto s = std::make_unique<ChordSplitter>();
    s->prepare (kFs, 0);
    auto whole = [] (const Streams& r) {
        double other = 0.0;
        for (std::size_t i = 0; i < r.trust.size(); ++i)
            other = std::max ({ other, std::abs (r.u[1][i]), std::abs (r.u[2][i]) });
        return other;
    };
    REQUIRE (whole (splitMono (*s, chord ({ 110.0 }, 1.5, 0.2))) == 0.0);
    REQUIRE (! s->isSplit());
    s->reset();
    REQUIRE (whole (splitMono (*s, std::vector<double> (20000, 0.0))) == 0.0);
    s->reset();
    std::mt19937 rng (9);
    std::normal_distribution<double> d (0.0, 0.1);
    std::vector<double> noise (72000);
    for (auto& v : noise)
        v = d (rng);
    const auto r = splitMono (*s, noise);
    double trust = 0.0;
    for (double t : r.trust)
        trust += t;
    INFO ("mean trust on noise " << trust / (double) noise.size());
    REQUIRE (trust / (double) noise.size() < 0.05);
}

TEST_CASE ("Chord splitter: the result does not depend on the block partition; no allocation", "[chords][realtime]")
{
    const auto x = chord ({ 146.83, 174.61, 220.0, 261.63 }, 0.9, 0.08);
    auto a = std::make_unique<ChordSplitter>(), b = std::make_unique<ChordSplitter>();
    a->prepare (kFs, 0);
    b->prepare (kFs, 0);
    const auto ra = splitMono (*a, x), rb = splitMono (*b, x, 77);
    for (std::size_t k = 0; k < ra.u.size(); ++k)
    {
        const bool same = ra.u[k] == rb.u[k];
        REQUIRE (same);
    }
    const bool sameTrust = ra.trust == rb.trust;
    REQUIRE (sameTrust);

    std::vector<double> out (3 * 32), trust (32);
    const double* in[2] = { x.data() + 20000, nullptr };
    double* const po[ChordSplitter::kStreams][2] = { { out.data(), nullptr }, { out.data() + 32, nullptr }, { out.data() + 64, nullptr } };
    ScopedAllocationCounter counter;
    for (int k = 0; k < 600; ++k)
        a->process (in, 1, 32, po, trust.data());
    REQUIRE (counter.allocations() == 0);
}

TEST_CASE ("Chord splitter: SSE2 and AVX2 kernels give the same bits", "[chords]")
{
    if (resonatorKernelAvx2() == nullptr)
        SKIP ("no AVX2 on this computer");
    constexpr int n = 24;
    struct Bank
    {
        alignas (32) std::array<double, n> re {}, im {}, c {}, s {}, g {}, lock {}, m1 {}, m2 {};
    } a, b;
    std::mt19937 rng (3);
    std::uniform_real_distribution<double> u (-1.0, 1.0);
    for (std::size_t q = 0; q < (std::size_t) n; ++q)
    {
        const double w = 0.02 + 0.01 * (double) q;
        a.re[q] = u (rng);
        a.im[q] = u (rng);
        a.c[q] = std::cos (w);
        a.s[q] = std::sin (w);
        a.g[q] = 0.002 * (1.0 + u (rng));
        a.m1[q] = q % 3 == 0 ? 1.0 : 0.0;
        a.m2[q] = q % 3 == 1 ? 0.6 : 0.0;
    }
    b = a;
    for (int i = 0; i < 2000; ++i)
    {
        const double in = u (rng);
        double u1, v1, u2, v2;
        const double e1 = resonatorKernelSse2() (a.re.data(), a.im.data(), a.c.data(), a.s.data(), a.g.data(), a.lock.data(), a.m1.data(), a.m2.data(), n, in, u1, v1);
        const double e2 = resonatorKernelAvx2() (b.re.data(), b.im.data(), b.c.data(), b.s.data(), b.g.data(), b.lock.data(), b.m1.data(), b.m2.data(), n, in, u2, v2);
        REQUIRE (e1 == e2);
        REQUIRE (u1 == u2);
        REQUIRE (v1 == v2);
    }
    REQUIRE (a.re == b.re);
    REQUIRE (a.lock == b.lock);
}

TEST_CASE ("Clean Chords removes the dissonant products, not the notes; no latency when live", "[chords][engine]")
{
    const auto x = stereoOf (chord ({ 261.63, 329.63, 392.0 }, 2.0, 0.12));
    auto off = makeEngine (driven (0.0)), on = makeEngine (driven (1.0));
    REQUIRE (on->getLatencySamples() == off->getLatencySamples());
    REQUIRE (on->latencyFor (driven (1.0)) == on->getLatencySamples());
    const auto yOff = channel (render (*off, x, 512)), yOn = channel (render (*on, x, 512));
    // Products of the third: e - c, 2c - e, e + c, c + g - e.
    for (double hz : { 68.0, 193.63, 591.26, 324.0 })
    {
        INFO (hz << " Hz: " << 20.0 * std::log10 (level (yOff, hz)) << " dB without, " << 20.0 * std::log10 (level (yOn, hz)) << " dB with");
        if (level (yOff, hz) > 1.0e-3)
            REQUIRE (level (yOn, hz) < 0.25 * level (yOff, hz));
    }
    for (double hz : { 261.63, 329.63, 392.0 })
        REQUIRE (std::abs (20.0 * std::log10 (level (yOn, hz) / level (yOff, hz))) < 3.0);
    const auto& m = on->getMeters();
    REQUIRE (m.chordsOn);
    REQUIRE (m.chordNotes >= 3);
    REQUIRE (m.chordTrust > 0.9f);
}

TEST_CASE ("Clean Chords: single notes sound exactly as without it", "[chords][engine]")
{
    const auto x = stereoOf (chord ({ 110.0 }, 1.0, 0.25));
    auto off = makeEngine (driven (0.0)), on = makeEngine (driven (1.0));
    const bool same = render (*off, x, 256) == render (*on, x, 256);
    REQUIRE (same);
}

TEST_CASE ("Clean Chords never touches the linear part", "[chords][engine][reconstruction]")
{
    // Harmonics 0 %: only the linear reference is left, chord or not.
    auto p = driven (0.0), q = driven (1.0);
    for (auto* e : { &p, &q })
    {
        e->zhia.harmonics = 0.0;
        e->bands = 3;
        e->preEq.enabled = true;
        e->preEq.highShelfDb = 4.0;
    }
    const auto x = stereoOf (chord ({ 130.81, 164.81, 196.0 }, 1.5, 0.12));
    auto off = makeEngine (p), on = makeEngine (q);
    const auto a = render (*off, x, 512), b = render (*on, x, 512);
    double worst = 0.0;
    for (std::size_t i = 0; i < a[0].size(); ++i)
        worst = std::max (worst, (double) std::abs (a[0][i] - b[0][i]));
    REQUIRE (worst < 1.0e-6);
}

TEST_CASE ("Clean Chords: Studio reports its look-ahead and stays aligned with the dry signal", "[chords][engine][latency]")
{
    auto p = driven (1.0);
    p.chords.studio = true;
    auto live = makeEngine (driven (1.0)), studio = makeEngine (p);
    REQUIRE (studio->getLatencySamples() == live->getLatencySamples() + ChordSplitter::studioLookAhead (kFs));
    REQUIRE (studio->latencyFor (p) == studio->getLatencySamples());
    // Mix 0: the dry signal, late by exactly the reported latency.
    p.mix = 0.0;
    auto dry = makeEngine (p);
    const auto L = (std::size_t) dry->getLatencySamples();
    const auto x = stereoOf (chord ({ 261.63, 329.63 }, 0.6, 0.1));
    const auto y = render (*dry, x, 512);
    for (std::size_t i = L; i < x[0].size(); i += 7)
        REQUIRE (std::abs (y[0][i] - x[0][i - L]) < 1.0e-6f);
    // Zero Latency wins over Studio.
    p.zeroLatency = true;
    REQUIRE (makeEngine (p)->getLatencySamples() == 0);
}

TEST_CASE ("Clean Chords: independent of the block size and of the threads", "[chords][engine][realtime][threads]")
{
    auto p = driven (0.7);
    p.saturator.common.enabled = true;
    p.bands = 2;
    p.stereo = StereoMode::MidSide;
    const auto x = stereoOf (chord ({ 146.83, 174.61, 220.0, 261.63 }, 0.8, 0.1));
    auto a = makeEngine (p), b = makeEngine (p);
    p.multithreading = false;
    auto c = makeEngine (p);
    const auto ya = render (*a, x, 512);
    const bool blocks = ya == render (*b, x, 0, 21), threads = ya == render (*c, x, 128); // (no printing of the signals)
    REQUIRE (blocks);
    REQUIRE (threads);
}

TEST_CASE ("Clean Chords switched on while running: allocation outside the audio thread, no dropout", "[chords][engine][realtime]")
{
    auto e = makeEngine (driven (0.0));
    const auto x = stereoOf (chord ({ 261.63, 329.63, 392.0 }, 3.0, 0.12));
    auto y = x;
    bool asked = false;
    for (std::size_t off = 0; off + 256 <= x[0].size(); off += 256)
    {
        if (off == 256 * 40)
            e->setParameters (driven (1.0));
        if (e->chordGraphsMissing())
        {
            asked = true;
            e->allocateChordGraphs(); // what the plug-in's timer does
        }
        float* p[2] = { y[0].data() + off, y[1].data() + off };
        if (off > 256 * 60)
        {
            ScopedAllocationCounter counter;
            e->process (p, 2, 256);
            REQUIRE (counter.allocations() == 0);
        }
        else
            e->process (p, 2, 256);
    }
    REQUIRE (asked);
    REQUIRE (e->getMeters().chordsOn);
    // The output level never falls away during the change.
    for (std::size_t off = 9600; off + 4800 < y[0].size(); off += 2400)
    {
        double a = 0.0;
        for (std::size_t i = off; i < off + 4800; ++i)
            a += (double) y[0][i] * y[0][i];
        REQUIRE (std::sqrt (a / 4800.0) > 0.02);
    }
}

TEST_CASE ("Clean Chords stays finite on pathological input, at every rate", "[chords][engine][stability]")
{
    const double fs = GENERATE (44100.0, 96000.0, 192000.0);
    auto p = driven (1.0);
    p.chords.splitFifths = true;
    auto e = makeEngine (p, fs);
    std::mt19937 rng (5);
    std::uniform_real_distribution<float> u (-1.0f, 1.0f);
    Stereo x (2, std::vector<float> ((std::size_t) (0.5 * fs)));
    for (std::size_t i = 0; i < x[0].size(); ++i)
    {
        const std::size_t part = i * 5 / x[0].size();
        const float v = part == 0 ? 20.0f * u (rng) : part == 1 ? (i % 1000 == 0 ? 1.0e6f : 0.0f) : part == 2 ? (i % 97 == 0 ? std::nanf ("") : u (rng))
                                                     : part == 3 ? (float) std::sin (0.05 * (double) i) * 4.0f : 1.0e-30f;
        x[0][i] = v;
        x[1][i] = -v;
    }
    const auto y = render (*e, x, 333);
    for (const auto& c : y)
        for (float v : c)
            REQUIRE (std::isfinite (v));
}

TEST_CASE ("ADAPT changes how much is generated and nothing of the linear part", "[adapt][engine]")
{
    const auto x = stereoOf (chord ({ 220.0 }, 1.0, 0.03));
    auto p = driven (0.0);
    p.distortion.type = DistortionType::SoftClip;
    auto q = p;
    q.adaptDb = 12.0;
    auto a = makeEngine (p), b = makeEngine (q);
    (void) render (*a, x, 512);
    (void) render (*b, x, 512);
    REQUIRE (b->getLatencySamples() == a->getLatencySamples());
    REQUIRE (b->getMeters().generatedDb > a->getMeters().generatedDb + 6.0f);
    for (auto* e : { &p, &q })
        e->zhia.harmonics = 0.0;
    auto c = makeEngine (p), d = makeEngine (q);
    const auto yc = render (*c, x, 512), yd = render (*d, x, 512);
    for (std::size_t i = 0; i < yc[0].size(); i += 3)
        REQUIRE (std::abs (yc[0][i] - yd[0][i]) < 2.0e-6f);
}
