#pragma once

#include <atomic>

#include "DSP/Nonlinear/Shapers.h"

#include <cstring>
#include <limits>

namespace zygote::distort::dsp
{
/** HGE core: one memoryless curve driven around an operating point, decomposed exactly into a
    linear part, an even residual and an odd residual, with antiderivative antialiasing
    (docs/DSP_MATHEMATICS.md 2.3-2.5).

    With drive g, bias b, v = g x and f_b(v) = f(b + v) - f(b):
        f_b(v) = s v + e(v) + o(v),         s = f'(b)
        e(v)   = (f_b(v) + f_b(-v)) / 2               even residual  -> even harmonics only
        o(v)   = (f_b(v) - f_b(-v)) / 2 - s v         odd residual   -> odd harmonics only
    (exact for any input, because the parity of a memoryless map is preserved sample by sample).
    Output:  y = g^-k [ s g x + alpha_e e + alpha_o o ] / s_n
    with alpha_e, alpha_o the even/odd gains (1, 1 = the original curve), k the drive
    compensation (0 = raw gain, 1 = unity small-signal gain) and s_n = max(s, 0.25) (1 for
    rectifiers). The modules pass the bias already scaled by the drive (b = g beta, clamped),
    i.e. applied before the gain, so that the asymmetry, and H2/H1, persist at high drive instead
    of fading as the swing grows (RESEARCH, nonlinear models).

    Antialiasing (ADAA): the curve is averaged over the last sample interval of the linearly
    interpolated arguments w+ = b + v and w- = b - v, (F(w_n) - F(w_n-1)) / (w_n - w_n-1) (Parker et
    al., DAFx-16; Bilbao et al., IEEE SPL 2017), which stays exact when b moves (dynamic bias); the
    residuals e = (avg+ + avg-)/2 - f(b), o = (avg+ - avg-)/2 - s v_mid then go through the mean of
    two consecutive averages: an average over two intervals, centred exactly one sample back. The linear part is delayed by exactly one sample,
    so the whole output has an integer delay of 1 sample whether ADAA is on or off, and the linear
    part keeps a flat magnitude (plain first-order ADAA would low-pass it and delay it by half a
    sample). Ill-conditioned intervals (|v_n - v_n-1| < eps) use the residual at the midpoint.

    Zero delay (Settings::zeroDelay, the engine's Zero Latency mode): the linear part is the
    current sample, so the stage has no delay at all; with ADAA the residual is the plain
    first-order average of the last interval (centred half a sample back; second order: one
    sample back), without it the curve is evaluated at the current sample. A dry/wet mix then
    lines up exactly (the linear parts coincide) and only the generated part keeps that
    fraction of a sample. */
class HarmonicShaper
{
public:
    /** Floor of the slope normalisation: an operating point deep in saturation lowers the
        small-signal gain instead of being normalised back to it (which would amplify the
        saturated output without bound). */
    static constexpr double kMinSlopeNorm = 0.25;

    struct Settings
    {
        ShapeType type = ShapeType::Tanh;
        ShapeParams params {};
        double drive = 1.0;          // g (linear)
        double bias = 0.0;           // b, operating point offset
        double evenGain = 1.0;       // alpha_e
        double oddGain = 1.0;        // alpha_o
        double compensation = 0.5;   // k
        bool antialias = true;
        int adaaOrder = 1;           // 2: second-order ADAA where the curve has a closed-form F2
        bool zeroDelay = false;      // linear part at the current sample (no delay, see above)
        /** Identity of (type, params): the owner gives every rebuilt curve a new number (see
            nextVersion()), so the shaper detects a curve change without comparing parameters. */
        unsigned version = 0;
    };

    static unsigned nextVersion() noexcept
    {
        // Atomic: several plugin instances (host threads) take versions at the same time.
        static std::atomic<unsigned> counter { 0 };
        return counter.fetch_add (1, std::memory_order_relaxed) + 1;
    }

    void reset() noexcept
    {
        xPrev = vPrev = vPrev2 = bPrev = 0.0;
        residual = 0.0;
        wpPrev = wmPrev = 0.0;
        FpPrev = FmPrev = 0.0;
        eAvgPrev = oAvgPrev = 0.0;
        primed = false;
        primed2 = false;
        cacheValid = false;
    }

