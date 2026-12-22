#include "DSP/Filters/Cabinet.h"

#include "DSP/Core/MathUtils.h"

#include <algorithm>
#include <cmath>

namespace zygote::distort::dsp
{
namespace
{
    struct Section
    {
        FilterType type;
        double hz, q, db;
    };
    struct Recipe
    {
        std::array<Section, 8> s;
        int count;
        double reflectionMs, reflectionGain; // an early reflection (0: none)
    };

    Recipe recipeFor (int model) noexcept
    {
        using F = FilterType;
        switch (model)
        {
            case Cabinet::Open1x12:
                return { { { { F::HighPass, 75.0, 0.8, 0.0 }, { F::Bell, 110.0, 1.2, 4.0 }, { F::Bell, 2200.0, 1.5, 3.0 },
                             { F::Notch, 3400.0, 3.0, 0.0 }, { F::LowPass, 5500.0, 0.7, 0.0 }, { F::LowPass, 5500.0, 0.7, 0.0 } } },
                         6, 0.0, 0.0 };
            case Cabinet::Closed2x12:
                return { { { { F::HighPass, 85.0, 1.0, 0.0 }, { F::Bell, 120.0, 1.6, 5.0 }, { F::Bell, 1600.0, 1.2, 2.0 },
                             { F::Bell, 2800.0, 3.0, -5.0 }, { F::LowPass, 5000.0, 0.6, 0.0 }, { F::LowPass, 5000.0, 0.9, 0.0 } } },
                         6, 0.0, 0.0 };
            case Cabinet::Vintage4x12:
                return { { { { F::HighPass, 90.0, 1.1, 0.0 }, { F::Bell, 100.0, 1.8, 6.0 }, { F::Bell, 1400.0, 2.0, -3.0 },
                             { F::Bell, 2500.0, 1.2, 4.0 }, { F::LowPass, 4200.0, 0.55, 0.0 }, { F::LowPass, 4200.0, 0.75, 0.0 },
                             { F::LowPass, 4200.0, 1.2, 0.0 } } },
                         7, 0.0, 0.0 };
            case Cabinet::Bright1x10:
                return { { { { F::HighPass, 110.0, 0.9, 0.0 }, { F::Bell, 900.0, 1.0, -2.0 }, { F::Bell, 3500.0, 1.4, 4.0 },
                             { F::LowPass, 7000.0, 0.7, 0.0 }, { F::LowPass, 7000.0, 0.7, 0.0 } } },
                         5, 0.0, 0.0 };
            case Cabinet::DarkRoom:
                return { { { { F::HighPass, 70.0, 0.8, 0.0 }, { F::Bell, 250.0, 1.0, 3.0 }, { F::LowPass, 3000.0, 0.6, 0.0 },
                             { F::LowPass, 3000.0, 0.9, 0.0 } } },
                         4, 1.3, 0.3 };
            default:
                return { {}, 0, 0.0, 0.0 };
        }
    }

