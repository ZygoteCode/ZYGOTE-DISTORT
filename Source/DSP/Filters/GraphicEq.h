#pragma once

#include "DSP/Filters/Svf.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace zygote::distort::dsp
{
/** Graphic equaliser on the ISO 1/3-octave centres 20 Hz .. 20 kHz (f_k = 1 kHz * 10^((k - 17)/10)),
    in three layouts sharing the 31 gain controls:
        31 bands: every centre, Q = 4.32 (1/3 octave)
        15 bands: 25 Hz, 40 Hz, ... 16 kHz (every other centre), Q = 2.15 (2/3 octave)
        10 bands: 31.5 Hz, 63 Hz, ... 16 kHz (every third centre), Q = 1.41 (1 octave)
    Constant-Q bells (TPT SVF). Neighbouring bells overlap, so the realised response at a centre
    is not the slider value; with Accurate on, the internal gains are solved (a few Jacobi
    iterations on the exact magnitude responses) so that the response at every active centre
    matches its slider. Bells above 0.45 fs are skipped. Coefficients change only with the
    settings; with every gain at 0 dB the output equals the input exactly. */
class GraphicEq
{
public:
    static constexpr int kBands = 31;

    struct Settings
    {
        bool enabled = false;
        int layout = 2;            // 0 = 10 bands, 1 = 15 bands, 2 = 31 bands
        bool accurate = true;
        std::array<double, kBands> gainDb {};
        bool operator== (const Settings& o) const noexcept
        {
            return enabled == o.enabled && layout == o.layout && accurate == o.accurate && gainDb == o.gainDb;
        }
    };

    static double centreHz (int k) noexcept { return 1000.0 * std::pow (10.0, (double) (k - 17) / 10.0); }
    static bool inLayout (int k, int layout) noexcept
    {
        if (layout == 0)
            return k >= 2 && (k - 2) % 3 == 0;
        if (layout == 1)
            return k % 2 == 1;
        return true;
    }
    static double qFor (int layout) noexcept { return layout == 0 ? 1.41421356 : (layout == 1 ? 2.14503 : 4.31847); }

    void prepare (double sampleRate) noexcept
    {
        fs = sampleRate;
        applied.enabled = ! settings.enabled; // force
        configure (settings);
        reset();
    }

    void reset() noexcept
    {
        for (auto& ch : bells)
            for (auto& b : ch)
                b.reset();
    }

    /** Recomputes the bells when the settings changed (control rate, no allocation). */
    void configure (const Settings& s) noexcept
    {
        settings = s;
        if (s == applied)
            return;
        applied = s;
        count = 0;
        if (! s.enabled)
            return;
        const double q = qFor (s.layout);
        std::array<int, kBands> idx {};
        std::array<double, kBands> target {}, gain {};
        int n = 0;
        for (int k = 0; k < kBands; ++k)
            if (inLayout (k, s.layout) && centreHz (k) < 0.45 * fs)
            {
                idx[(std::size_t) n] = k;
                target[(std::size_t) n] = std::clamp (s.gainDb[(std::size_t) k], -24.0, 24.0);
                gain[(std::size_t) n] = target[(std::size_t) n];
                ++n;
            }
        bool any = false;
        for (int i = 0; i < n; ++i)
            any = any || std::abs (target[(std::size_t) i]) > 1.0e-4;
        if (! any)
            return;
        if (s.accurate)
        {
            // Jacobi iterations: g_i += target_i - (response at centre i of all bells).
            for (int it = 0; it < 12; ++it)
            {
                std::array<double, kBands> realised {};
                for (int i = 0; i < n; ++i)
                    for (int j = 0; j < n; ++j)
                        realised[(std::size_t) i] += bellDb (centreHz (idx[(std::size_t) j]), q, gain[(std::size_t) j], centreHz (idx[(std::size_t) i]));
                double worst = 0.0;
                for (int i = 0; i < n; ++i)
                {
                    const double e = target[(std::size_t) i] - realised[(std::size_t) i];
                    worst = std::max (worst, std::abs (e));
                    gain[(std::size_t) i] = std::clamp (gain[(std::size_t) i] + 0.8 * e, -30.0, 30.0);
                }
                if (worst < 0.01)
                    break;
            }
        }
        for (int i = 0; i < n; ++i)
        {
            if (std::abs (gain[(std::size_t) i]) < 1.0e-4)
                continue;
            for (auto& ch : bells)
                ch[(std::size_t) count].setup (FilterType::Bell, centreHz (idx[(std::size_t) i]), q, gain[(std::size_t) i], fs);
            ++count;
        }
    }

    [[nodiscard]] bool isActive() const noexcept { return count > 0; }

    double process (int channel, double x) noexcept
    {
        auto& ch = bells[(std::size_t) std::clamp (channel, 0, 1)];
        for (int i = 0; i < count; ++i)
            x = ch[(std::size_t) i].process (x);
        return x;
    }

    /** Magnitude (dB) at f of the SVF bell: H(s) = (s^2 + k A^2 s + 1) / (s^2 + k s + 1),
        k = 1/(Q A), A = 10^(dB/40), s = j tan(pi f / fs) / tan(pi f0 / fs). */
    [[nodiscard]] double bellDb (double f0, double q, double gainDb, double f) const noexcept
    {
        const double A = std::pow (10.0, gainDb / 40.0);
        const double k = 1.0 / (q * A);
        const double w = std::tan (3.14159265358979323846 * std::min (f, 0.499 * fs) / fs) / std::tan (3.14159265358979323846 * std::min (f0, 0.499 * fs) / fs);
        const double re = 1.0 - w * w;
        const double num = re * re + (k * A * A * w) * (k * A * A * w);
        const double den = re * re + (k * w) * (k * w);
        return 10.0 * std::log10 (num / den);
    }

    /** Response (dB) of the configured equaliser at f (for displays and tests). */
    [[nodiscard]] double responseDb (double f) const noexcept
    {
        double db = 0.0;
        for (int i = 0; i < count; ++i)
            db += bells[0][(std::size_t) i].magnitudeDb (f, fs);
        return db;
    }

private:
    double fs = 48000.0;
    Settings settings {}, applied {};
    std::array<std::array<Svf, kBands>, 2> bells {};
    int count = 0;
};

} // namespace zygote::distort::dsp
