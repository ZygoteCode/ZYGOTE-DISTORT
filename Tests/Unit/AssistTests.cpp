// ADAPT and LISTEN: level search, measurements on a signal, taste model, proposals
// (docs/DSP_MATHEMATICS.md 12 and 13).
#include "DSP/Assist/Listen.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <cmath>
#include <memory>
#include <random>
#include <set>

using namespace zygote::distort::dsp;
using namespace zygote::distort::dsp::assist;

namespace
{
/** A voice-like line: gliding harmonics with a syllabic level, at the given peak. */
Excerpt material (double seconds, double peak)
{
    Excerpt x;
    x.sampleRate = 48000.0;
    x.channels = 1;
    const int n = (int) (seconds * x.sampleRate);
    std::vector<double> v ((std::size_t) n);
    double phase = 0.0, top = 0.0;
    for (int i = 0; i < n; ++i)
    {
        const double t = i / x.sampleRate, f0 = 190.0 + 40.0 * std::sin (kTwoPi * 0.4 * t) + 3.0 * std::sin (kTwoPi * 5.5 * t);
        phase += kTwoPi * f0 / x.sampleRate;
        double s = 0.0;
        for (int h = 1; h <= 18; ++h)
            s += std::sin (h * phase) / (h * (1.0 + std::pow (h * f0 / 2500.0, 2.0)));
        v[(std::size_t) i] = s * (0.55 + 0.45 * std::sin (kTwoPi * 3.0 * t));
        top = std::max (top, std::abs (v[(std::size_t) i]));
    }
    x.data[0].resize ((std::size_t) n);
    for (int i = 0; i < n; ++i)
        x.data[0][(std::size_t) i] = (float) (v[(std::size_t) i] * peak / top);
    return x;
}
Setting saturatorSetting (double drive)
{
    Setting s;
    s.values = defaultValues();
    s.setChoice ("satType", "Tape");
    s.set ("satDrive", (float) drive);
    return s;
}
} // namespace

TEST_CASE ("Level search: monotonic, saturating and flat functions", "[assist]")
{
    int calls = 0;
    const auto line = solveLevel ([&] (double v) { ++calls; return 1.3 * v - 20.0; }, -24.0, 24.0, 0.0, -10.0, 0.1, 8);
    REQUIRE (line.ok);
    REQUIRE (std::abs (line.reached + 10.0) <= 0.1);
    REQUIRE (calls <= 4);
    const auto knee = solveLevel ([] (double v) { return -30.0 / (1.0 + std::exp (0.35 * v)); }, -24.0, 24.0, -10.0, -8.0, 0.2, 9);
    REQUIRE (std::abs (knee.reached + 8.0) <= 0.2);
    const auto flat = solveLevel ([] (double) { return -30.0; }, -24.0, 24.0, 2.0, -10.0, 0.2, 6);
    REQUIRE (flat.value == 2.0); // nothing to gain: stay where it started
    REQUIRE (! solveLevel ([] (double) { return std::nan (""); }, 0.0, 1.0, 0.5, 0.0, 0.1, 5).ok);
}

TEST_CASE ("ADAPT brings the preset's amount of distortion to a quieter and to a louder signal", "[assist][adapt]")
{
    const double peak = GENERATE (0.05, 0.8);
    Probe probe;
    const auto reference = material (3.0, 0.4), user = material (3.0, peak);
    const auto s = saturatorSetting (9.0);
    const double target = probe.run (s, reference, 0, reference.size(), false).generatedDb;
    const double before = probe.run (s, user, 0, user.size(), false).generatedDb;
    REQUIRE (std::abs (before - target) > 3.0);
    const auto r = solveAdapt (probe, s, user, target);
    REQUIRE (r.ok);
    REQUIRE (std::abs (r.generatedDb - target) < 0.3);
    REQUIRE (std::abs (r.adaptDb - 20.0 * std::log10 (0.4 / peak)) < 1.0); // the same signal: only the level differs
    REQUIRE (r.renders <= 7);
    auto adapted = s;
    adapted.set ("adapt", (float) r.adaptDb);
    adapted.set ("adaptTrim", (float) r.trimDb);
    const auto after = probe.run (adapted, user, 0, user.size(), false);
    REQUIRE (std::abs (after.outLufs - after.inLufs) < 0.3);
    // Nothing generated, nothing to adapt.
    auto clean = s;
    clean.set ("satOn", 0.0f);
    REQUIRE (! solveAdapt (probe, clean, user, target).ok);
}