    /** One sample at the processing (oversampled) rate; output delayed by exactly one sample
        (none with Settings::zeroDelay).

        ADAA runs on the absolute curve arguments w+ = b + v and w- = b - v: the interval average
        of f along each trajectory is (F(w_n) - F(w_n-1)) / (w_n - w_n-1), which stays exact when
        the operating point b moves (dynamic bias), so no antiderivative is ever re-evaluated. The
        residuals refer to the operating point at the middle of the interval:
            e = (avg+ + avg-)/2 - f(b_mid),   o = (avg+ - avg-)/2 - f'(b_mid) v_mid
        (with a static bias, b_mid = b and f(b), f'(b) come from a cache). */
    double process (double x, const Settings& s) noexcept
    {
        const double g = s.drive, b = s.bias;
        const auto& p = s.params;
        if (! cacheValid || s.version != cachedVersion || s.type != cachedType)
        {
            cachedVersion = s.version;
            cachedType = s.type;
            symmetric = isOddSymmetric (s.type, p);
            rectifier = isRectifier (s.type);
            cachedBias = std::numeric_limits<double>::quiet_NaN();
            cacheValid = true;
            primed = false; // the stored antiderivatives belong to another curve
            primed2 = false;
        }
        double fRef, sRef;
        const bool plainNow = s.zeroDelay && ! s.antialias;
        if (b == bPrev || plainNow)
        {
            if (! (b == cachedBias))
            {
                cachedBias = b;
                fb = shapeValue (s.type, b, p);
                slope = shapeSlope (s.type, b, p);
            }
            fRef = fb;
            sRef = slope;
        }
        else
        {
            const double bm = 0.5 * (b + bPrev);
            fRef = shapeValue (s.type, bm, p);
            sRef = shapeSlope (s.type, bm, p);
        }
        const double nrm = rectifier ? 1.0 : std::max (std::abs (sRef), kMinSlopeNorm);
        const double v = g * x;

        double eRes, oRes;
        if (s.antialias && s.adaaOrder >= 2 && hasAntiderivative2 (s.type))
        {
            // Second-order ADAA on both trajectories (output aligned with the previous sample, as
            // the plain path): a triangular kernel two samples wide in the integrated domain.
            const bool sym = symmetric && b == 0.0 && bPrev == 0.0;
            if (! primed2)
            {
                prime2 (adP, bPrev + vPrev, s.type, p);
                prime2 (adM, bPrev - vPrev, s.type, p);
                vPrev2 = vPrev;
                primed2 = true;
            }
            const double wp = b + v, wm = b - v;
            const double fp2 = adaa2 (adP, wp, s.type, p);
            double fm2;
            if (sym)
            {
                // f odd, F2 odd: the minus trajectory mirrors the plus one.
                fm2 = -fp2;
                adM.w2 = -adP.w2;
                adM.w1 = -adP.w1;
                adM.f2 = -adP.f2;
                adM.d1 = adP.d1;
            }
            else
                fm2 = adaa2 (adM, wm, s.type, p);
            // The kernel turns the linear part into (v0 + v1 + v2) / 3: the residuals subtract
            // exactly that, so a linear curve leaves no residual (the output's linear part is
            // added unfiltered below).
            eRes = sym ? -fRef : 0.5 * (fp2 + fm2) - fRef;
            oRes = 0.5 * (fp2 - fm2) - sRef * (v + vPrev + vPrev2) / 3.0;
            primed = false;
        }
        else if (s.antialias)
        {
            primed2 = false;
            const bool sym = symmetric && b == 0.0 && bPrev == 0.0;
            if (! primed)
            {
                wpPrev = bPrev + vPrev;
                wmPrev = bPrev - vPrev;
                FpPrev = shapeAntiderivative (s.type, wpPrev, p);
                FmPrev = sym ? FpPrev : shapeAntiderivative (s.type, wmPrev, p);
                primed = true;
            }
            const double wp = b + v, wm = b - v;
            const double Fp = shapeAntiderivative (s.type, wp, p);
            const double Fm = sym ? Fp : shapeAntiderivative (s.type, wm, p);
            const double dp = wp - wpPrev, dm = wm - wmPrev;
            const double avgP = std::abs (dp) > 1.0e-6 * std::max (1.0, std::abs (wp)) ? (Fp - FpPrev) / dp
                                                                                        : shapeValue (s.type, 0.5 * (wp + wpPrev), p);
            double avgM;
            if (sym)
                avgM = -avgP;
            else
                avgM = std::abs (dm) > 1.0e-6 * std::max (1.0, std::abs (wm)) ? (Fm - FmPrev) / dm
                                                                               : shapeValue (s.type, 0.5 * (wm + wmPrev), p);
            const double eAvg = 0.5 * (avgP + avgM) - fRef;
            const double oAvg = 0.5 * (avgP - avgM) - sRef * 0.5 * (v + vPrev);
            eRes = s.zeroDelay ? eAvg : 0.5 * (eAvg + eAvgPrev);
            oRes = s.zeroDelay ? oAvg : 0.5 * (oAvg + oAvgPrev);
            eAvgPrev = eAvg;
            oAvgPrev = oAvg;
            wpPrev = wp;
            wmPrev = wm;
            FpPrev = Fp;
            FmPrev = Fm;
        }
        else if (plainNow)
        {
            // Zero delay without ADAA: the curve at the current sample.
            primed2 = false;
            const bool sym = symmetric && b == 0.0;
            const double fp = shapeValue (s.type, b + v, p);
            const double fm = sym ? -fp : shapeValue (s.type, b - v, p);
            eRes = sym ? 0.0 : 0.5 * (fp + fm) - fRef;
            oRes = 0.5 * (fp - fm) - sRef * v;
            primed = false;
        }
        else
        {
            primed2 = false;
            const bool sym = symmetric && bPrev == 0.0;
            const double fp = shapeValue (s.type, bPrev + vPrev, p);
            const double fm = sym ? -fp : shapeValue (s.type, bPrev - vPrev, p);
            eRes = sym ? 0.0 : 0.5 * (fp + fm) - fRef;
            oRes = 0.5 * (fp - fm) - sRef * vPrev;
            primed = false;
        }

        if (g != cachedDrive || s.compensation != cachedComp)
        {
            cachedDrive = g;
            cachedComp = s.compensation;
            compGain = std::pow (std::max (g, 1.0e-6), -s.compensation);
        }
        residual = compGain * (s.evenGain * eRes + s.oddGain * oRes) / nrm;
        const double y = compGain * sRef * (s.zeroDelay ? v : vPrev) / nrm + residual;
        xPrev = x;
        vPrev2 = vPrev;
        vPrev = v;
        bPrev = b;
        return y;
    }

