#pragma once

#include "DSP/Core/DelayLine.h"
#include "DSP/Filters/PartitionedConvolver.h"
#include "DSP/Filters/Svf.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace zygote::distort::dsp
{
/** Linkwitz-Riley two-way split: LR4 = (2nd-order Butterworth)^2, LR8 = (4th-order Butterworth)^2.
    low + high is an all-pass: for LR4 (s^2 - sqrt2 w s + w^2) / (s^2 + sqrt2 w s + w^2), i.e. one
    second-order all-pass with Q = 1/sqrt2; for LR8 the product of the all-passes of the two
    Butterworth sections (Q = 0.5412 and 1.3066). The matching all-pass is used to keep the
    other bands of a multiband tree phase-aligned (docs/DSP_MATHEMATICS.md 7.1). */
class LinkwitzRiley
{
public:
    void setup (double frequencyHz, int order, double sampleRate) noexcept
    {
        sections = (order >= 8) ? 2 : 1;
        static constexpr double q4[1] = { 0.70710678118654752 };
        static constexpr double q8[2] = { 0.54119610014619698, 1.30656296487637652 };
        for (int i = 0; i < sections; ++i)
        {
            const double q = sections == 1 ? q4[0] : q8[i];
            for (int k = 0; k < 2; ++k)
            {
                lp[(std::size_t) (2 * i + k)].setup (FilterType::LowPass, frequencyHz, q, 0.0, sampleRate);
                hp[(std::size_t) (2 * i + k)].setup (FilterType::HighPass, frequencyHz, q, 0.0, sampleRate);
            }
        }
    }

    void reset() noexcept
    {
        for (auto& f : lp)
            f.reset();
        for (auto& f : hp)
            f.reset();
    }

    void process (double x, double& low, double& high) noexcept
    {
        double l = x, h = x;
        for (int i = 0; i < 2 * sections; ++i)
        {
            l = lp[(std::size_t) i].process (l);
            h = hp[(std::size_t) i].process (h);
        }
        low = l;
        high = h;
    }

private:
    std::array<Svf, 4> lp {}, hp {};
    int sections = 1;
};

/** All-pass matching the phase of low + high of a LinkwitzRiley split at the same frequency. */
class LinkwitzRileyAllPass
{
public:
    void setup (double frequencyHz, int order, double sampleRate) noexcept
    {
        sections = (order >= 8) ? 2 : 1;
        static constexpr double q4[1] = { 0.70710678118654752 };
        static constexpr double q8[2] = { 0.54119610014619698, 1.30656296487637652 };
        for (int i = 0; i < sections; ++i)
            ap[(std::size_t) i].setup (FilterType::AllPass, frequencyHz, sections == 1 ? q4[0] : q8[i], 0.0, sampleRate);
    }
    void reset() noexcept
    {
        for (auto& f : ap)
            f.reset();
    }
    double process (double x) noexcept
    {
        for (int i = 0; i < sections; ++i)
            x = ap[(std::size_t) i].process (x);
        return x;
    }

private:
    std::array<Svf, 2> ap {};
    int sections = 1;
};

/** Crossover families of the multiband split. */
enum class CrossoverType : int
{
    LR4 = 0,      // Linkwitz-Riley 24 dB/oct: low + high = 2nd-order all-pass (Q 0.707)
    LR8,          // Linkwitz-Riley 48 dB/oct: low + high = two 2nd-order all-passes
    BW6,          // Butterworth 6 dB/oct: low + high = 1 exactly (no phase change at all)
    BW18,         // Butterworth 18 dB/oct: low + high = 2nd-order all-pass (Q 1)
    LinearPhase,  // FIR low-passes, bands by subtraction: the sum is a pure delay (about 21 ms)
    LinearPhaseLow, // the same with filters a quarter as long: about 6 ms, transitions about 4x wider
    Count
};

/** First-order TPT low-pass / high-pass pair (hp = x - lp). */
class OnePoleSplit
{
public:
    void setup (double frequencyHz, double sampleRate) noexcept
    {
        const double g = std::tan (3.14159265358979323846 * std::clamp (frequencyHz, 1.0, 0.49 * sampleRate) / sampleRate);
        G = g / (1.0 + g);
    }
    void reset() noexcept { s = 0.0; }
    double lowPass (double x) noexcept
    {
        const double v = (x - s) * G;
        const double lp = v + s;
        s = lp + v;
        return lp;
    }

private:
    double G = 0.5, s = 0.0;
};

/** One two-way split of any IIR family, plus the all-pass that matches its low + high. */
class CrossoverSplit
{
public:
    void setup (double frequencyHz, CrossoverType t, double sampleRate) noexcept
    {
        type = t;
        switch (t)
        {
            case CrossoverType::BW6:
                lp1.setup (frequencyHz, sampleRate);
                break;
            case CrossoverType::BW18:
                lp1.setup (frequencyHz, sampleRate);
                lp2.setup (FilterType::LowPass, frequencyHz, 1.0, 0.0, sampleRate);
                hp2.setup (FilterType::HighPass, frequencyHz, 1.0, 0.0, sampleRate);
                break;
            default:
                lr.setup (frequencyHz, t == CrossoverType::LR8 ? 8 : 4, sampleRate);
                break;
        }
    }
    void reset() noexcept
    {
        lr.reset();
        lp1.reset();
        lp2.reset();
        hp2.reset();
    }
    void process (double x, double& low, double& high) noexcept
    {
        switch (type)
        {
            case CrossoverType::BW6:
                // LP = w/(s+w), HP = s/(s+w): LP + HP = 1.
                low = lp1.lowPass (x);
                high = x - low;
                break;
            case CrossoverType::BW18:
            {
                // LP = 1/((s+1)(s^2+s+1)), HP = s^3/(...): LP + HP = (s^2-s+1)/(s^2+s+1).
                const double l1 = lp1.lowPass (x);
                const double h1 = x - l1; // HP1 = 1 - LP1
                low = lp2.process (l1);
                high = hp2.process (h1);
                break;
            }
            default:
                lr.process (x, low, high);
                break;
        }
    }

private:
    CrossoverType type = CrossoverType::LR4;
    LinkwitzRiley lr;
    OnePoleSplit lp1;
    Svf lp2, hp2;
};

class CrossoverAllPass
{
public:
    void setup (double frequencyHz, CrossoverType t, double sampleRate) noexcept
    {
        type = t;
        if (t == CrossoverType::BW18)
            ap.setup (FilterType::AllPass, frequencyHz, 1.0, 0.0, sampleRate);
        else if (t == CrossoverType::LR4 || t == CrossoverType::LR8)
            lr.setup (frequencyHz, t == CrossoverType::LR8 ? 8 : 4, sampleRate);
    }
    void reset() noexcept
    {
        lr.reset();
        ap.reset();
    }
    double process (double x) noexcept
    {
        switch (type)
        {
            case CrossoverType::BW6: return x;
            case CrossoverType::BW18: return ap.process (x);
            default: return lr.process (x);
        }
    }

private:
    CrossoverType type = CrossoverType::LR4;
    LinkwitzRileyAllPass lr;
    Svf ap;
};

/** Linear-phase split: N-tap Kaiser-windowed low-passes L_k at each crossover (partitioned FFT
    convolution) and bands by subtraction,
        band 0 = L_0 x,   band k = (L_k - L_{k-1}) x,   last band = x delayed - L_{N-2} x,
    so the sum of all bands is the input delayed by latency() whatever the filters. Filters are
    redesigned in place when a frequency changes, one per 32-sample block (no allocation, smooth
    CPU); the sum stays exact meanwhile. */
class LinearPhaseSplitter
{
public:
    static constexpr int kMaxSplits = 7;

    /** Taps of the standard (about 21 ms) and low-latency (about 6 ms) designs at a rate. */
    static int tapsFor (double sampleRate, bool lowLatency) noexcept
    {
        if (lowLatency)
            return sampleRate <= 50000.0 ? 511 : (sampleRate <= 100000.0 ? 1023 : 2047);
        return sampleRate <= 50000.0 ? 1985 : 3969;
    }

    void prepare (double sampleRate)
    {
        fs = sampleRate > 0.0 ? sampleRate : 48000.0;
        // Transition about 110 Hz at 48 kHz (standard), about 400 Hz (low latency).
        longTaps = tapsFor (fs, false);
        shortTaps = tapsFor (fs, true);
        makeWindow (longWindow, longTaps);
        makeWindow (shortWindow, shortTaps);
        taps = longTaps;
        lowLatency = false;
        design.resize ((std::size_t) longTaps);
        conv.prepare (longTaps, kMaxSplits);
        delay.prepare (longLatency() + 1);
        delay.setDelay (latency());
        applied.fill (-1.0);
        target.fill (-1.0);
        reset();
    }

    void reset() noexcept
    {
        conv.reset();
        delay.reset();
    }

    [[nodiscard]] int latency() const noexcept { return (taps - 1) / 2 + PartitionedConvolver::latency(); }

    void setup (int numBands, const double* crossoverHz, bool shortFilters = false) noexcept
    {
        if (shortFilters != lowLatency)
        {
            // Another length: every filter is redesigned and the band delays change together.
            lowLatency = shortFilters;
            taps = lowLatency ? shortTaps : longTaps;
            delay.setDelay (latency());
            applied.fill (-1.0);
        }
        bands = std::clamp (numBands, 1, kMaxSplits + 1);
        conv.setNumFilters (bands - 1);
        for (int k = 0; k < bands - 1; ++k)
            target[(std::size_t) k] = crossoverHz[k];
    }

    void process (double x, double* out) noexcept
    {
        if (conv.atBlockStart())
            designOnePending();
        double y[kMaxSplits] {};
        conv.process (x, y);
        const double xd = delay.process (x);
        if (bands == 1)
        {
            out[0] = xd;
            return;
        }
        out[0] = y[0];
        for (int k = 1; k < bands - 1; ++k)
            out[k] = y[k] - y[k - 1];
        out[bands - 1] = xd - y[bands - 2];
    }

private:
    [[nodiscard]] int longLatency() const noexcept { return (longTaps - 1) / 2 + PartitionedConvolver::latency(); }
    static void makeWindow (std::vector<double>& w, int n)
    {
        w.resize ((std::size_t) n);
        const double beta = 0.1102 * (70.0 - 8.7);
        const double c = 0.5 * (double) (n - 1);
        auto i0 = [] (double x) {
            double sum = 1.0, term = 1.0;
            const double q = 0.25 * x * x;
            for (int k = 1; k < 64; ++k)
            {
                term *= q / ((double) k * (double) k);
                sum += term;
                if (term < 1.0e-17 * sum)
                    break;
            }
            return sum;
        };
        const double i0b = i0 (beta);
        for (int i = 0; i < n; ++i)
        {
            const double r = ((double) i - c) / c;
            w[(std::size_t) i] = i0 (beta * std::sqrt (std::max (0.0, 1.0 - r * r))) / i0b;
        }
    }

    void designOnePending() noexcept
    {
        for (int k = 0; k < bands - 1; ++k)
        {
            if (target[(std::size_t) k] == applied[(std::size_t) k])
                continue;
            const double fc = std::clamp (target[(std::size_t) k], 10.0, 0.45 * fs) / fs;
            const double c = 0.5 * (double) (taps - 1);
            const auto& window = lowLatency ? shortWindow : longWindow;
            double sum = 0.0;
            for (int i = 0; i < taps; ++i)
            {
                const double m = (double) i - c;
                const double x = 2.0 * fc * m;
                const double sinc = m == 0.0 ? 1.0 : std::sin (3.14159265358979323846 * x) / (3.14159265358979323846 * x);
                design[(std::size_t) i] = 2.0 * fc * sinc * window[(std::size_t) i];
                sum += design[(std::size_t) i];
            }
            for (int i = 0; i < taps; ++i)
                design[(std::size_t) i] /= sum; // DC gain exactly 1
            conv.setFilter (k, design.data(), taps);
            applied[(std::size_t) k] = target[(std::size_t) k];
            return; // one per block
        }
    }

    double fs = 48000.0;
    int taps = 1985, longTaps = 1985, shortTaps = 511, bands = 1;
    bool lowLatency = false;
    std::vector<double> longWindow, shortWindow, design;
    PartitionedConvolver conv;
    DelayLine delay;
    std::array<double, kMaxSplits> applied {}, target {};
};

/** Multiband split into 1..8 bands. IIR families: a cascade tree (band 0 = low of split 0; the
    high side is split again at the next frequency, and so on), each band k < N-1 then passing
    the all-passes of every later split so that every band carries the same total phase and the
    sum of all bands is one all-pass (magnitude-flat; for BW6 exactly the input). Linear phase:
    see LinearPhaseSplitter (latency() samples late, the sum is a pure delay). */
class MultibandSplitter
{
public:
    static constexpr int kMaxBands = 8;

    /** Allocates the linear-phase part (the IIR families need nothing). */
    void prepare (double sampleRate) { linear.prepare (sampleRate); }

    void setup (int numBands, const double* crossoverHz, CrossoverType t, double sampleRate) noexcept
    {
        bands = std::clamp (numBands, 1, kMaxBands);
        type = t;
        if (isLinearPhase (t))
        {
            linear.setup (bands, crossoverHz, t == CrossoverType::LinearPhaseLow);
            return;
        }
        for (int s = 0; s < bands - 1; ++s)
        {
            splits[(std::size_t) s].setup (crossoverHz[s], t, sampleRate);
            for (int k = 0; k < bands - 1; ++k)
                allpass[(std::size_t) k][(std::size_t) s].setup (crossoverHz[s], t, sampleRate);
        }
    }

    void reset() noexcept
    {
        for (auto& s : splits)
            s.reset();
        for (auto& row : allpass)
            for (auto& a : row)
                a.reset();
        linear.reset();
    }

    [[nodiscard]] int numBands() const noexcept { return bands; }
    /** Delay of the bands relative to the input (linear phase with more than one band only). */
    [[nodiscard]] int latency() const noexcept { return isLinearPhase (type) && bands > 1 ? linear.latency() : 0; }
    [[nodiscard]] static int latencyFor (int numBands, CrossoverType t, double sampleRate) noexcept
    {
        if (! isLinearPhase (t) || numBands <= 1)
            return 0;
        return (LinearPhaseSplitter::tapsFor (sampleRate, t == CrossoverType::LinearPhaseLow) - 1) / 2 + PartitionedConvolver::latency();
    }
    static constexpr bool isLinearPhase (CrossoverType t) noexcept
    {
        return t == CrossoverType::LinearPhase || t == CrossoverType::LinearPhaseLow;
    }

    /** out[k] receives band k (k < numBands). */
    void process (double x, double* out) noexcept
    {
        if (bands == 1)
        {
            out[0] = x;
            return;
        }
        if (isLinearPhase (type))
        {
            linear.process (x, out);
            return;
        }
        double rest = x;
        for (int s = 0; s < bands - 1; ++s)
        {
            double low, high;
            splits[(std::size_t) s].process (rest, low, high);
            // Band s has passed splits 0..s; align it with the all-passes of splits s+1..N-2.
            for (int t = s + 1; t < bands - 1; ++t)
                low = allpass[(std::size_t) s][(std::size_t) t].process (low);
            out[s] = low;
            rest = high;
        }
        out[bands - 1] = rest;
    }

private:
    std::array<CrossoverSplit, kMaxBands - 1> splits {};
    std::array<std::array<CrossoverAllPass, kMaxBands - 1>, kMaxBands - 1> allpass {};
    LinearPhaseSplitter linear;
    CrossoverType type = CrossoverType::LR4;
    int bands = 1;
};

/** Complementary subtractive split used on generated components (SCM): parts sum back to the
    input exactly (each "rest" is input minus the low part), whatever the filter shapes. */
class SubtractiveSplitter
{
public:
    static constexpr int kRegions = 4;

    void setup (const double* edgesHz, double sampleRate) noexcept
    {
        for (int i = 0; i < kRegions - 1; ++i)
            lp[(std::size_t) i].setup (FilterType::LowPass, edgesHz[i], 0.70710678118654752, 0.0, sampleRate);
    }
    void reset() noexcept
    {
        for (auto& f : lp)
            f.reset();
    }
    void process (double x, double* out) noexcept
    {
        double rest = x;
        for (int i = 0; i < kRegions - 1; ++i)
        {
            const double low = lp[(std::size_t) i].process (rest);
            out[i] = low;
            rest -= low;
        }
        out[kRegions - 1] = rest;
    }

private:
    std::array<Svf, kRegions - 1> lp {};
};

} // namespace zygote::distort::dsp