TEST_CASE ("A measurement does not depend on what the probe measured before", "[assist]")
{
    const auto x = material (1.0, 0.4);
    Probe fresh, used;
    const auto a = fresh.run (saturatorSetting (14.0), x, 0, x.size(), true);
    auto other = saturatorSetting (2.0);
    applyRecipe (10, other);
    (void) used.run (other, x, 0, x.size(), true);
    const auto b = used.run (saturatorSetting (14.0), x, 0, x.size(), true);
    REQUIRE (a.generatedDb == b.generatedDb);
    REQUIRE (a.audibleDb == b.audibleDb);
    REQUIRE (a.outLufs == b.outLufs);
}

TEST_CASE ("Amplitude histogram predicts the level a memoryless curve generates", "[assist]")
{
    const auto x = material (2.0, 0.6);
    AmplitudeHistogram h;
    h.build (x, { 0, x.size() }, 1.0);
    for (double drive : { 1.0, 3.0, 8.0 })
    {
        ShapeParams p;
        double gen = 0.0, lin = 0.0;
        for (float v : x.data[0])
        {
            const double u = drive * v, y = shapeValue (ShapeType::Tanh, u, p);
            gen += (y - u) * (y - u);
            lin += u * u;
        }
        REQUIRE (std::abs (h.generatedDb (ShapeType::Tanh, p, drive, 0.0) - 10.0 * std::log10 (gen / lin)) < 0.5);
    }
}

TEST_CASE ("Taste model: learns a direction and a favourite region, forgets, survives contradictions", "[assist][taste]")
{
    TasteModel t;
    REQUIRE (t.liking ({}) == 0.0);
    REQUIRE (t.consistency() == 1.0);
    // A user who always prefers less top (coordinate 1) and about -1 of amount (coordinate 0).
    auto liked = [] (const TasteModel::Point& p) { return -1.2 * p[1] - 0.8 * (p[0] + 1.0) * (p[0] + 1.0); };
    std::mt19937 rng (12);
    std::uniform_real_distribution<double> u (-2.0, 2.0);
    auto point = [&] { return TasteModel::Point { u (rng), u (rng), u (rng), u (rng), u (rng) }; };
    for (int k = 0; k < 25; ++k)
    {
        const auto a = point(), b = point();
        t.add (liked (a) > liked (b) ? TasteModel::Answer { a, b, 1.0 } : TasteModel::Answer { b, a, 1.0 });
    }
    int right = 0;
    for (int k = 0; k < 200; ++k)
    {
        const auto a = point(), b = point();
        right += (liked (a) > liked (b)) == (t.liking (a) > t.liking (b)) ? 1 : 0;
    }
    INFO ("predicts " << right << " of 200 new comparisons");
    REQUIRE (right >= 150);
    REQUIRE (t.consistency() > 0.9);
    REQUIRE (t.uncertainty ({ 0.0, 0.0, 0.0, 0.0, 0.0 }) < t.uncertainty ({ 5.0, 5.0, 5.0, 5.0, 5.0 }));
    // The same question answered both ways: no opinion.
    TasteModel c;
    const TasteModel::Point p { 1, 0, 0, 0, 0 }, q { -1, 0, 0, 0, 0 };
    c.add ({ p, q, 1.0 });
    c.add ({ q, p, 1.0 });
    REQUIRE (std::abs (c.liking (p) - c.liking (q)) < 1.0e-6);
    // "Much better" says more; the oldest answers are dropped.
    TasteModel weak, strong;
    weak.add ({ p, q, 1.0 });
    strong.add ({ p, q, 2.0 });
    REQUIRE (strong.liking (p) > weak.liking (p));
    for (int k = 0; k < TasteModel::kMaxAnswers + 10; ++k)
        weak.add ({ p, q, 1.0 });
    REQUIRE ((int) weak.answers().size() == TasteModel::kMaxAnswers);
    REQUIRE (std::isfinite (weak.liking (p)));
    weak.clear();
    REQUIRE (weak.liking (p) == 0.0);
}

TEST_CASE ("Recipes: complete, distinct, and they leave the user's own controls alone", "[assist][listen]")
{
    std::set<std::string> names;
    for (int r = 0; r < recipeCount(); ++r)
    {
        INFO (recipeName (r));
        REQUIRE (names.insert (recipeName (r)).second);
        Setting s;
        s.values = defaultValues();
        s.set ("preHsGain", 3.0f);
        s.set ("inputGain", -4.0f);
        s.set ("chordAmount", 0.5f);
        s.set ("adapt", 6.0f);
        applyRecipe (r, s);
        REQUIRE (s.get ("preHsGain") == 3.0f);
        REQUIRE (s.get ("inputGain") == -4.0f);
        REQUIRE (s.get ("chordAmount") == 0.5f);
        REQUIRE (s.get ("adapt") == 0.0f); // the amount is set by the search itself
        REQUIRE (s.get ("satOn") + s.get ("distOn") + s.get ("drvOn") + s.get ("excOn") == 1.0f);
    }
    REQUIRE (recipeCount() >= 30);
}

