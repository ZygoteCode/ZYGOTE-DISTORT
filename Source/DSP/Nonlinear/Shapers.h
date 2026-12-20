#pragma once

#include "DSP/Core/MathUtils.h"

#include <array>

namespace zygote::distort::dsp
{
/** Memoryless transfer curves of the Harmonic Generation Engine (docs/DSP_MATHEMATICS.md 2).
    Every curve has f(0) = 0 and, except the rectifiers, f'(0) = 1, so the small-signal gain is
    set by the drive alone. Every curve has a closed-form antiderivative F (F(0) = 0), which is what
    antiderivative antialiasing needs. */
enum class ShapeType : int
{
    Tanh = 0,        // tanh u                                  odd, smooth
    Rational,        // u / (1 + |u|)                           odd, slow approach (soft)
    Arctan,          // (2/pi) atan(pi u / 2)                   odd
    Cubic,           // u - 4u^3/27, |u| <= 1.5; +-1 beyond     odd, C1
    KneeClip,        // linear to 1 - k, tanh knee of width k   odd, C1, k -> 0 = hard clip
    HardClip,        // clamp(u, -1, 1)                         odd, C0
    ExpSoft,         // sgn(u) (1 - e^-|u|)                     odd
    DiodeAsym,       // 1 - e^-u (u >= 0); -a (1 - e^(u/a))      asymmetric (ceilings 1 and -a)
    AsymSoft,        // u/(1+u) (u >= 0); a tanh(u/a)            asymmetric soft/hard (tube-inspired)
    AsymKnee,        // knee clip, negative side scaled by a     asymmetric (transistor-inspired)
    SineFold,        // (2/pi) sin(pi u / 2)                     folds beyond |u| = 1
    TriangleFold,    // (2/pi) asin(sin(pi u / 2))               reflects at +-1 (foldback)
    SineShaper,      // sin u                                    gentle odd shaping, folds beyond pi/2
    FullRectifier,   // |u|                                      even only (octave)
    HalfRectifier,   // max(u, 0)                                linear + even
    Chebyshev,       // u + sum c_n T_n(u), |u| <= 1 (clamped)    harmonic targeting
    Quantizer,       // step round(u / step), mid-tread staircase   quantization (antialiased by ADAA)
    Count
};

inline constexpr int kNumShapeTypes = (int) ShapeType::Count;

struct ShapeParams
{
    double knee = 0.5;                       // KneeClip / AsymKnee: k in [0.02, 1]
    double asym = 0.5;                       // DiodeAsym / AsymSoft / AsymKnee: negative ceiling a in [0.1, 1]
    std::array<double, 7> cheb {};           // c_2..c_6 in cheb[2..6]
    double step = 1.0 / 128.0;               // Quantizer step (2^(1 - bits))
};

namespace shapes
{
    inline double kneeF (double u, double k) noexcept
    {
        const double a = std::abs (u), t = 1.0 - k;
        return a <= t ? u : sign (u) * (t + k * std::tanh ((a - t) / k));
    }
    inline double kneeF1 (double u, double k) noexcept
    {
        const double a = std::abs (u), t = 1.0 - k;
        return a <= t ? 0.5 * u * u : 0.5 * t * t + t * (a - t) + k * k * logCosh ((a - t) / k);
    }
    inline double kneeD (double u, double k) noexcept
    {
        const double a = std::abs (u), t = 1.0 - k;
        if (a <= t)
            return 1.0;
        const double th = std::tanh ((a - t) / k);
        return 1.0 - th * th;
    }

    /** Chebyshev polynomials T_0..T_7 at x (recurrence T_{n+1} = 2x T_n - T_{n-1}). */
    inline std::array<double, 8> chebyshevT (double x) noexcept
    {
        std::array<double, 8> t {};
        t[0] = 1.0;
        t[1] = x;
        for (int n = 1; n < 7; ++n)
            t[(std::size_t) n + 1] = 2.0 * x * t[(std::size_t) n] - t[(std::size_t) n - 1];
        return t;
    }

