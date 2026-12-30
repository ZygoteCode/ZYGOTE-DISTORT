#include "DSP/Chords/ChordSplitter.h"

#include <algorithm>
#include <cmath>

namespace zygote::distort::dsp
{
namespace
{
    // ---- Notes ------------------------------------------------------------------------------
    constexpr double kLowestHz = 30.0, kHighestF0 = 1600.0;
    constexpr double kSilence = 1.0e-5;          // no analysis below -100 dBFS
    constexpr double kPeakRangeDb = 55.0;        // peaks this far below the strongest are ignored
    constexpr double kAttackRatio = 0.35, kAttackSkirt = 1.5; // see collectPeaks()
    constexpr double kStopShare = 0.25;          // a further note needs this share of the first one's score
    constexpr double kStay = 1.15;               // preference for a note that already sounds
    constexpr double kStill = 0.05;              // slower movement counts as none (share of f0 per second)

    // ---- Streams (costs in shares of the notes' energy) ---------------------------------------
    constexpr double kLeaveCost = 0.10;          // taking a note out of the first stream
    constexpr double kMoveCost = 0.30;           // moving a note that already sounds elsewhere
    constexpr double kSeriesBond = 0.5, kConsonantBond = 0.2; // separating notes that share partials

    // ---- Resonators ---------------------------------------------------------------------------
    constexpr double kBandShare = 0.7, kBandMinHz = 12.0, kBandMaxHz = 60.0; // bandwidth from the distance to the neighbours
    constexpr double kPairMinHz = 2.5;           // closest partials told apart by two resonators
    constexpr double kPairLevelHz = 1.5;         // (level ratio) x (distance) needed for that
    constexpr double kPairMotion = 0.03;         // seconds of a note's movement added to that distance
    constexpr double kLoopGain = 0.6;            // frequency loop, relative to the squared bandwidth
    constexpr double kMotionGain = 1.6;          // bandwidth a moving note asks for
    constexpr double kWander = 0.006, kWanderTime = 0.1, kWanderMax = 0.05;
    constexpr double kLoosePeak = 0.02, kLooseHz = 16.0;
    constexpr double kMovedWorth = 7.0;
    constexpr double kMaskTauS = 0.015, kFadeTauS = 0.008;
    constexpr int kMissingFrames = 4;            // frames without its partial before a resonator lets go

    // ---- Trust --------------------------------------------------------------------------------
    constexpr double kTrustLow = 0.35, kTrustHigh = 0.80;
    constexpr double kPowerTauS = 0.004, kTrustUpS = 0.020, kTrustDownS = 0.002;

    double cents (double ratio) noexcept { return 1200.0 * std::log2 (ratio); }

