// Modulation matrix, tempo sync, step sequencer, MIDI, A/B/C morph (docs/DSP_MATHEMATICS.md 9).
#include "DSP/Engine/Modulation.h"
#include "DSP/Engine/ParamTable.h"
#include "DSP/Engine/ZhiaEngine.h"

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <memory>
#include <random>
#include <set>
#include <vector>

using namespace zygote::distort::dsp;

namespace
{
constexpr double kFs = 48000.0;
using Stereo = std::vector<std::vector<float>>;

/** Parameter values, all four modules off by default (a transparent engine: levels are exact). */
struct Values
{
    std::vector<float> v = [] {
        auto d = defaultValues();
        for (const char* id : { "distOn", "drvOn", "excOn", "satOn" })
            d[(std::size_t) findParam (id)] = 0.0f;
        return d;
    }();
    Values& set (const std::string& id, float x)
    {
        const int k = findParam (id);
        REQUIRE (k >= 0);
        v[(std::size_t) k] = x;
        return *this;
    }
    Values& choice (const std::string& id, const std::string& name)
    {
        const int k = findParam (id);
        REQUIRE (k >= 0);
        const auto& c = paramTable()[(std::size_t) k].choices;
        const auto it = std::find (c.begin(), c.end(), name);
        REQUIRE (it != c.end());
        v[(std::size_t) k] = (float) (it - c.begin());
        return *this;
    }
    Values& dest (int slot, const std::string& source, const std::string& paramId, float amount)
    {
        const std::string n = std::to_string (slot);
        choice ("mod" + n + "Source", source);
        choice ("mod" + n + "Dest", paramId);
        return set ("mod" + n + "Amount", amount);
    }
};

std::unique_ptr<ZhiaEngine> makeEngine (const Values& values, bool giveValues = true)
{
    auto e = std::make_unique<ZhiaEngine>();
    if (giveValues)
        e->setParameterValues (values.v.data(), (int) values.v.size());
    e->setParameters (paramsFromValues (values.v));
    e->prepare (kFs, 512, 2);
    return e;
}

Stereo sine (std::size_t n, double hz, double amp)
{
    Stereo s (2, std::vector<float> (n));
    for (std::size_t i = 0; i < n; ++i)
        s[0][i] = s[1][i] = (float) (amp * std::sin (kTwoPi * hz * (double) i / kFs));
    return s;
}

struct Note
{
    std::size_t at;
    bool on;
    int note, velocity;
};

/** Renders with the transport running from ppq 0 (or stopped) and MIDI notes at absolute positions. */
Stereo render (ZhiaEngine& e, Stereo x, int block, double bpm = 120.0, bool playing = true, const std::vector<Note>& notes = {},
               double ppqStart = 0.0)
{
    for (std::size_t off = 0; off < x[0].size();)
    {
        const int n = (int) std::min<std::size_t> ((std::size_t) block, x[0].size() - off);
        e.setTransport (playing, bpm, ppqStart + (double) off * bpm / 60.0 / kFs);
        for (const auto& m : notes)
            if (m.at >= off && m.at < off + (std::size_t) n)
                e.addMidiNote ((int) (m.at - off), m.on, m.note, m.velocity);
        float* p[2] = { x[0].data() + off, x[1].data() + off };
        e.process (p, 2, n);
        off += (std::size_t) n;
    }
    return x;
}

/** RMS level (dB) of channel 0 over [a, b). */
double levelDb (const Stereo& y, std::size_t a, std::size_t b)
{
    double e = 0.0;
    for (std::size_t i = a; i < b; ++i)
        e += (double) y[0][i] * (double) y[0][i];
    return 10.0 * std::log10 (e / (double) (b - a) + 1.0e-30);
}
} // namespace

TEST_CASE ("Modulation destinations: existing, continuous, structure-free, unique", "[modulation]")
{
    const auto& ids = modDestinationIds();
    const auto& idx = modDestinationTableIndex();
    REQUIRE (ids.size() == idx.size());
    std::set<std::string> seen;
    for (std::size_t k = 0; k < ids.size(); ++k)
    {
        INFO (ids[k]);
        REQUIRE (idx[k] >= 0);
        REQUIRE (seen.insert (ids[k]).second);
        const auto& p = paramTable()[(std::size_t) idx[k]];
        REQUIRE (p.kind == ParamKind::Float);
        REQUIRE (p.group != "Modulation");
        REQUIRE (p.id.rfind ("xover", 0) != 0);
    }
    // The knob mapping round-trips, skewed or not.
    std::mt19937 rng (3);
    for (int k : idx)
    {
        const auto& p = paramTable()[(std::size_t) k];
        std::uniform_real_distribution<double> d (p.min, p.max);
        for (int t = 0; t < 20; ++t)
        {
            const double v = d (rng);
            REQUIRE (std::abs (fromNormalised (p, toNormalised (p, v)) - v) < 1.0e-6 * (1.0 + std::abs (p.max - p.min)));
        }
    }
}