TEST_CASE ("LISTEN: four different proposals at the input's loudness; the taste moves them", "[assist][listen]")
{
    ListenJob job;
    job.goal = Goal::Warmth;
    job.excerpt = material (1.2, 0.3);
    job.current.values = defaultValues();
    float last = -1.0f;
    bool rising = true;
    const auto first = listen (job, 2, [&] (float p) { rising = rising && p >= last; last = p; }, nullptr);
    REQUIRE (first.size() == 4);
    REQUIRE (rising);
    REQUIRE (last == 1.0f);
    std::set<int> used;
    for (const auto& p : first)
    {
        INFO (p.name << ": " << p.detail);
        REQUIRE (used.insert (p.recipe).second);
        REQUIRE (std::abs (p.measure.outLufs - p.measure.inLufs) < 0.5);
        REQUIRE (p.measure.audibleDb > -40.0);
        REQUIRE (! p.detail.empty());
    }
    // The threads do not change the result.
    const auto again = listen (job, 1, {}, nullptr);
    REQUIRE (again.size() == first.size());
    for (std::size_t k = 0; k < first.size(); ++k)
    {
        const bool same = again[k].setting.values == first[k].setting.values;
        REQUIRE (same);
    }
    // Who finds everything too distorted gets less of it, who likes bright harmonics brighter ones.
    auto mean = [] (const std::vector<Proposal>& list, std::size_t coordinate) {
        double sum = 0.0;
        for (const auto& p : list)
            sum += p.point[coordinate];
        return sum / (double) list.size();
    };
    for (int k = 0; k < 10; ++k)
        job.taste.add ({ { -1.0 - 0.1 * k, 0, 0, 0, 0 }, { 0.6 + 0.1 * k, 0, 0, 0, 0 }, 2.0 });
    const auto less = listen (job, 2, {}, nullptr);
    INFO ("amount " << mean (first, 0) << " before, " << mean (less, 0) << " after");
    REQUIRE (mean (less, 0) < mean (first, 0) - 0.4);
    job.taste.clear();
    for (int k = 0; k < 10; ++k)
        job.taste.add ({ { 0, 0.8 + 0.1 * k, 0, 0, 0 }, { 0, -0.8 - 0.1 * k, 0, 0, 0 }, 2.0 });
    const auto bright = listen (job, 2, {}, nullptr);
    INFO ("top " << mean (first, 1) << " before, " << mean (bright, 1) << " after");
    REQUIRE (mean (bright, 1) > mean (first, 1) + 0.3);
    std::atomic<bool> stop { true };
    REQUIRE (listen (job, 2, {}, &stop).empty());
}

TEST_CASE ("LISTEN with a reference: four amounts, light to heavy, the heavy one as dense as the recording", "[assist][listen]")
{
    // The recording is the material through a heavy setting.
    const auto x = material (1.2, 0.3);
    auto heavy = saturatorSetting (30.0);
    auto e = std::make_unique<ZhiaEngine>();
    e->setParameters (heavy.engineParams());
    e->prepare (x.sampleRate, 512, 1);
    Excerpt ref = x;
    for (int off = 0; off < ref.size(); off += 512)
    {
        float* p[2] = { ref.data[0].data() + off, nullptr };
        e->process (p, 1, std::min (512, ref.size() - off));
    }
    ListenJob job;
    job.goal = Goal::Reference;
    job.reference = referenceProfile (ref);
    REQUIRE (job.reference.ok);
    job.excerpt = x;
    job.current.values = defaultValues();
    const auto found = listen (job, 2, {}, nullptr);
    REQUIRE (found.size() == 4);
    std::set<int> used;
    for (std::size_t k = 0; k < found.size(); ++k)
    {
        INFO (found[k].name << ": audible " << found[k].measure.audibleDb << " dB, crest " << found[k].measure.outCrestDb << " dB, recording "
                            << job.reference.outCrestDb << " dB");
        REQUIRE (used.insert (found[k].recipe).second);
        if (k > 0)
            REQUIRE (found[k].measure.audibleDb > found[k - 1].measure.audibleDb);
        if (k == 3)
            REQUIRE (std::abs (found[k].measure.outCrestDb - job.reference.outCrestDb) < 2.5);
    }
}