    /** Conflict of two notes: 0 for unisons, octaves, fifths and fourths (their products fall on
        the harmonic series of a common sub-octave), 1 for every other interval. */
    double intervalConflict (double fa, double fb, bool splitFifths) noexcept
    {
        double c = std::abs (cents (fa / fb));
        c -= 1200.0 * std::floor (c / 1200.0);
        const double octave = std::min (c, 1200.0 - c), fifth = std::min (std::abs (c - 702.0), std::abs (c - 498.0));
        return smoothstep (splitFifths ? octave : std::min (octave, fifth), 30.0, 60.0);
    }
    /** True when one fundamental is a harmonic (up to the 8th) of the other, or the same note. */
    bool sameSeries (double fa, double fb) noexcept
    {
        const double r = std::max (fa, fb) / std::min (fa, fb), m = std::round (r);
        return m <= 8.0 && std::abs (cents (r / m)) < 28.0;
    }
    double partialHz (double f0, double stretch, int h) noexcept { return f0 * h * (1.0 + 0.5 * stretch * h * h); }
} // namespace

void ChordSplitter::prepare (double sampleRate, int lookAheadSamples)
{
    fs = sampleRate > 0.0 ? sampleRate : 48000.0;
    decimation = std::max (1, (int) std::lround (fs / 24000.0));
    fa = fs / (double) decimation;
    binHz = fa / (double) kFrame;
    topHz = std::min (9000.0, 0.41 * fa);
    // Eighth-order Butterworth low-pass in front of the decimation (analysis only).
    const double w = std::tan (kPi * 0.4 * fa / fs);
    for (int k = 0; k < 4; ++k)
    {
        const double q = 1.0 / (2.0 * std::cos (kPi * (2.0 * k + 1.0) / 16.0)), norm = 1.0 / (1.0 + w / q + w * w);
        auto& b = antiAlias[(std::size_t) k];
        b.b0 = w * w * norm;
        b.b1 = 2.0 * b.b0;
        b.b2 = b.b0;
        b.a1 = 2.0 * (w * w - 1.0) * norm;
        b.a2 = (1.0 - w / q + w * w) * norm;
    }
    fftLong.prepare (kFrame);
    fftShort.prepare (kShort);
    auto hann = [] (std::vector<double>& win, int n) {
        win.resize ((std::size_t) n);
        double sum = 0.0;
        for (int i = 0; i < n; ++i)
            sum += win[(std::size_t) i] = 0.5 - 0.5 * std::cos (kTwoPi * (i + 0.5) / n);
        return 2.0 / sum; // amplitude of a sine from its peak magnitude
    };
    normLong = hann (windowLong, kFrame);
    normShort = hann (windowShort, kShort);
    frame.assign (kFrame, 0.0);
    powerLong.assign (kFrame / 2 + 1, 0.0);
    powerShort.assign (kShort / 2 + 1, 0.0);
    spectrum.assign (kFrame / 2 + 1, {});
    scratch.assign (kFrame / 2, {});
    peakBefore.assign (kFrame + 2, -1);
    for (int c = 0; c < kMaxChannels; ++c)
    {
        ring[(std::size_t) c].assign (kFrame, 0.0);
        snapshot[(std::size_t) c].assign (kFrame, 0.0);
        delay[(std::size_t) c].prepare (std::max (studioLookAhead (fs), lookAheadSamples));
    }
    setLookAhead (lookAheadSamples);
    maskCoeff = (1.0 - std::exp (-(double) kTick / (kMaskTauS * fs))) / (double) kTick;
    fadeOut = std::exp (-1.0 / (kFadeTauS * fs));
    kernel = resonatorKernel();
    aPower = std::exp (-1.0 / (kPowerTauS * fs));
    aUp = std::exp (-1.0 / (kTrustUpS * fs));
    aDown = std::exp (-1.0 / (kTrustDownS * fs));
    reset();
}

void ChordSplitter::setLookAhead (int samples) noexcept
{
    lookAhead = std::max (0, samples);
    for (auto& d : delay)
        d.setDelay (lookAhead);
}

void ChordSplitter::reset() noexcept
{
    for (auto& b : antiAlias)
    {
        b.z1.fill (0.0);
        b.z2.fill (0.0);
    }
    for (auto& r : ring)
        std::fill (r.begin(), r.end(), 0.0);
    for (auto& d : delay)
        d.reset();
    decCount = ringPos = sinceFrame = stage = tickCount = 0;
    numPeaks = numNotes = numFound = numTracks = 0;
    nextId = 1;
    lost.fill ({});
    for (auto* rows : { &zr, &zi })
        for (auto& row : *rows)
            row.fill (0.0);
    for (auto* row : { &cosw, &sinw, &gain, &lock })
        row->fill (0.0);
    for (std::size_t k = 0; k < mask.size(); ++k)
    {
        mask[k].fill (0.0);
        maskStep[k].fill (0.0);
    }
    split = masksMove = false;
    sinceDistances = 0;
    distance.fill (1.0e9);
    angle.fill (-1.0);
    errPower = inPower = trustNow = 0.0;
}

//==================================================================================================
// Analysis: one step per tick, so that no single block carries all of it.
void ChordSplitter::startFrame() noexcept
{
    for (int c = 0; c < channels; ++c)
    {
        const auto& r = ring[(std::size_t) c];
        auto& s = snapshot[(std::size_t) c];
        std::copy (r.begin() + ringPos, r.end(), s.begin());
        std::copy (r.begin(), r.begin() + ringPos, s.begin() + (kFrame - ringPos));
    }
    // An attack inside the short window: its newer half holds much more than its older one.
    double older = 0.0, newer = 0.0;
    for (int c = 0; c < channels; ++c)
        for (int i = 0; i < kShort / 2; ++i)
        {
            const double a = snapshot[(std::size_t) c][(std::size_t) (kFrame - kShort + i)], b = snapshot[(std::size_t) c][(std::size_t) (kFrame - kShort / 2 + i)];
            older += a * a;
            newer += b * b;
        }
    attack = older < kAttackRatio * newer;
    stage = 1;
}

void ChordSplitter::runStage() noexcept
{
    auto addSpectrum = [this] (const Fft& fft, int channel, const std::vector<double>& win, double norm, std::vector<double>& power, bool first) {
        const int n = fft.size();
        const double* s = snapshot[(std::size_t) channel].data() + (kFrame - n); // the most recent n samples
        for (int i = 0; i < n; ++i)
            frame[(std::size_t) i] = s[i] * win[(std::size_t) i];
        fft.forwardReal (frame.data(), spectrum.data(), scratch.data());
        for (int k = 0; k <= n / 2; ++k)
            power[(std::size_t) k] = (first ? 0.0 : power[(std::size_t) k]) + norm * norm * std::norm (spectrum[(std::size_t) k]);
    };
    switch (stage)
    {
        case 1:
            addSpectrum (fftLong, 0, windowLong, normLong, powerLong, true);
            break;
        case 2:
            if (channels > 1)
                addSpectrum (fftLong, 1, windowLong, normLong, powerLong, false);
            break;
        case 3:
            for (int c = 0; c < channels; ++c)
                addSpectrum (fftShort, c, windowShort, normShort, powerShort, c == 0);
            break;
        case 4:
            collectPeaks();
            findNotes();
            break;
        default:
            followNotes();
            assignStreams();
            updateTracks();
            stage = 0;
            return;
    }
    ++stage;
}

int ChordSplitter::findPeaks (const std::vector<double>& power, double bin, double floorAmp, double topHz, Peak* out, int maxCount) noexcept
{
    const int last = (int) power.size() - 1;
    const int lo = std::max (2, (int) (kLowestHz / bin)), hi = std::min (last - 2, (int) (topHz / bin));
    const double floorPower = floorAmp * floorAmp;
    int n = 0;
    for (int k = lo; k <= hi; ++k)
    {
        const double v = power[(std::size_t) k];
        if (v < floorPower || v < power[(std::size_t) k - 1] || v <= power[(std::size_t) k + 1])
            continue;
        // Parabola through the logarithms.
        const double a = std::log (power[(std::size_t) k - 1] + 1.0e-30), b = std::log (v), c = std::log (power[(std::size_t) k + 1] + 1.0e-30);
        const double den = a - 2.0 * b + c, d = std::abs (den) > 1.0e-12 ? std::clamp (0.5 * (a - c) / den, -0.5, 0.5) : 0.0;
        Peak p;
        p.hz = ((double) k + d) * bin;
        p.amp = std::exp (0.5 * (b - 0.25 * (a - c) * d));
        if (n < maxCount)
            out[n++] = p;
        else if (auto* weakest = std::min_element (out, out + n, [] (const Peak& x, const Peak& y) { return x.amp < y.amp; }); p.amp > weakest->amp)
            *weakest = p;
    }
    return n;
}

void ChordSplitter::collectPeaks() noexcept
{
    numPeaks = 0;
    double top = 0.0;
    for (double v : powerShort)
        top = std::max (top, v);
    loudest = std::sqrt (top);
    if (loudest > kSilence)
    {
        const double floorAmp = loudest * dbToAmplitude (-kPeakRangeDb), shortBin = fa / (double) kShort;
        std::array<Peak, kMaxPeaks> fine {}, recent {};
        const int numFine = findPeaks (powerLong, binHz, floorAmp, topHz, fine.data(), kMaxPeaks);
        const int numRecent = findPeaks (powerShort, shortBin, floorAmp, topHz, recent.data(), kMaxPeaks);
        auto around = [] (const std::vector<double>& p, double bin, double f) {
            const int k = std::clamp ((int) std::lround (f / bin), 1, (int) p.size() - 2);
            return std::sqrt (std::max ({ p[(std::size_t) k - 1], p[(std::size_t) k], p[(std::size_t) k + 1] }));
        };
        // The long window tells close partials apart; the short one tells what sounds now. A
        // partial the recent half no longer holds is over; a recent one the long window does not
        // show yet is new.
        for (int i = 0; i < numFine; ++i)
        {
            const double now = around (powerShort, shortBin, fine[(std::size_t) i].hz);
            if (now >= 0.3 * fine[(std::size_t) i].amp && now >= floorAmp)
                peaks[(std::size_t) numPeaks++] = fine[(std::size_t) i];
        }
        const int kept = numPeaks;
        for (int i = 0; i < numRecent && numPeaks < kMaxPeaks; ++i)
        {
            const auto& p = recent[(std::size_t) i];
            bool known = false;
            for (int j = 0; j < kept && ! known; ++j)
                known = std::abs (peaks[(std::size_t) j].hz - p.hz) < 1.6 * shortBin;
            if (! known && p.amp > 1.6 * around (powerLong, binHz, p.hz))
                peaks[(std::size_t) numPeaks++] = p;
        }
        std::sort (peaks.begin(), peaks.begin() + numPeaks, [] (const Peak& a, const Peak& b) { return a.hz < b.hz; });
        if (attack)
        {
            // A sound that begins inside the window has side lobes like 1 / (pi d T) around every
            // partial: weaker peaks below that skirt are not partials (they would make up notes).
            int n = 0;
            const auto all = peaks;
            for (int i = 0; i < numPeaks; ++i)
            {
                bool own = true;
                for (int j = 0; j < numPeaks && own; ++j)
                {
                    const double d = std::abs (all[(std::size_t) j].hz - all[(std::size_t) i].hz);
                    own = j == i || all[(std::size_t) i].amp > all[(std::size_t) j].amp * std::min (0.7, kAttackSkirt / (kPi * std::max (d, 1.0) * 0.050));
                }
                if (own)
                    peaks[(std::size_t) n++] = all[(std::size_t) i];
            }
            numPeaks = n;
        }
        loudest = 0.0;
        for (int i = 0; i < numPeaks; ++i)
            loudest = std::max (loudest, peaks[(std::size_t) i].amp);
    }
    int j = 0;
    for (std::size_t cell = 0; cell < peakBefore.size(); ++cell)
    {
        while (j < numPeaks && peaks[(std::size_t) j].hz < 0.5 * binHz * (double) cell)
            ++j;
        peakBefore[cell] = (short) (j - 1);
    }
}

int ChordSplitter::nearestPeak (double f, double tolerance) const noexcept
{
    const int cell = (int) (2.0 * f / binHz);
    if (cell < 0 || cell >= (int) peakBefore.size())
        return -1;
    const int first = peakBefore[(std::size_t) cell];
    int best = -1;
    double d = tolerance;
    for (int j = std::max (0, first); j < numPeaks && j <= first + 3; ++j)
        if (const double miss = std::abs (peaks[(std::size_t) j].hz - f); miss <= d)
        {
            d = miss;
            best = j;
        }
    return best;
}

//==================================================================================================
void ChordSplitter::findNotes() noexcept
{
    numFound = 0;
    for (int i = 0; i < numPeaks; ++i)
        peaks[(std::size_t) i].left = peaks[(std::size_t) i].amp;
    if (numPeaks == 0 || loudest <= 0.0)
        return;
    // Square root of the relative amplitude: weak partials count, noise does not add up.
    std::array<double, kMaxPeaks> squashed;
    auto squash = [&] (int j) { squashed[(std::size_t) j] = std::sqrt (peaks[(std::size_t) j].left / loudest); };
    for (int i = 0; i < numPeaks; ++i)
        squash (i);
    // Peaks at the harmonics 1 .. 14 of every candidate (peak / 1 .. 6), looked up once.
    static constexpr int kProbe = 14;
    std::array<std::array<std::array<short, kProbe + 1>, 7>, kMaxPeaks> probe;
    std::array<bool, kMaxPeaks> probed {};
    static constexpr double gapCost[6] = { 0.0, 0.30, 0.30, 0.22, 0.12, 0.08 }; // a missing harmonic 1 .. 5

    double firstScore = 0.0;
    for (int round = 0; round < 2 * kMaxNotes && numFound < kMaxNotes; ++round)
    {
        // Candidates: the strongest unexplained peaks as the harmonics 1 .. 6 of a note.
        std::array<int, 12> strong {};
        int numStrong = 0;
        for (int i = 0; i < numPeaks; ++i)
        {
            const double a = peaks[(std::size_t) i].left;
            if (a < 0.05 * loudest)
                continue;
            int pos = numStrong;
            while (pos > 0 && peaks[(std::size_t) strong[(std::size_t) pos - 1]].left < a)
                --pos;
            if (pos >= (int) strong.size())
                continue;
            for (int j = std::min (numStrong, (int) strong.size() - 1); j > pos; --j)
                strong[(std::size_t) j] = strong[(std::size_t) j - 1];
            strong[(std::size_t) pos] = i;
            numStrong = std::min (numStrong + 1, (int) strong.size());
        }
        double bestScore = 0.0, f0 = 0.0;
        for (int s = 0; s < numStrong; ++s)
        {
            const auto source = (std::size_t) strong[(std::size_t) s];
            if (! probed[source])
            {
                probed[source] = true;
                for (int first = 1; first <= 6; ++first)
                    for (int h = 1; h <= kProbe; ++h)
                    {
                        const double f = peaks[source].hz / (double) first * h;
                        probe[source][(std::size_t) first][(std::size_t) h] =
                            f > topHz ? (short) -2 : (short) nearestPeak (f, std::max (0.45 * binHz, 0.0055 * f));
                    }
            }
            for (int first = 1; first <= 6; ++first)
            {
                const double candidate = peaks[source].hz / (double) first;
                if (candidate < kLowestHz || candidate > kHighestF0)
                    continue;
                const auto& hit = probe[source][(std::size_t) first];
                double score = 0.0, weight = 1.0, sum = 0.0, gaps = 0.0;
                int hits = 0;
                for (int h = 1; h <= kProbe; ++h, weight *= 0.84)
                {
                    const int j = hit[(std::size_t) h];
                    if (j < -1)
                        break;
                    if (j >= 0 && squashed[(std::size_t) j] > 0.0)
                    {
                        const double v = squashed[(std::size_t) j];
                        score += weight * v;
                        sum += v;
                        ++hits;
                    }
                    else if (h <= 5)
                        gaps += gapCost[h];
                }
                if (hits == 0)
                    continue;
                score -= gaps * std::max (sum / hits, 0.35);
                for (int k = 0; k < numNotes; ++k)
                    if (notes[(std::size_t) k].confirmed && std::abs (candidate - notes[(std::size_t) k].f0) < 0.0204 * notes[(std::size_t) k].f0) // 35 cents
                    {
                        score *= kStay;
                        break;
                    }
                if (score > bestScore)
                {
                    bestScore = score;
                    f0 = candidate;
                }
            }
        }
        if (bestScore <= 0.0 || bestScore < kStopShare * firstScore)
            break;
        if (firstScore == 0.0)
            firstScore = bestScore;

        // Fundamental and stretch: the partials are followed upwards, every one found sharpens
        // the prediction of the next (least squares on f_h / h, a peak's error being about
        // constant in Hz, with a prior that keeps the stretch near zero until they prove it).
        double stretch = 0.0;
        for (int pass = 0; pass < 2; ++pass)
        {
            double sw = 0.0, sx = 0.0, sy = 0.0, sxx = 0.0, sxy = 0.0;
            for (int h = 1; h <= kMaxHarmonics; ++h)
            {
                const double f = partialHz (f0, stretch, h);
                if (f > topHz)
                    break;
                const int j = nearestPeak (f, std::max (0.45 * binHz, (pass == 0 ? 0.0055 : 0.0035) * f));
                if (j < 0 || peaks[(std::size_t) j].left < 0.003 * loudest)
                    continue;
                const double x = (double) (h * h), y = peaks[(std::size_t) j].hz / h, w = std::min (1.0, 10.0 * peaks[(std::size_t) j].left / loudest) * x;
                sw += w;
                sx += w * x;
                sy += w * y;
                sxx += w * x * x;
                sxy += w * x * y;
                const double sigma = 0.75e-4 * f0, pxx = sxx + 1.0 / (sigma * sigma), det = sw * pxx - sx * sx;
                const double slope = std::clamp ((sw * sxy - sx * sy) / det, 0.0, 7.5e-4 * f0);
                f0 = (sy - slope * sx) / sw;
                stretch = 2.0 * slope / f0;
            }
        }

        // What the note explains: its partials up to a smooth envelope; the excess of a partial
        // far above its neighbours is left for another note.
        std::array<int, kMaxHarmonics + 2> at {};
        at.fill (-1);
        int hits = 0;
        for (int h = 1; h <= kMaxHarmonics; ++h)
        {
            const double f = partialHz (f0, stretch, h);
            if (f > topHz)
                break;
            const int j = nearestPeak (f, std::max (0.45 * binHz, 0.0055 * f));
            if (j >= 0 && peaks[(std::size_t) j].left > 0.0)
            {
                at[(std::size_t) h] = j;
                ++hits;
            }
        }
        auto& amps = noteAmp[(std::size_t) numFound];
        auto& where = noteHz[(std::size_t) numFound];
        amps.fill (0.0);
        where.fill (0.0);
        double energy = 0.0;
        for (int h = 1; h <= kMaxHarmonics; ++h)
        {
            const auto hh = (std::size_t) h;
            if (at[hh] < 0)
                continue;
            const double a = peaks[(std::size_t) at[hh]].left;
            double envelope = a;
            if (h >= 2)
            {
                const double below = amps[hh - 1], above = at[hh + 1] >= 0 ? peaks[(std::size_t) at[hh + 1]].left : 0.0;
                envelope = 1.5 * std::max (std::sqrt (below * above), 0.5 * std::max (below, above));
            }
            amps[hh] = std::min (a, envelope);
            where[hh] = peaks[(std::size_t) at[hh]].hz;
            energy += amps[hh] * amps[hh];
        }
        const bool solid = energy > 0.0 && (hits >= 2 || (at[1] >= 0 && peaks[(std::size_t) at[1]].amp >= 0.25 * loudest));
        for (int h = 1; h <= kMaxHarmonics; ++h)
            if (const int j = at[(std::size_t) h]; j >= 0)
            {
                auto& p = peaks[(std::size_t) j];
                p.left -= amps[(std::size_t) h];
                if (! solid || p.left < 0.1 * p.amp)
                    p.left = 0.0;
                squash (j);
            }
        if (! solid)
            continue;
        auto& nt = found[(std::size_t) numFound++];
        nt = Note {};
        nt.f0 = f0;
        nt.stretch = stretch;
        nt.energy = energy;
        nt.harmonics = hits;
    }
}

void ChordSplitter::followNotes() noexcept
{
    // A new note counts from its second frame; one that drops out for a few frames comes back
    // with its identity and its stream.
    const double frameSeconds = (double) (kHop * decimation) / fs;
    std::array<bool, kMaxNotes> used {};
    double total = 1.0e-30;
    for (int i = 0; i < numFound; ++i)
        total += found[(std::size_t) i].energy;
    for (int i = 0; i < numFound; ++i)
    {
        auto& f = found[(std::size_t) i];
        f.energy /= total;
        f.track[0] = f.f0;
        int best = -1;
        double d = 45.0;
        for (int j = 0; j < numNotes; ++j)
            if (const double miss = std::abs (cents (f.f0 / notes[(std::size_t) j].f0)); ! used[(std::size_t) j] && miss < d)
            {
                d = miss;
                best = j;
            }
        if (best >= 0)
        {
            const auto& before = notes[(std::size_t) best];
            used[(std::size_t) best] = true;
            f.seen = before.seen + 1;
            f.stream = before.stream;
            f.id = before.id;
            for (std::size_t k = f.track.size() - 1; k > 0; --k)
                f.track[k] = before.track[k - 1];
            const double oldest = f.seen >= (int) f.track.size() ? f.track.back() : 0.0;
            const double slope = oldest > 0.0 ? std::abs (f.f0 - oldest) / (frameSeconds * (double) (f.track.size() - 1)) : 0.0;
            f.motion = std::max (std::max (0.0, slope - kStill * f.f0), before.motion * std::exp (-frameSeconds / 0.15));
        }
        else
        {
            f.seen = 1;
            f.id = nextId++;
            for (auto& l : lost)
                if (l.missing > 0 && std::abs (cents (f.f0 / l.f0)) < 45.0)
                {
                    f.seen = l.seen + 1;
                    f.stream = l.stream;
                    f.id = l.id;
                    l.missing = 0;
                    break;
                }
        }
        f.confirmed = f.seen >= 2;
    }
    for (auto& l : lost)
        if (l.missing > 0 && ++l.missing > 7)
            l.missing = 0;
    for (int j = 0; j < numNotes; ++j)
        if (! used[(std::size_t) j] && notes[(std::size_t) j].confirmed)
        {
            auto* slot = &lost[0];
            for (auto& l : lost)
                if (slot->missing > 0 && (l.missing == 0 || l.missing > slot->missing))
                    slot = &l;
            *slot = notes[(std::size_t) j];
            slot->missing = 1;
        }
    numNotes = numFound;
    std::copy (found.begin(), found.begin() + numFound, notes.begin());
}

void ChordSplitter::assignStreams() noexcept
{
    std::array<int, kMaxNotes> list {};
    int n = 0;
    for (int i = 0; i < numNotes; ++i)
        if (notes[(std::size_t) i].confirmed)
            list[(std::size_t) n++] = i;
    // In the first moments of an attack the low partials of a note are not visible yet and its
    // upper ones look like notes of their own: nothing is taken apart until it is over.
    if (n == 0 || attack)
        return;

    std::array<std::array<double, kStreams>, kMaxNotes> own {};       // cost of a note in a stream
    std::array<std::array<double, kMaxNotes>, kMaxNotes> together {}, apart {};
    for (int a = 0; a < n; ++a)
    {
        const int i = list[(std::size_t) a];
        const auto& na = notes[(std::size_t) i];
        // Where the note already sounds: the resonators at its partials.
        std::array<double, kStreams> held {};
        double sum = 1.0e-30;
        for (int h = 1; h <= kMaxHarmonics; ++h)
        {
            const double e = noteAmp[(std::size_t) i][(std::size_t) h], f = noteHz[(std::size_t) i][(std::size_t) h];
            if (e <= 0.0)
                continue;
            sum += e * e;
            for (int q = 0; q < numTracks; ++q)
                if (! dying[(std::size_t) q] && std::abs (hz[(std::size_t) q] - f) < std::max (4.0, 0.008 * f))
                {
                    const double w = e * e * std::min (1.0, amp[(std::size_t) q] / e);
                    const double m1 = maskTarget[0][(std::size_t) q], m2 = maskTarget[1][(std::size_t) q];
                    held[0] += w * (1.0 - m1 - m2);
                    held[1] += w * m1;
                    held[2] += w * m2;
                    break;
                }
        }
        const double all = held[0] + held[1] + held[2];
        // Right after an attack a better arrangement is still cheap; later a move would be heard.
        const double settled = std::min (1.0, (double) na.seen * (double) (kHop * decimation) / (0.25 * fs));
        for (std::size_t k = 0; k < kStreams; ++k)
            own[(std::size_t) a][k] = na.energy * (kMoveCost * settled * (all - held[k]) / sum + (k > 0 ? kLeaveCost : 0.0));
        for (int b = 0; b < a; ++b)
        {
            const auto& nb = notes[(std::size_t) list[(std::size_t) b]];
            const double conflict = intervalConflict (na.f0, nb.f0, splitFifths), weaker = std::min (na.energy, nb.energy), stronger = std::max (na.energy, nb.energy);
            together[(std::size_t) a][(std::size_t) b] = conflict * std::sqrt (na.energy * nb.energy) * std::min (1.0, 4.0 * stronger);
            // Notes of one harmonic series share partials: separating them would break both.
            apart[(std::size_t) a][(std::size_t) b] = weaker * (sameSeries (na.f0, nb.f0) ? kSeriesBond : (conflict < 0.01 ? kConsonantBond : 0.0));
        }
    }
    // Every assignment (at most 3^7 = 2187), abandoned as soon as it costs more than the best.
    std::array<int, kMaxNotes> label {}, best {};
    double bestCost = 1.0e300;
    int combinations = 1;
    for (int a = 0; a < n; ++a)
        combinations *= kStreams;
    for (int code = 0; code < combinations; ++code)
    {
        double cost = 0.0;
        for (int a = 0, c = code; a < n && cost < bestCost; ++a, c /= kStreams)
        {
            const auto aa = (std::size_t) a;
            label[aa] = c % kStreams;
            cost += own[aa][(std::size_t) label[aa]];
            for (std::size_t b = 0; b < aa; ++b)
                cost += label[b] == label[aa] ? together[aa][b] : apart[aa][b];
        }
        if (cost < bestCost)
        {
            bestCost = cost;
            best = label;
        }
    }
    for (int a = 0; a < n; ++a)
        notes[(std::size_t) list[(std::size_t) a]].stream = best[(std::size_t) a];
}

//==================================================================================================
double ChordSplitter::wanderOf (std::size_t q) const noexcept
{
    // A steady note stays within a fraction of a semitone of its spectral average; a moving one
    // may leave it by what it covers in about a tenth of a second.
    const int k = ownerNote[q];
    const double moving = k >= 0 ? kWanderTime * notes[(std::size_t) k].motion / notes[(std::size_t) k].f0 : 0.0;
    return std::clamp (moving, kWander, kWanderMax);
}

int ChordSplitter::trackOf (int id, int h) const noexcept
{
    for (int q = 0; q < numTracks; ++q)
        if (trackId[(std::size_t) q] == id && harmonic[(std::size_t) q] == h && ! dying[(std::size_t) q])
            return q;
    return -1;
}

int ChordSplitter::listPartials (std::array<Wanted, kMaxWanted>& want) noexcept
{
    const double frameSeconds = (double) (kHop * decimation) / fs;
    int count = 0;
    std::array<bool, kMaxPeaks> claimed {};
    // 1. The partials of the confirmed notes, at the frequencies of their series.
    for (int k = 0; k < numNotes; ++k)
    {
        const auto& nt = notes[(std::size_t) k];
        if (! nt.confirmed)
            continue;
        double envelope = 0.0;
        for (int h = 1; h <= 64 && count < kMaxWanted; ++h)
        {
            const double f = partialHz (nt.f0, nt.stretch, h);
            if (f > topHz)
                break;
            const double explained = h <= kMaxHarmonics ? noteAmp[(std::size_t) k][(std::size_t) h] : 0.0;
            envelope = explained > 0.0 ? std::max (explained, 0.7 * envelope) : 0.8 * envelope;
            const int peak = nearestPeak (f, std::max (0.75 * binHz, 0.0045 * f));
            const double here = peak >= 0 ? peaks[(std::size_t) peak].amp
                                          : std::sqrt (powerLong[(std::size_t) std::clamp ((int) std::lround (f / binHz), 1, kFrame / 2 - 1)]);
            if (peak >= 0)
                claimed[(std::size_t) peak] = true;
            else
            {
                // No peak of its own: keep it while its resonator holds it, or when the spectrum
                // shows about the level its neighbours suggest (hidden under a stronger partial).
                const int q = trackOf (nt.id, h);
                const bool sounding = q >= 0 && amp[(std::size_t) q] > 0.25 * std::min (here, envelope);
                if (! sounding && ! (here > 0.4 * envelope && envelope > 0.01 * loudest))
                    continue;
            }
            auto& x = want[(std::size_t) count++];
            x = Wanted {};
            x.note = k;
            x.id = nt.id;
            x.harmonic = h;
            x.series = f;
            x.hz = peak >= 0 ? peaks[(std::size_t) peak].hz : f;
            x.amp = std::max (std::min (here, envelope), 1.0e-4 * loudest);
            x.share[(std::size_t) nt.stream] = 1.0;
        }
    }
    std::sort (want.begin(), want.begin() + count, [] (const Wanted& a, const Wanted& b) { return a.series < b.series; });

    // 2. Partials of different notes that nearly coincide. The shared error separates them where
    // the spectrum cannot, if they are far enough apart for the time both have been sounding, for
    // their movement and for their difference in level; otherwise one resonator takes both and
    // the streams share it by level.
    int kept = 0;
    for (int i = 0; i < count; ++i)
    {
        auto x = want[(std::size_t) i];
        if (kept > 0)
        {
            auto& y = want[(std::size_t) kept - 1];
            const double d = x.series - y.series;
            if (d < 25.0)
            {
                const auto &nx = notes[(std::size_t) x.note], &ny = notes[(std::size_t) y.note];
                const double age = frameSeconds * (double) std::min (nx.seen, ny.seen);
                const double moves = std::max (nx.motion * x.harmonic, ny.motion * y.harmonic);
                const double least = kPairMinHz + 8.0 * std::exp (-age / 0.12) + kPairMotion * moves;
                const double ratio = std::min (x.amp, y.amp) / std::max (x.amp, y.amp);
                if (d < least || ratio * d < (nx.stream == ny.stream ? 2.0 : 1.0) * kPairLevelHz)
                {
                    const double sum = x.amp + y.amp;
                    for (std::size_t k = 0; k < kStreams; ++k)
                        x.share[k] = y.share[k] = (y.share[k] * y.amp + x.share[k] * x.amp) / sum;
                    if (x.amp > y.amp)
                        y = x;
                    continue;
                }
                x.fixed = y.fixed = true;
            }
        }
        want[(std::size_t) kept++] = x;
    }
    count = kept;

    // 3. Strong peaks of no note stay in the first stream, but a resonator keeps them out of the
    // others (unless they are only the smear of a partial that moves).
    for (int i = 0; i < numPeaks && count < kMaxWanted; ++i)
    {
        const auto& p = peaks[(std::size_t) i];
        if (claimed[(std::size_t) i] || p.amp < kLoosePeak * loudest)
            continue;
        bool alone = true;
        for (int j = i - 1; j >= 0 && p.hz - peaks[(std::size_t) j].hz <= kLooseHz; --j)
            alone = alone && peaks[(std::size_t) j].amp < p.amp;
        for (int j = i + 1; j < numPeaks && peaks[(std::size_t) j].hz - p.hz <= kLooseHz; ++j)
            alone = alone && peaks[(std::size_t) j].amp < p.amp;
        if (! alone)
            continue;
        auto& x = want[(std::size_t) count++];
        x = Wanted {};
        x.hz = x.series = p.hz;
        x.amp = p.amp;
        x.share[0] = 1.0;
    }
    for (int i = 0; i < count; ++i)
        want[(std::size_t) i].worth = want[(std::size_t) i].amp * (1.0 + kMovedWorth * (1.0 - want[(std::size_t) i].share[0]));
    // The most useful ones first: the partials that leave the first stream weigh more.
    std::sort (want.begin(), want.begin() + count, [] (const Wanted& a, const Wanted& b) { return a.worth > b.worth; });
    return std::min (count, kActiveTracks);
}

void ChordSplitter::updateTracks() noexcept
{
    std::array<Wanted, kMaxWanted> want;
    const int count = listPartials (want);

    // The resonator that already follows a partial keeps it; the others take the nearest free one.
    std::array<bool, kMaxTracks> matched {};
    std::array<int, kMaxWanted> assigned {};
    assigned.fill (-1);
    for (int w = 0; w < count; ++w)
    {
        const auto& x = want[(std::size_t) w];
        if (const int q = x.id >= 0 ? trackOf (x.id, x.harmonic) : -1;
            q >= 0 && ! matched[(std::size_t) q] && std::abs (hz[(std::size_t) q] - x.series) < std::max (8.0, 0.05 * x.series))
        {
            matched[(std::size_t) q] = true;
            assigned[(std::size_t) w] = q;
        }
    }
    for (int w = 0; w < count; ++w)
    {
        if (assigned[(std::size_t) w] >= 0)
            continue;
        const auto& x = want[(std::size_t) w];
        double d = std::max (4.0, 0.01 * x.hz);
        int best = -1;
        for (int q = 0; q < numTracks; ++q)
            if (const double miss = std::abs (hz[(std::size_t) q] - x.hz); ! dying[(std::size_t) q] && ! matched[(std::size_t) q] && miss < d)
            {
                d = miss;
                best = q;
            }
        if (best >= 0)
        {
            matched[(std::size_t) best] = true;
            assigned[(std::size_t) w] = best;
        }
    }
    // With look-ahead the partials of a note end in the audio later than in the analysis.
    const int patience = kMissingFrames + (lookAhead > 0 ? 6 : 0);
    for (int q = 0; q < numTracks; ++q)
    {
        const auto qq = (std::size_t) q;
        if (matched[qq])
        {
            missing[qq] = 0;
            continue;
        }
        ownerNote[qq] = -1;
        if (! dying[qq] && ++missing[qq] >= patience)
            dying[qq] = true;
    }

    // A note whose resonators hold most of its level is locked: its frequencies follow the phase
    // loops; otherwise they restart from the spectrum.
    std::array<double, kMaxNotes> held {}, expected {};
    for (int w = 0; w < count; ++w)
    {
        const auto& x = want[(std::size_t) w];
        if (x.note < 0)
            continue;
        expected[(std::size_t) x.note] += x.amp * x.amp;
        if (const int q = assigned[(std::size_t) w]; q >= 0)
        {
            const double a = std::min (amp[(std::size_t) q], x.amp);
            held[(std::size_t) x.note] += a * a;
        }
    }
    for (int w = 0; w < count; ++w)
    {
        const auto& x = want[(std::size_t) w];
        const bool born = assigned[(std::size_t) w] < 0;
        if (born && numTracks >= kMaxTracks)
            continue;
        const auto q = (std::size_t) (born ? numTracks++ : assigned[(std::size_t) w]);
        if (born)
        {
            for (std::size_t c = 0; c < kMaxChannels; ++c)
                zr[c][q] = zi[c][q] = 0.0;
            hz[q] = x.fixed ? x.series : x.hz;
            amp[q] = lock[q] = gain[q] = cosw[q] = sinw[q] = 0.0;
            angle[q] = -1.0;
            sinceDistances = 0; // the neighbours' bandwidths change at the next tick
            missing[q] = 0;
            dying[q] = false;
        }
        for (std::size_t k = 0; k < mask.size(); ++k)
        {
            maskTarget[k][q] = x.share[k + 1];
            if (born)
            {
                mask[k][q] = x.share[k + 1];
                maskStep[k][q] = 0.0;
            }
        }
        ownerNote[q] = x.note;
        trackId[q] = x.id;
        harmonic[q] = x.harmonic;
        series[q] = x.series;
        targetHz[q] = x.hz;
        level[q] = x.amp;
        fixedHz[q] = x.fixed;
        const bool locked = x.note >= 0 && held[(std::size_t) x.note] > 0.5 * expected[(std::size_t) x.note];
        if (! x.fixed && std::abs (hz[q] - x.hz) > (locked ? std::max (4.0, wanderOf (q) * x.hz) : std::max (3.0, 0.008 * x.hz)))
            hz[q] = x.hz;
    }
}

//==================================================================================================
void ChordSplitter::removeTrack (std::size_t q) noexcept
{
    const auto last = (std::size_t) --numTracks;
    for (std::size_t c = 0; c < kMaxChannels; ++c)
        for (auto* row : { &zr[c], &zi[c] })
        {
            (*row)[q] = (*row)[last];
            (*row)[last] = 0.0; // the kernel works on groups of four: unused places stay silent
        }
    for (auto* row : { &cosw, &sinw, &gain, &lock, &mask[0], &mask[1], &maskStep[0], &maskStep[1] })
    {
        (*row)[q] = (*row)[last];
        (*row)[last] = 0.0;
    }
    for (auto* row : { &hz, &targetHz, &series, &amp, &level, &maskTarget[0], &maskTarget[1], &distance, &angle, &turnRe, &turnIm })
        (*row)[q] = (*row)[last];
    for (auto* row : { &missing, &ownerNote, &harmonic, &trackId })
        (*row)[q] = (*row)[last];
    dying[q] = dying[last];
    fixedHz[q] = fixedHz[last];
}

void ChordSplitter::tick() noexcept
{
    split = false;
    for (int q = 0; q < numTracks;)
    {
        const auto qq = (std::size_t) q;
        double a2 = 0.0;
        for (std::size_t c = 0; c < (std::size_t) channels; ++c)
            a2 += zr[c][qq] * zr[c][qq] + zi[c][qq] * zi[c][qq];
        amp[qq] = std::sqrt (a2);
        if (dying[qq] && a2 < 1.0e-14)
        {
            removeTrack (qq);
            continue;
        }
        split = split || maskTarget[0][qq] + maskTarget[1][qq] + mask[0][qq] + mask[1][qq] > 1.0e-4;
        ++q;
    }

    // Phase loops. The detector of a tick is -sum e Im z / (|z|^2 / 2): the phase by which the
    // partial leads its resonator. Every partial that stands alone corrects its own frequency.
    if (--sinceDistances <= 0)
    {
        sinceDistances = 8;
        for (int q = 0; q < numTracks; ++q)
        {
            double d = 1.0e9;
            for (int r = 0; r < numTracks; ++r)
                if (r != q && ! dying[(std::size_t) r])
                    d = std::min (d, std::abs (hz[(std::size_t) r] - hz[(std::size_t) q]));
            distance[(std::size_t) q] = d;
        }
    }
    Row rate;
    std::array<double, kMaxNotes> bend {}, weight {};
    for (int q = 0; q < numTracks; ++q)
    {
        const auto qq = (std::size_t) q;
        double band = std::max (kBandShare * distance[qq], fixedHz[qq] ? kPairMinHz : kBandMinHz);
        const int k = ownerNote[qq];
        if (k >= 0) // a moving note needs a faster loop: the lag on a glide stays below 0.15 rad
            band = std::max (band, kMotionGain * std::sqrt ((double) harmonic[qq] * kTwoPi * notes[(std::size_t) k].motion / 0.15) / kPi);
        rate[qq] = kPi * std::min (band, kBandMaxHz) / fs; // of the envelope, per sample
        if (! fixedHz[qq] && ! dying[qq] && amp[qq] > 1.0e-7 && gain[qq] > 0.0)
        {
            const double lead = std::clamp (-lock[qq] / (0.5 * (double) kTick * amp[qq] * amp[qq]), -0.5, 0.5);
            const double limit = std::max (4.0, wanderOf (qq) * targetHz[qq]);
            hz[qq] = std::clamp (hz[qq] + kLoopGain * rate[qq] * rate[qq] * (double) kTick * lead * fs / kTwoPi, targetHz[qq] - limit, targetHz[qq] + limit);
            if (k >= 0)
            {
                bend[(std::size_t) k] += amp[qq] * amp[qq] * (hz[qq] / series[qq] - 1.0);
                weight[(std::size_t) k] += amp[qq] * amp[qq];
            }
        }
        lock[qq] = 0.0;
    }
    const bool exact = sinceDistances == 8;
    masksMove = false;
    for (int q = 0; q < numTracks; ++q)
    {
        const auto qq = (std::size_t) q;
        // Partials too close to a neighbour for a loop of their own move with their note.
        if (fixedHz[qq] && ! dying[qq])
        {
            const int k = ownerNote[qq];
            hz[qq] += 0.2 * (series[qq] * (1.0 + (k >= 0 && weight[(std::size_t) k] > 0.0 ? bend[(std::size_t) k] / weight[(std::size_t) k] : 0.0)) - hz[qq]);
        }
        // e^(jw), turned by the change of w (exact sine and cosine now and then, and for jumps).
        const double w = kTwoPi * hz[qq] / fs, dw = w - angle[qq], fade = dying[qq] ? fadeOut : 1.0;
        if (exact || std::abs (dw) > 1.0e-3)
        {
            turnRe[qq] = std::cos (w);
            turnIm[qq] = std::sin (w);
        }
        else if (dw != 0.0)
        {
            const double re = turnRe[qq], im = turnIm[qq], c1 = 1.0 - 0.5 * dw * dw;
            turnRe[qq] = c1 * re - dw * im;
            turnIm[qq] = c1 * im + dw * re;
        }
        angle[qq] = w;
        cosw[qq] = fade * turnRe[qq];
        sinw[qq] = fade * turnIm[qq];
        gain[qq] = dying[qq] ? 0.0 : 2.0 * rate[qq];
        for (std::size_t k = 0; k < mask.size(); ++k)
        {
            if (std::abs (maskTarget[k][qq] - mask[k][qq]) < 1.0e-6)
                mask[k][qq] = maskTarget[k][qq]; // arrived: exactly
            maskStep[k][qq] = maskCoeff * (maskTarget[k][qq] - mask[k][qq]);
            masksMove = masksMove || maskStep[k][qq] != 0.0;
        }
    }
}

void ChordSplitter::process (const double* const* x, int numChannels, int n, double* const (*out)[kMaxChannels], double* trust) noexcept
{
    channels = std::clamp (numChannels, 1, kMaxChannels);
    for (int i = 0; i < n; ++i)
    {
        double low[kMaxChannels] {};
        for (int c = 0; c < channels; ++c)
        {
            const auto cc = (std::size_t) c;
            double v = x[c][i];
            for (auto& b : antiAlias)
            {
                const double y = b.b0 * v + b.z1[cc];
                b.z1[cc] = b.b1 * v - b.a1 * y + b.z2[cc];
                b.z2[cc] = b.b2 * v - b.a2 * y;
                v = y;
            }
            low[c] = v;
        }
        if (++decCount >= decimation)
        {
            decCount = 0;
            for (int c = 0; c < channels; ++c)
                ring[(std::size_t) c][(std::size_t) ringPos] = low[c];
            ringPos = (ringPos + 1) & (kFrame - 1);
            if (++sinceFrame >= kHop)
            {
                sinceFrame = 0;
                startFrame();
            }
        }
        if (--tickCount <= 0)
        {
            tickCount = kTick;
            if (stage > 0)
                runStage();
            tick();
        }

        // The resonators: predict, share the error, correct, sum the streams.
        const int m = (numTracks + 3) & ~3;
        double e2 = 0.0, x2 = 0.0;
        for (int c = 0; c < channels; ++c)
        {
            const auto cc = (std::size_t) c;
            const double in = delay[cc].process (x[c][i]);
            double second = 0.0, third = 0.0;
            const double e = kernel (zr[cc].data(), zi[cc].data(), cosw.data(), sinw.data(), gain.data(), lock.data(), mask[0].data(), mask[1].data(), m, in, second, third);
            e2 += e * e;
            x2 += in * in;
            out[1][c][i] = second;
            out[2][c][i] = third;
            out[0][c][i] = in - second - third;
        }
        if (masksMove)
            for (std::size_t k = 0; k < mask.size(); ++k)
                for (int q = 0; q < numTracks; ++q)
                    mask[k][(std::size_t) q] += maskStep[k][(std::size_t) q];

        errPower = e2 + aPower * (errPower - e2);
        inPower = x2 + aPower * (inPower - x2);
        const double wanted = numTracks > 0 && inPower > 1.0e-14 ? smoothstep (1.0 - errPower / inPower, kTrustLow, kTrustHigh) : 0.0;
        trustNow = wanted + (wanted > trustNow ? aUp : aDown) * (trustNow - wanted);
        trust[i] = trustNow;
    }
}

} // namespace zygote::distort::dsp