    /** Magnitude of the response at f (DFT of the taps at one frequency). */
    double magnitudeAt (const double* h, int n, double f, double fs) noexcept
    {
        double re = 0.0, im = 0.0;
        const double w = kTwoPi * f / fs;
        for (int k = 0; k < n; ++k)
        {
            re += h[k] * std::cos (w * k);
            im -= h[k] * std::sin (w * k);
        }
        return std::sqrt (re * re + im * im);
    }
} // namespace

const char* Cabinet::modelName (int m) noexcept
{
    static constexpr const char* names[] = { "Off", "Open 1x12", "Closed 2x12", "Vintage 4x12", "Bright 1x10", "Dark Room", "User IR" };
    return names[std::clamp (m, 0, (int) ModelCount - 1)];
}

int Cabinet::maxTapsFor (double sampleRate) noexcept
{
    return std::min (8192, (int) std::lround (0.0853 * sampleRate));
}

void Cabinet::renderBuiltIn (int m, double sampleRate, double* out, int n) noexcept
{
    std::fill (out, out + n, 0.0);
    const auto r = recipeFor (m);
    if (r.count == 0 || n <= 0)
        return;
    std::array<Svf, 8> f {};
    for (int k = 0; k < r.count; ++k)
        f[(std::size_t) k].setup (r.s[(std::size_t) k].type, std::min (r.s[(std::size_t) k].hz, 0.45 * sampleRate), r.s[(std::size_t) k].q,
                                  r.s[(std::size_t) k].db, sampleRate);
    for (int i = 0; i < n; ++i)
    {
        double v = i == 0 ? 1.0 : 0.0;
        for (int k = 0; k < r.count; ++k)
            v = f[(std::size_t) k].process (v);
        out[i] = v;
    }
    if (r.reflectionMs > 0.0)
    {
        const int d = (int) std::lround (r.reflectionMs * 0.001 * sampleRate);
        for (int i = n - 1; i >= d; --i)
            out[i] += r.reflectionGain * out[i - d];
    }
    // Fade the tail (last quarter) so that truncation adds no click.
    const int fade = n / 4;
    for (int i = 0; i < fade; ++i)
        out[n - fade + i] *= 0.5 + 0.5 * std::cos (kPi * (double) i / (double) fade);
    const double g = magnitudeAt (out, n, 800.0, sampleRate);
    if (g > 1.0e-9)
        for (int i = 0; i < n; ++i)
            out[i] /= g;
}

void Cabinet::prepare (double sampleRate)
{
    fs = sampleRate > 0.0 ? sampleRate : 48000.0;
    maxTaps = maxTapsFor (fs);
    for (auto& c : conv)
        for (auto& p : c)
        {
            p.prepare (maxTaps, 1);
            p.setNumFilters (1);
        }
    scratch.assign ((std::size_t) maxTaps, 0.0);
    user.assign ((std::size_t) maxTaps, 0.0);
    appliedTaps = nullptr; // the buffers may have moved
    appliedCount = 0;
    const int m = model;
    model = -1;
    setModel (m);
    reset();
}

void Cabinet::reset() noexcept
{
    for (auto& c : conv)
        for (auto& p : c)
            p.reset();
    for (auto& c : lines)
        for (auto& l : c)
            l = HeadLine {};
}

void Cabinet::apply (const double* taps, int n) noexcept
{
    appliedTaps = taps;
    appliedCount = n;
    if (zero)
    {
        // Head (first kHead taps) in direct form, tail through the partitions: their block
        // latency (kHead) is exactly the tail's offset, so the sum is the whole response, undelayed.
        const int h = std::clamp (n, 0, kHead);
        head.fill (0.0);
        std::copy (taps, taps + h, head.begin());
        for (auto& c : conv)
            for (auto& p : c)
                p.setFilter (0, taps + h, n - h);
        return;
    }
    for (auto& c : conv)
        for (auto& p : c)
            p.setFilter (0, taps, n);
}

void Cabinet::setZeroLatency (bool on) noexcept
{
    if (on == zero)
        return;
    zero = on;
    if (appliedTaps != nullptr)
        apply (appliedTaps, appliedCount);
}

void Cabinet::setModel (int m) noexcept
{
    m = std::clamp (m, 0, (int) ModelCount - 1);
    if (m == model)
        return;
    model = m;
    if (m == Off || scratch.empty())
        return;
    if (m == User)
    {
        if (userTaps > 0)
            apply (user.data(), userTaps);
        else
        {
            apply (kUnitTap, 1); // no file loaded yet: a pure (block) delay
        }
        return;
    }
    renderBuiltIn (m, fs, scratch.data(), maxTaps);
    apply (scratch.data(), maxTaps);
}

void Cabinet::setUserResponse (const double* taps, int numTaps) noexcept
{
    if (user.empty())
        return;
    userTaps = std::clamp (numTaps, 0, maxTaps);
    std::copy (taps, taps + userTaps, user.begin());
    if (model == User && userTaps > 0)
        apply (user.data(), userTaps);
}

} // namespace zygote::distort::dsp
