#pragma once

#include <algorithm>
#include <cmath>
#include <numbers>

/*  Numeric conventions (docs/DSP_MATHEMATICS.md, section 0)
    - Every recursive state (filters, smoothers, envelopes, shaper memory) is double precision;
      host buffers stay float.
    - Power levels:     L = 10 log10(max(e, 1e-12))   -> floor -120 dB
    - Amplitude levels: L = 20 log10(max(|a|, 1e-6))  -> floor -120 dB                          */

namespace zygote::distort::dsp
{
inline constexpr double kPi        = std::numbers::pi;
inline constexpr double kTwoPi     = 2.0 * std::numbers::pi;
inline constexpr double kLn2       = std::numbers::ln2;
inline constexpr double kMinPower  = 1.0e-12;
inline constexpr double kMinAmp    = 1.0e-6;
inline constexpr double kFloorDb   = -120.0;
inline constexpr double kDbToNeper = 0.11512925464970228420; // ln(10) / 20

[[nodiscard]] inline double powerToDb (double p) noexcept { return 10.0 * std::log10 (std::max (p, kMinPower)); }
[[nodiscard]] inline double amplitudeToDb (double a) noexcept { return 20.0 * std::log10 (std::max (std::abs (a), kMinAmp)); }
[[nodiscard]] inline double dbToAmplitude (double db) noexcept { return std::exp (db * kDbToNeper); }
[[nodiscard]] inline double dbToPower (double db) noexcept { return std::exp (db * 2.0 * kDbToNeper); }

template <typename T>
[[nodiscard]] constexpr T clamp01 (T x) noexcept
{
    return std::clamp (x, T (0), T (1));
}

/** C1-continuous map from [lo, hi] to [0, 1]: 0 below lo, 1 above hi, t^2 (3 - 2t) between. */
[[nodiscard]] inline double smoothstep (double x, double lo, double hi) noexcept
{
    if (! (hi > lo))
        return x >= hi ? 1.0 : 0.0;
    const double t = clamp01 ((x - lo) / (hi - lo));
    return t * t * (3.0 - 2.0 * t);
}

/** Replaces NaN / infinity by zero, so one corrupt host sample cannot poison recursive state. */
[[nodiscard]] inline double sanitise (double x) noexcept { return std::isfinite (x) ? x : 0.0; }

/** log(cosh(x)) without overflow: |x| + log1p(exp(-2|x|)) - log 2. Fast paths that are exact in
    double precision: beyond |x| = 18, u = exp(-2|x|) < 2.4e-16 and log1p(u) = u - u^2/2 + ...
    equals u to far below one ulp of the result; beyond 37 the term is below 1e-32 and vanishes.
    (Hard driving keeps the argument large most of the time.) */
[[nodiscard]] inline double logCosh (double x) noexcept
{
    const double a = std::abs (x);
    if (a > 37.0)
        return a - kLn2;
    const double u = std::exp (-2.0 * a);
    return a + (a > 18.0 ? u : std::log1p (u)) - kLn2;
}

[[nodiscard]] inline double sign (double x) noexcept { return x < 0.0 ? -1.0 : 1.0; }

} // namespace zygote::distort::dsp
