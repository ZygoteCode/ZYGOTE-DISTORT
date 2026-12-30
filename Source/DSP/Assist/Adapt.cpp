#include "DSP/Assist/Adapt.h"

#include <algorithm>
#include <cmath>

namespace zygote::distort::dsp::assist
{
Solution solveLevel (const std::function<double (double)>& f, double lo, double hi, double start, double target, double tolerance, int evaluations,
                     double maxStep)
{
    Solution s;
    maxStep = std::min (maxStep, 0.5 * (hi - lo));
    double below = lo, above = hi, belowErr = 0.0, aboveErr = 0.0; // bracket: error < 0 below, > 0 above
    bool haveBelow = false, haveAbove = false;
    double v = std::clamp (start, lo, hi), lastV = v, lastErr = 0.0, bestErr = 1.0e300;
    for (int k = 0; k < evaluations; ++k)
    {
        const double level = f (v);
        if (! std::isfinite (level))
            break;
        ++s.evaluations;
        const double err = level - target;
        // Of two settings about equally close the one nearer to the start is kept.
        if (const double cost = std::abs (err) + 0.08 * std::abs (v - start); cost < bestErr)
        {
            bestErr = cost;
            s.value = v;
            s.reached = level;
            s.ok = true;
        }
        if (std::abs (err) <= tolerance)
            break;
        if (err < 0.0 && (! haveBelow || v > below))
        {
            below = v;
            belowErr = err;
            haveBelow = true;
        }
        if (err > 0.0 && (! haveAbove || v < above))
        {
            above = v;
            aboveErr = err;
            haveAbove = true;
        }
        double next;
        if (haveBelow && haveAbove && below < above)
        {
            const double t = belowErr / (belowErr - aboveErr);
            next = below + std::clamp (t, 0.1, 0.9) * (above - below);
        }
        else
        {
            // Outside a bracket: the slope seen so far (dB per dB; 1 at first), long steps limited.
            double slope = 1.0;
            if (k > 0 && std::abs (v - lastV) > 1.0e-6)
                slope = std::clamp ((err - lastErr) / (v - lastV), 0.15, 3.0);
            next = v - std::clamp (err / slope, -maxStep, maxStep);
        }
        next = std::clamp (next, lo, hi);
        if (std::abs (next - v) < 0.002 * (hi - lo))
            break;
        lastV = v;
        lastErr = err;
        v = next;
    }
    return s;
}

double guessAdaptDb (double inputLufs) noexcept
{
    return inputLufs > -70.0 ? std::clamp (kCalibrationLufs - inputLufs, -24.0, 24.0) : 0.0;
}

Range loudestStretch (const Excerpt& x, double seconds)
{
    const int n = x.size(), want = std::min (n, (int) std::lround (seconds * x.sampleRate));
    const int hop = std::max (1, (int) (0.05 * x.sampleRate));
    std::vector<double> prefix { 0.0 };
    for (int a = 0; a < n; a += hop)
    {
        double e = 0.0;
        for (int c = 0; c < std::clamp (x.channels, 1, 2); ++c)
            for (int i = a; i < std::min (n, a + hop); ++i)
                e += (double) x.data[(std::size_t) c][(std::size_t) i] * x.data[(std::size_t) c][(std::size_t) i];
        prefix.push_back (prefix.back() + e);
    }
    const int blocks = (int) prefix.size() - 1, span = std::min (blocks, std::max (1, want / hop));
    int best = 0;
    for (int b = 0; b + span <= blocks; ++b)
        if (prefix[(std::size_t) (b + span)] - prefix[(std::size_t) b] > prefix[(std::size_t) (best + span)] - prefix[(std::size_t) best])
            best = b;
    return { best * hop, std::min (want, n - best * hop) };
}

AdaptResult solveAdapt (Probe& probe, const Setting& setting, const Excerpt& x, double targetDb, const std::atomic<bool>* cancel)
{
    AdaptResult r;
    const auto range = loudestStretch (x, 3.0);
    Setting s = setting;
    s.set ("adapt", 0.0f);
    s.set ("adaptTrim", 0.0f);
    // The input as the chain hears it: after the preset's own input gain.
    const float* p[2] = { x.data[0].data() + range.start, x.channels > 1 ? x.data[1].data() + range.start : nullptr };
    const double heard = integratedLufs (p, std::clamp (x.channels, 1, 2), range.length, x.sampleRate) + s.get ("inputGain");
    Measure last;
    std::vector<std::pair<double, Measure>> seen;
    const auto level = [&] (double db) {
        s.set ("adapt", (float) db);
        last = probe.run (s, x, range.start, range.length, false, cancel);
        seen.emplace_back (db, last);
        return last.ok ? last.generatedDb : std::nan ("");
    };
    const auto sol = solveLevel (level, -24.0, 24.0, guessAdaptDb (heard), targetDb, 0.25, 7);
    r.renders = sol.evaluations;
    // Some presets cannot do on this signal what they did on theirs (side processing of a mono
    // track, effects that do not depend on the level): better no change than a wild one.
    if (! sol.ok || std::abs (sol.reached - targetDb) > 12.0 || (cancel != nullptr && cancel->load()))
        return r;
    r.adaptDb = sol.value;
    r.generatedDb = sol.reached;
    for (const auto& [db, m] : seen)
        if (db == sol.value && m.inLufs > -70.0 && m.outLufs > -70.0)
            r.trimDb = std::clamp (m.inLufs + s.get ("inputGain") - m.outLufs, -12.0, 12.0);
    r.ok = true;
    return r;
}

} // namespace zygote::distort::dsp::assist
