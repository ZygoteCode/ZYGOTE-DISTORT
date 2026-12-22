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

namespace shapes
{
    /** Dilogarithm Li2(z) for z in [-1, 0]: the Bernoulli series in y = -ln(1 - z) (|y| <= ln 2),
        Li2 = sum B_n y^(n+1) / (n+1)!, exact to about 1e-16 with these terms. */
    inline double li2Negative (double z) noexcept
    {
        const double y = -std::log1p (-z);
        const double y2 = y * y;
        // B_2k / (2k + 1)! for k = 1..10.
        static constexpr double c[10] = { 1.0 / 36.0,
                                          -1.0 / 3600.0,
                                          1.0 / 211680.0,
                                          -1.0 / 10886400.0,
                                          1.0 / 526901760.0,
                                          -691.0 / 16999766784000.0,
                                          1.0 / 1120863744000.0,
                                          -3617.0 / 181400588328960000.0,
                                          43867.0 / 97072790126247936000.0,
                                          -174611.0 / 16860010916664115200000.0 };
        double sum = 0.0, pw = y * y2;
        for (int k = 0; k < 10; ++k)
        {
            sum += c[k] * pw;
            pw *= y2;
        }
        return y - 0.25 * y2 + sum;
    }

    /** L2(x) = integral_0^x log cosh (odd): x^2/2 - x ln 2 + (Li2(-e^(-2x)) + pi^2/12) / 2, x >= 0. */
    inline double logCosh2 (double x) noexcept
    {
        const double a = std::abs (x);
        const double li = a > 20.0 ? -std::exp (-2.0 * a) : li2Negative (-std::exp (-2.0 * a));
        return sign (x) * (0.5 * a * a - a * kLn2 + 0.5 * (li + kPi * kPi / 12.0));
    }

    inline double kneeF2 (double u, double k) noexcept
    {
        const double a = std::abs (u), t = 1.0 - k;
        if (a <= t)
            return u * u * u / 6.0;
        const double d = a - t;
        return sign (u) * (t * t * t / 6.0 + 0.5 * t * t * d + 0.5 * t * d * d + k * k * k * logCosh2 (d / k));
    }

    /** Second antiderivative of the Chebyshev polynomial part, P2(0) = 0 (needs T_0..T_8). */
    inline double chebP2 (double x, const ShapeParams& p) noexcept
    {
        auto tOf = [] (double v) {
            std::array<double, 9> t {};
            t[0] = 1.0;
            t[1] = v;
            for (int n = 1; n < 8; ++n)
                t[(std::size_t) n + 1] = 2.0 * v * t[(std::size_t) n] - t[(std::size_t) n - 1];
            return t;
        };
        const auto t = tOf (x), t0 = tOf (0.0);
        // J_m = integral of T_m: J_0 = x, J_1 = x^2/2, J_m = (T_(m+1)/(m+1) - T_(m-1)/(m-1)) / 2.
        auto J = [] (const std::array<double, 9>& tt, double v, int m) {
            if (m == 0)
                return v;
            if (m == 1)
                return 0.5 * v * v;
            return 0.5 * (tt[(std::size_t) m + 1] / (m + 1) - tt[(std::size_t) m - 1] / (m - 1));
        };
        double y = x * x * x / 6.0;
        for (int n = 2; n <= 6; ++n)
        {
            const auto nn = (std::size_t) n;
            const double in0 = 0.5 * (t0[nn + 1] / (n + 1) - t0[nn - 1] / (n - 1)); // I_n(0)
            const double intI = 0.5 * ((J (t, x, n + 1) - J (t0, 0.0, n + 1)) / (n + 1) - (J (t, x, n - 1) - J (t0, 0.0, n - 1)) / (n - 1));
            y += p.cheb[nn] * (intI - in0 * x);
        }
        return y;
    }
} // namespace shapes

/** Curves with a closed-form second antiderivative (second-order ADAA). */
inline bool hasAntiderivative2 (ShapeType t) noexcept
{
    return t != ShapeType::Quantizer && t != ShapeType::Count;
}