TEST_CASE ("Modulation: nothing routed leaves the engine bit-identical", "[modulation]")
{
    Values v;
    v.set ("satOn", 1).set ("satDrive", 9).set ("lfoSync", 1).set ("seq3", 0.7f);
    auto a = makeEngine (v, true), b = makeEngine (v, false);
    const auto x = sine (48000, 220.0, 0.3);
    const auto ya = render (*a, x, 256), yb = render (*b, x, 256);
    for (int c = 0; c < 2; ++c)
        REQUIRE (ya[(std::size_t) c] == yb[(std::size_t) c]);
    REQUIRE_FALSE (a->getMeters().modActive);
}

TEST_CASE ("Matrix: a tempo-synchronised LFO follows the host's position", "[modulation]")
{
    // LFO 1 (sine, 1/4 note) to the output gain, +-12 dB (a quarter of the knob's 48 dB travel).
    Values v;
    v.set ("lfoSync", 1).choice ("lfoDivision", "1/4").dest (1, "LFO 1", "outputGain", 0.25f);
    const std::size_t n = 96000;
    const auto x = sine (n, 1000.0, 0.1);
    auto e = makeEngine (v);
    const auto y = render (*e, x, 512, 120.0);
    // 120 bpm, 1/4: 0.5 s per cycle; sine peak a quarter of the way in (+12 dB), trough at three quarters.
    const double peak = levelDb (y, 48000 + 5500, 48000 + 6500), trough = levelDb (y, 48000 + 17500, 48000 + 18500);
    const double mid = levelDb (y, 48000 + 11500, 48000 + 12500);
    WARN ("synchronised LFO: peak " << peak << " dB, middle " << mid << " dB, trough " << trough << " dB");
    REQUIRE (peak - trough > 22.0);
    // Symmetric around the unmodulated level (the gain smoothing only delays the curve).
    (void) mid;
    REQUIRE (std::abs (0.5 * (peak + trough) - levelDb (x, 0, 48000)) < 1.0);
    REQUIRE (e->getMeters().modActive);
    // Starting the transport a quarter of the cycle later shifts the LFO by a quarter.
    auto e2 = makeEngine (v);
    const auto y2 = render (*e2, x, 512, 120.0, true, {}, 0.25);
    const double atPeak = levelDb (y2, 48000 + 500, 48000 + 1500);
    WARN ("started at ppq 0.25: level at the old peak position minus 6000 samples " << atPeak << " dB");
    REQUIRE (atPeak > peak - 1.0);
}

TEST_CASE ("Sequencer: steps on the host tempo, with glide", "[modulation]")
{
    Values v;
    v.set ("seqSteps", 4).choice ("seqDivision", "1/16").set ("seq1", -1).set ("seq2", 0).set ("seq3", 1).set ("seq4", 0);
    v.dest (1, "Sequencer", "outputGain", 0.25f);
    const auto x = sine (48000, 1000.0, 0.1);
    auto e = makeEngine (v);
    const auto y = render (*e, x, 333, 120.0);
    // 1/16 at 120 bpm: 6000 samples per step, four steps per 24000 samples.
    const double ref = levelDb (x, 0, 48000);
    const double s1 = levelDb (y, 24000 + 2000, 24000 + 5000) - ref, s2 = levelDb (y, 24000 + 8000, 24000 + 11000) - ref;
    const double s3 = levelDb (y, 24000 + 14000, 24000 + 17000) - ref, s4 = levelDb (y, 24000 + 20000, 24000 + 23000) - ref;
    WARN ("sequencer steps: " << s1 << ", " << s2 << ", " << s3 << ", " << s4 << " dB");
    REQUIRE (std::abs (s1 + 12.0) < 0.5);
    REQUIRE (std::abs (s2) < 0.5);
    REQUIRE (std::abs (s3 - 12.0) < 0.5);
    REQUIRE (std::abs (s4) < 0.5);
    // With full glide the level moves continuously: the middle of step 2 is already rising.
    v.set ("seqGlide", 1);
    auto g = makeEngine (v);
    const auto yg = render (*g, x, 333, 120.0);
    const double early = levelDb (yg, 24000 + 6500, 24000 + 7500) - ref, late = levelDb (yg, 24000 + 10500, 24000 + 11500) - ref;
    WARN ("glide inside step 2: " << early << " dB then " << late << " dB");
    REQUIRE (late > early + 3.0);
}

