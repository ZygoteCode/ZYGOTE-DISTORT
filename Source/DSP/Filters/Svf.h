#pragma once

#include "DSP/Core/MathUtils.h"

#include <array>

namespace zygote::distort::dsp
{
/** Response types of the trapezoidal (TPT) state-variable filter. */
enum class FilterType : int
{
    Off = 0,
    LowPass,
    HighPass,
    BandPass,   // constant 0 dB peak
    Notch,
    Bell,
    LowShelf,
    HighShelf,
    AllPass,
    Count
};

/** Topology-preserving-transform state-variable filter (A. Simper, "Linear Trapezoidal Integrated
    State Variable Filter", 2013; V. Zavalishin, "The Art of VA Filter Design").

        g = tan(pi f / fs) (shelves: / sqrt(A) or * sqrt(A)),  k = 1/Q
        a1 = 1 / (1 + g (g + k)),  a2 = g a1,  a3 = g a2
        v3 = v0 - ic2;  v1 = a1 ic1 + a2 v3;  v2 = ic2 + a2 ic1 + a3 v3
        ic1 = 2 v1 - ic1;  ic2 = 2 v2 - ic2
        y = m0 v0 + m1 v1 + m2 v2

    Every response is a choice of (m0, m1, m2). The structure stays stable and click-free when
    coefficients change every sample (no stored coefficient-dependent state), which is why it is
    used for every equaliser, crossover and interstage filter of the plugin. Bell and shelves use
    A = 10^(dB/40); with 0 dB the output equals the input exactly (m1 = m2 = 0, m0 = 1). */
class Svf
{
public:
    void setup (FilterType type, double frequencyHz, double q, double gainDb, double sampleRate) noexcept
    {
        const double f = std::clamp (frequencyHz, 1.0, 0.4999 * sampleRate);
        const double qq = std::max (q, 0.025);
        double A = 1.0, g = std::tan (kPi * f / sampleRate), k = 1.0 / qq;
        m0 = 0.0; m1 = 0.0; m2 = 0.0;
        switch (type)
        {
            case FilterType::Off:       m0 = 1.0; break;
            case FilterType::LowPass:   m2 = 1.0; break;
            case FilterType::HighPass:  m0 = 1.0; m1 = -k; m2 = -1.0; break;
            case FilterType::BandPass:  m1 = k; break;
            case FilterType::Notch:     m0 = 1.0; m1 = -k; break;
            case FilterType::AllPass:   m0 = 1.0; m1 = -2.0 * k; break;
            case FilterType::Bell:
                A = std::pow (10.0, gainDb / 40.0);
                k = 1.0 / (qq * A);
                m0 = 1.0; m1 = k * (A * A - 1.0);
                break;
            case FilterType::LowShelf:
                A = std::pow (10.0, gainDb / 40.0);
                g /= std::sqrt (A);
                m0 = 1.0; m1 = k * (A - 1.0); m2 = A * A - 1.0;
                break;
            case FilterType::HighShelf:
                A = std::pow (10.0, gainDb / 40.0);
                g *= std::sqrt (A);
                m0 = A * A; m1 = k * (1.0 - A) * A; m2 = 1.0 - A * A;
                break;
            case FilterType::Count:     m0 = 1.0; break;
        }
        a1 = 1.0 / (1.0 + g * (g + k));
        a2 = g * a1;
        a3 = g * a2;
        gw = g;
        kw = k;
        const bool wasBypassed = bypassed;
        bypassed = (type == FilterType::Off);
        if (wasBypassed && ! bypassed)
            reset(); // an Off section keeps no state: start the newly active one from rest
    }

    void reset() noexcept { ic1 = ic2 = 0.0; }

    double process (double v0) noexcept
    {
        if (bypassed)
            return v0;
        const double v3 = v0 - ic2;
        const double v1 = a1 * ic1 + a2 * v3;
        const double v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2.0 * v1 - ic1;
        ic2 = 2.0 * v2 - ic2;
        return m0 * v0 + m1 * v1 + m2 * v2;
    }

    struct Outputs
    {
        double lp, bp, hp;
    };

    /** Raw low/band/high outputs (band output has peak gain Q). */
    Outputs processAll (double v0, double k) noexcept
    {
        const double v3 = v0 - ic2;
        const double v1 = a1 * ic1 + a2 * v3;
        const double v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2.0 * v1 - ic1;
        ic2 = 2.0 * v2 - ic2;
        return { v2, v1, v0 - k * v1 - v2 };
    }

    /** Exact magnitude (dB) of the digital response at f: the bilinear image of
        H(s) = (m0 (s^2 + k s + 1) + m1 s + m2) / (s^2 + k s + 1), s = j tan(pi f / fs) / g. */
    [[nodiscard]] double magnitudeDb (double f, double sampleRate) const noexcept
    {
        if (bypassed)
            return 0.0;
        const double w = std::tan (kPi * std::clamp (f, 0.0, 0.4999 * sampleRate) / sampleRate) / gw;
        const double dr = 1.0 - w * w, di = kw * w;
        const double nr = m0 * dr + m2, ni = m0 * di + m1 * w;
        return 10.0 * std::log10 (std::max ((nr * nr + ni * ni) / (dr * dr + di * di), 1.0e-30));
    }

private:
    double a1 = 1.0, a2 = 0.0, a3 = 0.0, m0 = 1.0, m1 = 0.0, m2 = 0.0;
    double gw = 1.0, kw = 1.414;
    double ic1 = 0.0, ic2 = 0.0;
    bool bypassed = true;
};

/** Butterworth low/high-pass of order 2N (N = 1..4) as a cascade of SVF sections with
    Q_i = 1 / (2 cos((2i - 1) pi / (4N))): 12, 24, 36 or 48 dB/octave. */
class ButterworthFilter
{
public:
    static constexpr int kMaxSections = 4;

    void setup (bool highPass, int order, double frequencyHz, double sampleRate) noexcept
    {
        sections = std::clamp (order / 2, 1, kMaxSections);
        for (int i = 0; i < sections; ++i)
        {
            const double q = 1.0 / (2.0 * std::cos ((2.0 * (i + 1) - 1.0) * kPi / (4.0 * sections)));
            svf[(std::size_t) i].setup (highPass ? FilterType::HighPass : FilterType::LowPass, frequencyHz, q, 0.0, sampleRate);
        }
    }

    void reset() noexcept
    {
        for (auto& s : svf)
            s.reset();
    }

    double process (double x) noexcept
    {
        for (int i = 0; i < sections; ++i)
            x = svf[(std::size_t) i].process (x);
        return x;
    }

private:
    std::array<Svf, kMaxSections> svf {};
    int sections = 1;
};

/** Tilt equaliser: complementary low and high shelves (Q = 0.5) at one pivot frequency,
    -t/2 dB below and +t/2 dB above, so that the response pivots without a level change. */
class TiltFilter
{
public:
    void setup (double pivotHz, double tiltDb, double sampleRate) noexcept
    {
        lo.setup (FilterType::LowShelf, pivotHz, 0.5, -0.5 * tiltDb, sampleRate);
        hi.setup (FilterType::HighShelf, pivotHz, 0.5, 0.5 * tiltDb, sampleRate);
    }
    void reset() noexcept
    {
        lo.reset();
        hi.reset();
    }
    double process (double x) noexcept { return hi.process (lo.process (x)); }

private:
    Svf lo, hi;
};

} // namespace zygote::distort::dsp
