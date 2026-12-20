#pragma once

#include "DSP/Nonlinear/Shapers.h"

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

    Antialiasing (ADAA): with antiderivatives
        E(v) = (F(b+v) - F(b-v)) / 2 - f(b) v,     O(v) = (F(b+v) + F(b-v)) / 2 - s v^2 / 2
    the residuals are replaced by their averages over the last sample interval of the linearly
    interpolated input, (E(v_n) - E(v_n-1)) / (v_n - v_n-1) (Parker et al., DAFx-16; Bilbao et al.,
    IEEE SPL 2017), and then by the mean of two consecutive averages: an average over two
    intervals, centred exactly one sample back. The linear part is delayed by exactly one sample,
    so the whole output has an integer delay of 1 sample whether ADAA is on or off, and the linear
    part keeps a flat magnitude (plain first-order ADAA would low-pass it and delay it by half a
    sample). Ill-conditioned intervals (|v_n - v_n-1| < eps) use the residual at the midpoint. */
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
    };

    void reset() noexcept
    {
        xPrev = vPrev = 0.0;
        residual = 0.0;
        ePrev = oPrev = 0.0;
        eAvgPrev = oAvgPrev = 0.0;
        biasPrev = 0.0;
        primed = false;
    }

    /** One sample at the processing (oversampled) rate; output delayed by exactly one sample. */
    double process (double x, const Settings& s) noexcept
    {
        const double g = s.drive, b = s.bias;
        const auto& p = s.params;
        const double fb = shapeValue (s.type, b, p);
        const double slope = shapeSlope (s.type, b, p);
        const double norm = isRectifier (s.type) ? 1.0 : std::max (std::abs (slope), kMinSlopeNorm);
        const double v = g * x;

        double eRes, oRes;
        if (s.antialias)
        {
            if (! primed || b != biasPrev)
            {
                // Antiderivatives of the previous point must use the current operating point.
                ePrev = evenAntiderivative (s.type, vPrev, b, fb, p);
                oPrev = oddAntiderivative (s.type, vPrev, b, slope, p);
                biasPrev = b;
                primed = true;
            }
            const double eNow = evenAntiderivative (s.type, v, b, fb, p);
            const double oNow = oddAntiderivative (s.type, v, b, slope, p);
            const double dv = v - vPrev;
            double eAvg, oAvg;
            if (std::abs (dv) > 1.0e-6 * std::max (1.0, std::abs (v)))
            {
                eAvg = (eNow - ePrev) / dv;
                oAvg = (oNow - oPrev) / dv;
            }
            else
            {
                const double vm = 0.5 * (v + vPrev);
                eAvg = evenResidual (s.type, vm, b, fb, p);
                oAvg = oddResidual (s.type, vm, b, fb, slope, p);
            }
            eRes = 0.5 * (eAvg + eAvgPrev);
            oRes = 0.5 * (oAvg + oAvgPrev);
            eAvgPrev = eAvg;
            oAvgPrev = oAvg;
            ePrev = eNow;
            oPrev = oNow;
        }
        else
        {
            eRes = evenResidual (s.type, vPrev, b, fb, p);
            oRes = oddResidual (s.type, vPrev, b, fb, slope, p);
            primed = false;
        }

        if (g != cachedDrive || s.compensation != cachedComp)
        {
            cachedDrive = g;
            cachedComp = s.compensation;
            compGain = std::pow (std::max (g, 1.0e-6), -s.compensation);
        }
        residual = compGain * (s.evenGain * eRes + s.oddGain * oRes) / norm;
        const double y = compGain * slope * g * xPrev / norm + residual;
        xPrev = x;
        vPrev = v;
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

private:
    double xPrev = 0.0, vPrev = 0.0;
    double ePrev = 0.0, oPrev = 0.0, eAvgPrev = 0.0, oAvgPrev = 0.0, biasPrev = 0.0;
    double residual = 0.0, cachedDrive = -1.0, cachedComp = -1.0, compGain = 1.0;
    bool primed = false;
};

} // namespace zygote::distort::dsp