    /** Generated part (even + odd residuals, scaled) of the last process() output. */
    [[nodiscard]] double lastResidual() const noexcept { return residual; }

    /** Small-signal gain of the stage at the current settings (used by the linear reference). */
    static double smallSignalGain (const Settings& s) noexcept
    {
        const double slope = shapeSlope (s.type, s.bias, s.params);
        const double norm = isRectifier (s.type) ? 1.0 : std::max (std::abs (slope), kMinSlopeNorm);
        return std::pow (std::max (s.drive, 1.0e-6), 1.0 - s.compensation) * slope / norm;
    }

    static double evenResidual (ShapeType t, double v, double b, double fb, const ShapeParams& p) noexcept
    {
        return 0.5 * (shapeValue (t, b + v, p) + shapeValue (t, b - v, p)) - fb;
    }
    static double oddResidual (ShapeType t, double v, double b, double, double slope, const ShapeParams& p) noexcept
    {
        return 0.5 * (shapeValue (t, b + v, p) - shapeValue (t, b - v, p)) - slope * v;
    }
    static double evenAntiderivative (ShapeType t, double v, double b, double fb, const ShapeParams& p) noexcept
    {
        return 0.5 * (shapeAntiderivative (t, b + v, p) - shapeAntiderivative (t, b - v, p)) - fb * v;
    }
    static double oddAntiderivative (ShapeType t, double v, double b, double slope, const ShapeParams& p) noexcept
    {
        return 0.5 * (shapeAntiderivative (t, b + v, p) + shapeAntiderivative (t, b - v, p)) - 0.5 * slope * v * v;
    }