    /** Polynomial part p(x) = x + sum c_n T_n(x) and its antiderivative with P(0) = 0, using
        int T_n = (T_{n+1}/(n+1) - T_{n-1}/(n-1)) / 2 for n >= 2. */
    inline double chebP (double x, const ShapeParams& p) noexcept
    {
        const auto t = chebyshevT (x);
        double y = x;
        for (int n = 2; n <= 6; ++n)
            y += p.cheb[(std::size_t) n] * t[(std::size_t) n];
        return y;
    }
    inline double chebP1 (double x, const ShapeParams& p) noexcept
    {
        const auto t = chebyshevT (x);
        const auto t0 = chebyshevT (0.0);
        double y = 0.5 * x * x;
        for (int n = 2; n <= 6; ++n)
        {
            const auto nn = (std::size_t) n;
            const double in  = 0.5 * (t[nn + 1] / (n + 1) - t[nn - 1] / (n - 1));
            const double in0 = 0.5 * (t0[nn + 1] / (n + 1) - t0[nn - 1] / (n - 1));
            y += p.cheb[nn] * (in - in0);
        }
        return y;
    }
    inline double chebDp (double x, const ShapeParams& p) noexcept
    {
        // T_n'(x) = n U_{n-1}(x); U via recurrence U_0 = 1, U_1 = 2x.
        std::array<double, 7> u {};
        u[0] = 1.0;
        u[1] = 2.0 * x;
        for (int n = 1; n < 6; ++n)
            u[(std::size_t) n + 1] = 2.0 * x * u[(std::size_t) n] - u[(std::size_t) n - 1];
        double d = 1.0;
        for (int n = 2; n <= 6; ++n)
            d += p.cheb[(std::size_t) n] * n * u[(std::size_t) n - 1];
        return d;
    }
} // namespace shapes

/** f(u) */
inline double shapeValue (ShapeType type, double u, const ShapeParams& p) noexcept
{
    using namespace shapes;
    switch (type)
    {
        case ShapeType::Tanh:          return std::tanh (u);
        case ShapeType::Rational:      return u / (1.0 + std::abs (u));
        case ShapeType::Arctan:        return (2.0 / kPi) * std::atan (0.5 * kPi * u);
        case ShapeType::Cubic:         return std::abs (u) <= 1.5 ? u - (4.0 / 27.0) * u * u * u : sign (u);
        case ShapeType::KneeClip:      return kneeF (u, p.knee);
        case ShapeType::HardClip:      return std::clamp (u, -1.0, 1.0);
        case ShapeType::ExpSoft:       return sign (u) * (1.0 - std::exp (-std::abs (u)));
        case ShapeType::DiodeAsym:     return u >= 0.0 ? 1.0 - std::exp (-u) : -p.asym * (1.0 - std::exp (u / p.asym));
        case ShapeType::AsymSoft:      return u >= 0.0 ? u / (1.0 + u) : p.asym * std::tanh (u / p.asym);
        case ShapeType::AsymKnee:      return u >= 0.0 ? kneeF (u, p.knee) : p.asym * kneeF (u / p.asym, p.knee);
        case ShapeType::SineFold:      return (2.0 / kPi) * std::sin (0.5 * kPi * u);
        case ShapeType::TriangleFold:  return (2.0 / kPi) * std::asin (std::clamp (std::sin (0.5 * kPi * u), -1.0, 1.0));
        case ShapeType::SineShaper:    return std::sin (u);
        case ShapeType::FullRectifier: return std::abs (u);
        case ShapeType::HalfRectifier: return std::max (u, 0.0);
        case ShapeType::Chebyshev:     return chebP (std::clamp (u, -1.0, 1.0), p);
        case ShapeType::Quantizer:     return p.step * std::round (u / p.step);
        case ShapeType::Count:         break;
    }
    return u;
}

/** F(u) = integral_0^u f, closed form for every curve. */
inline double shapeAntiderivative (ShapeType type, double u, const ShapeParams& p) noexcept
{
    using namespace shapes;
    const double a = std::abs (u);
    switch (type)
    {
        case ShapeType::Tanh:          return logCosh (u);
        case ShapeType::Rational:      return a - std::log1p (a);
        case ShapeType::Arctan:
        {
            const double k = 0.5 * kPi;
            return (2.0 / kPi) * (u * std::atan (k * u) - std::log1p (k * k * u * u) / (2.0 * k));
        }
        case ShapeType::Cubic:         return a <= 1.5 ? 0.5 * u * u - u * u * u * u / 27.0 : 0.9375 + (a - 1.5);
        case ShapeType::KneeClip:      return kneeF1 (u, p.knee);
        case ShapeType::HardClip:      return a <= 1.0 ? 0.5 * u * u : a - 0.5;
        case ShapeType::ExpSoft:       return a + std::exp (-a) - 1.0;
        case ShapeType::DiodeAsym:
            return u >= 0.0 ? u + std::exp (-u) - 1.0 : -p.asym * u + p.asym * p.asym * (std::exp (u / p.asym) - 1.0);
        case ShapeType::AsymSoft:      return u >= 0.0 ? u - std::log1p (u) : p.asym * p.asym * logCosh (u / p.asym);
        case ShapeType::AsymKnee:      return u >= 0.0 ? kneeF1 (u, p.knee) : p.asym * p.asym * kneeF1 (u / p.asym, p.knee);
        case ShapeType::SineFold:      return (4.0 / (kPi * kPi)) * (1.0 - std::cos (0.5 * kPi * u));
        case ShapeType::TriangleFold:
        {
            // Triangle wave of period 4 written in the phase phi = (u + 1) mod 4:
            // G(phi) = (phi - 1)^2/2 - 1/2 on [0, 2], 1/2 - (3 - phi)^2/2 on [2, 4]; F = G + 1/2.
            double phi = std::fmod (u + 1.0, 4.0);
            if (phi < 0.0)
                phi += 4.0;
            const double g = phi <= 2.0 ? 0.5 * (phi - 1.0) * (phi - 1.0) - 0.5 : 0.5 - 0.5 * (3.0 - phi) * (3.0 - phi);
            return g + 0.5;
        }
        case ShapeType::SineShaper:    return 1.0 - std::cos (u);
        case ShapeType::FullRectifier: return 0.5 * u * a;
        case ShapeType::HalfRectifier: return u > 0.0 ? 0.5 * u * u : 0.0;
        case ShapeType::Chebyshev:
        {
            if (u > 1.0)
                return chebP1 (1.0, p) + chebP (1.0, p) * (u - 1.0);
            if (u < -1.0)
                return chebP1 (-1.0, p) + chebP (-1.0, p) * (u + 1.0);
            return chebP1 (u, p);
        }
        case ShapeType::Quantizer:
        {
            // Staircase q(t) = step round(t / step): with k = round(|u| / step),
            // F(u) = step^2 k (k - 1) / 2 + k step (|u| - (k - 1/2) step) for k >= 1, 0 for k = 0 (even).
            const double s = p.step;
            const double k = std::round (a / s);
            if (k < 1.0)
                return 0.0;
            return s * s * k * (k - 1.0) * 0.5 + k * s * (a - (k - 0.5) * s);
        }
        case ShapeType::Count:         break;
    }
    return 0.5 * u * u;
}

/** f'(u) (one-sided where f has a corner). Used for the small-signal slope at the operating point. */
inline double shapeSlope (ShapeType type, double u, const ShapeParams& p) noexcept
{
    using namespace shapes;
    const double a = std::abs (u);
    switch (type)
    {
        case ShapeType::Tanh:          { const double t = std::tanh (u); return 1.0 - t * t; }
        case ShapeType::Rational:      return 1.0 / ((1.0 + a) * (1.0 + a));
        case ShapeType::Arctan:        { const double k = 0.5 * kPi; return 1.0 / (1.0 + k * k * u * u); }
        case ShapeType::Cubic:         return a <= 1.5 ? 1.0 - (4.0 / 9.0) * u * u : 0.0;
        case ShapeType::KneeClip:      return kneeD (u, p.knee);
        case ShapeType::HardClip:      return a <= 1.0 ? 1.0 : 0.0;
        case ShapeType::ExpSoft:       return std::exp (-a);
        case ShapeType::DiodeAsym:     return u >= 0.0 ? std::exp (-u) : std::exp (u / p.asym);
        case ShapeType::AsymSoft:
            if (u >= 0.0)
                return 1.0 / ((1.0 + u) * (1.0 + u));
            else
            {
                const double t = std::tanh (u / p.asym);
                return 1.0 - t * t;
            }
        case ShapeType::AsymKnee:      return u >= 0.0 ? kneeD (u, p.knee) : kneeD (u / p.asym, p.knee);
        case ShapeType::SineFold:      return std::cos (0.5 * kPi * u);
        case ShapeType::TriangleFold:
        {
            double phi = std::fmod (u + 1.0, 4.0);
            if (phi < 0.0)
                phi += 4.0;
            return phi <= 2.0 ? 1.0 : -1.0;
        }
        case ShapeType::SineShaper:    return std::cos (u);
        case ShapeType::FullRectifier: return u > 0.0 ? 1.0 : (u < 0.0 ? -1.0 : 0.0);
        case ShapeType::HalfRectifier: return u > 0.0 ? 1.0 : (u < 0.0 ? 0.0 : 0.5);
        case ShapeType::Chebyshev:     return a <= 1.0 ? chebDp (u, p) : 0.0;
        case ShapeType::Quantizer:     return 1.0; // statistical small-signal gain (quantiser = x + error)
        case ShapeType::Count:         break;
    }
    return 1.0;
}

/** True for curves whose small-signal slope at 0 is not 1 by construction (rectifiers): their
    output is not normalised by the slope. */
inline bool isRectifier (ShapeType t) noexcept
{
    return t == ShapeType::FullRectifier || t == ShapeType::HalfRectifier;
}

const char* shapeName (ShapeType type) noexcept;

} // namespace zygote::distort::dsp