TEST_CASE ("MIDI: the gate follows the notes and note-on restarts the LFO", "[modulation][midi]")
{
    Values v;
    v.set ("outputGain", -12).dest (1, "Gate", "outputGain", 0.25f);
    const auto x = sine (72000, 1000.0, 0.1);
    auto e = makeEngine (v);
    const std::vector<Note> notes { { 24000, true, 64, 100 }, { 48000, false, 64, 0 } };
    const auto y = render (*e, x, 256, 120.0, false, notes);
    const double ref = levelDb (x, 0, 72000);
    const double before = levelDb (y, 12000, 23000) - ref, held = levelDb (y, 30000, 47000) - ref, after = levelDb (y, 60000, 71000) - ref;
    WARN ("gate: before " << before << " dB, held " << held << " dB, released " << after << " dB");
    REQUIRE (std::abs (before + 12.0) < 0.5);
    REQUIRE (std::abs (held) < 0.5);
    REQUIRE (std::abs (after + 12.0) < 0.5);

    // Retrigger: LFO 1 (free, 1 Hz) restarts at the note.
    Values r;
    r.set ("lfoRate", 1).set ("modRetrigger", 1).dest (1, "LFO 1", "outputGain", 0.25f);
    auto er = makeEngine (r);
    const auto xr = sine (48000, 1000.0, 0.1);
    Stereo part = xr;
    for (auto& ch : part)
        ch.resize (30000);
    render (*er, part, 500, 120.0, false, { { 29000, true, 60, 90 } });
    const double lfoAfter = er->getMeters().modValue[(int) ModSource::Lfo1];
    WARN ("LFO 1 value 1000 samples after the note-on: " << lfoAfter << " (sin of 1/48 cycle = " << std::sin (kTwoPi / 48.0) << ")");
    REQUIRE (std::abs (lfoAfter - std::sin (kTwoPi * 999.0 / 48000.0)) < 0.02);
    REQUIRE (std::abs (er->getMeters().modValue[(int) ModSource::Velocity] - 90.0f / 127.0f) < 1.0e-6f);
}

TEST_CASE ("Morph: A/B/C snapshots blend in knob space; switches change at the midpoints", "[modulation][morph]")
{
    Values base;
    base.set ("morphOn", 1).set ("ceiling", -24);
    Values a = base, b = base, c = base;
    a.set ("outputGain", -12);
    b.set ("outputGain", 0);
    c.set ("outputGain", 12).set ("ceilingOn", 1);
    const auto x = sine (24000, 1000.0, 0.1);
    const double ref = levelDb (x, 0, 24000);
    auto levelAt = [&] (float m) {
        Values v = base;
        v.set ("morph", m);
        auto e = makeEngine (v);
        e->setSnapshot (0, a.v.data(), (int) a.v.size());
        e->setSnapshot (1, b.v.data(), (int) b.v.size());
        e->setSnapshot (2, c.v.data(), (int) c.v.size());
        const auto y = render (*e, x, 512);
        return levelDb (y, 12000, 24000) - ref;
    };
    const double l0 = levelAt (0.0f), l25 = levelAt (0.25f), l50 = levelAt (0.5f), l70 = levelAt (0.7f), l80 = levelAt (0.8f);
    WARN ("morph 0: " << l0 << " dB, 0.25: " << l25 << " dB, 0.5: " << l50 << " dB, 0.7: " << l70 << " dB, 0.8: " << l80 << " dB");
    REQUIRE (std::abs (l0 + 12.0) < 0.3);
    REQUIRE (std::abs (l25 + 6.0) < 0.3);
    REQUIRE (std::abs (l50) < 0.3);
    REQUIRE (std::abs (l70 - 4.8) < 0.3); // the ceiling (a switch) still follows B
    REQUIRE (l80 < 0.0);                  // past 0.75 the switch follows C: the -24 dB ceiling holds the level
}

TEST_CASE ("Modulation renders the same whatever the host's block size", "[modulation]")
{
    Values v;
    v.set ("satOn", 1).set ("satDrive", 6).set ("lfo2Sync", 1).choice ("lfo2Shape", "Random").set ("seqGlide", 0.5f);
    for (int k = 1; k <= 16; ++k)
        v.set ("seq" + std::to_string (k), (float) std::sin (k * 0.7));
    v.dest (1, "LFO 2", "satDrive", 0.3f).dest (2, "Sequencer", "mix", -0.4f).dest (3, "Gate", "outputGain", 0.1f).dest (4, "LFO 1", "morph", 0.5f);
    v.set ("morphOn", 1).set ("modRetrigger", 1);
    Values snap = v;
    snap.set ("satDrive", 18).set ("satBias", 0.5f);
    const std::vector<Note> notes { { 10007, true, 50, 80 }, { 20011, false, 50, 0 }, { 30001, true, 70, 127 } };
    const auto x = sine (48000, 330.0, 0.3);
    std::vector<Stereo> outs;
    for (int block : { 64, 333, 1024 })
    {
        auto e = makeEngine (v);
        e->setSnapshot (2, snap.v.data(), (int) snap.v.size());
        outs.push_back (render (*e, x, block, 133.0, true, notes));
    }
    for (std::size_t k = 1; k < outs.size(); ++k)
        for (int c = 0; c < 2; ++c)
            REQUIRE (outs[k][(std::size_t) c] == outs[0][(std::size_t) c]);
}