    /** Odd-symmetric curves (f(-u) = -f(u)): with b = 0 their even residual vanishes and
        F(-u) = F(u), so one evaluation per sample is enough. */
    static bool isOddSymmetric (ShapeType t, const ShapeParams& p) noexcept
    {
        switch (t)
        {
            case ShapeType::Tanh: case ShapeType::Rational: case ShapeType::Arctan: case ShapeType::Cubic:
            case ShapeType::KneeClip: case ShapeType::HardClip: case ShapeType::ExpSoft: case ShapeType::SineFold:
            case ShapeType::TriangleFold: case ShapeType::SineShaper: case ShapeType::Quantizer:
                return true;
            case ShapeType::Chebyshev:
                return p.cheb[2] == 0.0 && p.cheb[4] == 0.0 && p.cheb[6] == 0.0;
            default:
                return false;
        }
    }

private:
    /** Second-order ADAA state of one trajectory: the two previous arguments, F2 of the last one
        and the last divided difference of F2. */
    struct Adaa2
    {
        double w1 = 0.0, w2 = 0.0, f2 = 0.0, d1 = 0.0;
    };
    static void prime2 (Adaa2& st, double w, ShapeType t, const ShapeParams& p) noexcept
    {
        st.w1 = st.w2 = w;
        st.f2 = shapeAntiderivative2 (t, w, p);
        st.d1 = shapeAntiderivative (t, w, p);
    }
    /** y[n-1] = 2 / (w0 - w2) (D(w0, w1) - D(w1, w2)), D = divided difference of F2; the
        ill-conditioned cases fall back as in Bilbao et al. (2017): F at the midpoint when w0 ~ w1,
        the expansion around (w0 + w2) / 2 when w0 ~ w2, f at the kernel's centroid when both are
        close. The
        tolerances keep the rounding of F2 differences below about -140 dB. */
    static double adaa2 (Adaa2& st, double w0, ShapeType t, const ShapeParams& p) noexcept
    {
        const double f20 = shapeAntiderivative2 (t, w0, p);
        const double d01 = w0 - st.w1;
        const double d1 = std::abs (d01) > 1.0e-5 * std::max (1.0, std::abs (w0)) ? (f20 - st.f2) / d01
                                                                                  : shapeAntiderivative (t, 0.5 * (w0 + st.w1), p);
        const double d02 = w0 - st.w2;
        double y;
        if (std::abs (d02) > 1.0e-3 * std::max (1.0, std::abs (w0)))
            y = 2.0 * (d1 - st.d1) / d02;
        else
        {
            const double xbar = 0.5 * (w0 + st.w2), delta = xbar - st.w1;
            if (std::abs (delta) > 1.0e-3 * std::max (1.0, std::abs (xbar)))
                y = (2.0 / delta) * (shapeAntiderivative (t, xbar, p) + (st.f2 - shapeAntiderivative2 (t, xbar, p)) / delta);
            else
                y = shapeValue (t, (2.0 * xbar + st.w1) / 3.0, p); // the kernel's centroid: exact for a line
        }
        st.w2 = st.w1;
        st.w1 = w0;
        st.f2 = f20;
        st.d1 = d1;
        return y;
    }

    Adaa2 adP, adM;
    bool primed2 = false;
    double xPrev = 0.0, vPrev = 0.0, vPrev2 = 0.0, bPrev = 0.0;
    double wpPrev = 0.0, wmPrev = 0.0, FpPrev = 0.0, FmPrev = 0.0, eAvgPrev = 0.0, oAvgPrev = 0.0;
    double residual = 0.0, cachedDrive = -1.0, cachedComp = -1.0, compGain = 1.0;
    double cachedBias = 0.0, fb = 0.0, slope = 1.0;
    ShapeType cachedType = ShapeType::Tanh;
    unsigned cachedVersion = 0;
    bool primed = false, cacheValid = false, symmetric = false, rectifier = false;
};

} // namespace zygote::distort::dsp