/** F2(u) = integral_0^u F, F2(0) = 0, for second-order antiderivative antialiasing. */
inline double shapeAntiderivative2 (ShapeType type, double u, const ShapeParams& p) noexcept
{
    using namespace shapes;
    const double a = std::abs (u), sg = sign (u);
    switch (type)
    {
        case ShapeType::Tanh:          return logCosh2 (u);
        case ShapeType::Rational:      return sg * (0.5 * a * a + a - (1.0 + a) * std::log1p (a));
        case ShapeType::Arctan:
        {
            const double k = 0.5 * kPi, ku = k * u;
            return (2.0 / kPi) * (std::atan (ku) * (ku * ku - 1.0) / (2.0 * k * k) + (u / (2.0 * k)) * (1.0 - std::log1p (ku * ku)));
        }
        case ShapeType::Cubic:
            if (a <= 1.5)
                return u * u * u / 6.0 - u * u * u * u * u / 135.0;
            return sg * (0.50625 + 0.9375 * (a - 1.5) + 0.5 * (a - 1.5) * (a - 1.5));
        case ShapeType::KneeClip:      return kneeF2 (u, p.knee);
        case ShapeType::HardClip:      return a <= 1.0 ? u * u * u / 6.0 : sg * (1.0 / 6.0 + 0.5 * (a * a - 1.0) - 0.5 * (a - 1.0));
        case ShapeType::ExpSoft:       return sg * (0.5 * a * a - std::exp (-a) - a + 1.0);
        case ShapeType::DiodeAsym:
        {
            const double A = p.asym;
            return u >= 0.0 ? 0.5 * u * u - std::exp (-u) - u + 1.0 : -0.5 * A * u * u + A * A * A * (std::exp (u / A) - 1.0) - A * A * u;
        }
        case ShapeType::AsymSoft:
            return u >= 0.0 ? 0.5 * u * u + u - (1.0 + u) * std::log1p (u) : p.asym * p.asym * p.asym * logCosh2 (u / p.asym);
        case ShapeType::AsymKnee:
            return u >= 0.0 ? kneeF2 (u, p.knee) : p.asym * p.asym * p.asym * kneeF2 (u / p.asym, p.knee);
        case ShapeType::SineFold:      return (4.0 / (kPi * kPi)) * (u - (2.0 / kPi) * std::sin (0.5 * kPi * u));
        case ShapeType::TriangleFold:
        {
            // F = 1/2 + G(phi), G of zero mean: integral_(-1)^u F = (u + 1)/2 + P(phi), P periodic.
            double phi = std::fmod (u + 1.0, 4.0);
            if (phi < 0.0)
                phi += 4.0;
            const double P = phi <= 2.0 ? ((phi - 1.0) * (phi - 1.0) * (phi - 1.0) + 1.0) / 6.0 - 0.5 * phi
                                        : -2.0 / 3.0 + 0.5 * (phi - 2.0) + ((3.0 - phi) * (3.0 - phi) * (3.0 - phi) - 1.0) / 6.0;
            return 0.5 * u + P + 1.0 / 3.0;
        }
        case ShapeType::SineShaper:    return u - std::sin (u);
        case ShapeType::FullRectifier: return a * a * a / 6.0;
        case ShapeType::HalfRectifier: return u > 0.0 ? u * u * u / 6.0 : 0.0;
        case ShapeType::Chebyshev:
        {
            if (u > 1.0)
                return chebP2 (1.0, p) + chebP1 (1.0, p) * (u - 1.0) + 0.5 * chebP (1.0, p) * (u - 1.0) * (u - 1.0);
            if (u < -1.0)
                return chebP2 (-1.0, p) + chebP1 (-1.0, p) * (u + 1.0) + 0.5 * chebP (-1.0, p) * (u + 1.0) * (u + 1.0);
            return chebP2 (u, p);
        }
        case ShapeType::Quantizer:
        case ShapeType::Count:         break;
    }
    return u * u * u / 6.0;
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
