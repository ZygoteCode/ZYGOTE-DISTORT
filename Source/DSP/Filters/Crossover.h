#pragma once

#include "DSP/Filters/Svf.h"

#include <array>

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

/** Multiband split into 1..8 bands with a cascade tree: band 0 = low of split 0; the high side is
    split again at the next frequency, and so on. Each band k < N-1 then passes through the
    all-passes of every later split k+1..N-2, so that every band carries the same total phase and
    the sum of all bands is one all-pass (magnitude-flat reconstruction). */
class MultibandSplitter
{
public:
    static constexpr int kMaxBands = 8;

    void setup (int numBands, const double* crossoverHz, int order, double sampleRate) noexcept
    {
        bands = std::clamp (numBands, 1, kMaxBands);
        for (int s = 0; s < bands - 1; ++s)
        {
            splits[(std::size_t) s].setup (crossoverHz[s], order, sampleRate);
            for (int k = 0; k < bands - 1; ++k)
                allpass[(std::size_t) k][(std::size_t) s].setup (crossoverHz[s], order, sampleRate);
        }
    }

    void reset() noexcept
    {
        for (auto& s : splits)
            s.reset();
        for (auto& row : allpass)
            for (auto& a : row)
                a.reset();
    }

    [[nodiscard]] int numBands() const noexcept { return bands; }

    /** out[k] receives band k (k < numBands). */
    void process (double x, double* out) noexcept
    {
        if (bands == 1)
        {
            out[0] = x;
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
    std::array<LinkwitzRiley, kMaxBands - 1> splits {};
    std::array<std::array<LinkwitzRileyAllPass, kMaxBands - 1>, kMaxBands - 1> allpass {};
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
