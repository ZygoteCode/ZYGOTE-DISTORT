#pragma once

#include <algorithm>
#include <cmath>

namespace zygote::distort::dsp
{
/** Common-cathode triode stage as a wave digital filter (docs/DSP_MATHEMATICS.md 4.2.1).

    Circuit: B+ (250 V) through the plate load Rp (100 k) to the plate; cathode to ground through
    Rk (1.5 k) bypassed by Ck (22 uF); the grid is driven by the input (grid current above 0 V is
    limited softly, as a grid-stopper would); the plate is taken through a coupling capacitor
    (7 Hz high-pass). Tube: 12AX7, Koren's model,
        E1 = (Vpk / Kp) ln(1 + exp(Kp (1/mu + Vgk / sqrt(Kvb + Vpk^2)))),   Ip = E1^Ex / Kg1.

    Wave digital structure (voltage waves a = v + R i, b = v - R i): the plate loop is one series
    adaptor whose ports are the resistive source (B+, Rp), the cathode network (a parallel adaptor
    of Rk and the bilinear capacitor Ck: R = T / 2C, b[n] = a[n-1]) and, at its adapted port
    (R0 = Rp + R(Rk || Ck)), the tube as the nonlinear root. The cathode voltage depends linearly
    on the root's reflected wave, so the root equation
        (a - b) / 2 R0 = Ip((a + b) / 2, Vg - Vk(b))
    is solved implicitly each sample (Newton-Raphson with analytic derivatives, from the previous
    solution): no delay-free loop is broken by a unit delay. The output is the AC plate voltage
    divided by the small-signal gain at the operating point (polarity restored): a small input
    passes with unity gain, larger ones compress, clip at cut-off and in grid conduction, and
    shift the bias as Ck charges (blocking). */
class TriodeWdf
{
public:
    void prepare (double sampleRate) noexcept
    {
        const double T = 1.0 / std::max (sampleRate, 1000.0);
        rc = T / (2.0 * kCk);
        r2 = kRk * rc / (kRk + rc);
        r0 = kRp + r2;
        gc = (1.0 / rc) / (1.0 / kRk + 1.0 / rc);
        hpCoeff = std::exp (-2.0 * 3.14159265358979323846 * 7.2 / std::max (sampleRate, 1000.0));
        biasCoeff = std::exp (-1.0 / (0.05 * std::max (sampleRate, 1000.0)));
        reset();
    }

    /** DC grid bias (V) added to the input; changes glide over about 50 ms. */
    void setGridBias (double volts) noexcept { biasTarget = std::clamp (volts, -3.0, 0.5); }

    /** Back to the operating point at the current grid bias (no start-up transient). */
    void reset() noexcept
    {
        solveOperatingPoint (biasTarget);
        bias = biasTarget;
        z = vkDc;      // cathode capacitor charged at its DC voltage
        b = bDc;
        vkPrev = vkDc;
        hpX = hpY = 0.0;
    }

    /** Grid voltage (V, around 0) in; AC plate voltage / small-signal gain out (V of grid). */
    double process (double vg) noexcept
    {
        bias = biasTarget + biasCoeff * (bias - biasTarget);
        vg += bias;
        // Grid conduction: above the cathode the grid is clamped softly towards +0.7 V.
        const double over = vg - vkPrev;
        if (over > 0.0)
            vg = vkPrev + over / (1.0 + over / 0.7);
        const double a1 = -kE;            // the source port in loop orientation reflects -E
        const double a2 = gc * z;         // cathode network: (0 * Gk + z * Gc) / (Gk + Gc)
        const double a = -(a1 + a2);      // incident on the tube (series adaptor, adapted port)
        const double kv = r2 / (2.0 * r0);
        double bb = b;
        for (int it = 0; it < 4; ++it)
        {
            const double vpk = 0.5 * (a + bb);
            const double vk = a2 - kv * (bb + a1 + a2);
            double ip, dvpk, dvgk;
            koren (vpk, vg - vk, ip, dvpk, dvgk);
            const double f = (a - bb) / (2.0 * r0) - ip;
            const double df = -1.0 / (2.0 * r0) - (0.5 * dvpk + kv * dvgk);
            const double step = f / df;
            bb -= step;
            if (std::abs (step) < 1.0e-9)
                break;
        }
        if (! std::isfinite (bb))
            bb = b;
        b = bb;
        const double d2 = a2 - (r2 / r0) * (bb + a1 + a2); // wave sent down to the cathode network
        const double vk = 0.5 * (a2 + d2);
        z = 2.0 * vk - z;                                   // capacitor state (incident wave)
        vkPrev = vk;
        const double vp = 0.5 * (a + bb) + vk;
        // Coupling capacitor: first-order high-pass of the plate voltage.
        const double x = vp - vpDc;
        hpY = hpCoeff * (hpY + x - hpX);
        hpX = x;
        return hpY / gain;
    }

    /** The stage's small-signal transfer function, normalised: the coupling high-pass (one pole,
        coefficient hpCoefficient()) times the cathode shelf (1 + s tau) / (1 + K + s tau),
        tau = Rk Ck, K = (gm + 1/rp) Rk / (1 + Rp / rp), realised with the bilinear transform at
        the stage rate (as the capacitor is). Linear references use it to match the stage. */
    [[nodiscard]] double shelfK() const noexcept { return shelf; }
    [[nodiscard]] static constexpr double tau() noexcept { return kRk * kCk; }
    [[nodiscard]] double hpCoefficient() const noexcept { return hpCoeff; }

    /** Small-signal gain dVp / dVg at the operating point (negative: the stage inverts). */
    [[nodiscard]] double smallSignalGain() const noexcept { return gain; }
    [[nodiscard]] double platePlateDc() const noexcept { return vpDc; }
    [[nodiscard]] double cathodeDc() const noexcept { return vkDc; }

    static void koren (double vpk, double vgk, double& ip, double& dIdVpk, double& dIdVgk) noexcept
    {
        ip = dIdVpk = dIdVgk = 0.0;
        if (vpk <= 0.0)
            return;
        const double s = std::sqrt (kKvb + vpk * vpk);
        const double u = kKp * (1.0 / kMu + vgk / s);
        double l, sig;
        if (u > 30.0)
        {
            l = u;
            sig = 1.0;
        }
        else if (u < -30.0)
        {
            l = std::exp (u);
            sig = l;
        }
        else
        {
            const double e = std::exp (u);
            l = std::log1p (e);
            sig = e / (1.0 + e);
        }
        const double e1 = vpk / kKp * l;
        if (e1 <= 1.0e-12)
            return;
        const double p = std::pow (e1, kEx - 1.0);
        ip = p * e1 / kKg1;
        const double dIdE = kEx * p / kKg1;
        dIdVgk = dIdE * vpk * sig / s;
        dIdVpk = dIdE * (l / kKp - sig * vgk * vpk * vpk / (s * s * s));
    }

private:
    void solveOperatingPoint (double vgDc) noexcept
    {
        // DC: Ck open: E = (Rp + Rk) I + Vpk, Vgk = Vg - Rk I.
        double i = 0.5e-3;
        for (int it = 0; it < 60; ++it)
        {
            double ip, dvpk, dvgk;
            koren (kE - (kRp + kRk) * i, vgDc - kRk * i, ip, dvpk, dvgk);
            const double f = i - ip;
            const double df = 1.0 + dvpk * (kRp + kRk) + dvgk * kRk;
            const double step = f / df;
            i -= step;
            i = std::clamp (i, 0.0, kE / kRp);
            if (std::abs (step) < 1.0e-12)
                break;
        }
        vkDc = kRk * i;
        vpDc = kE - kRp * i;
        const double vpk = vpDc - vkDc;
        bDc = vpk - r0 * i; // b = v - R0 i at the root port
        // AC gain with the cathode bypassed: -Rp gm / (1 + Rp / rp).
        double ip, dvpk, dvgk;
        koren (vpk, vgDc - vkDc, ip, dvpk, dvgk);
        gain = -kRp * dvgk / (1.0 + kRp * dvpk);
        if (std::abs (gain) < 1.0)
            gain = -1.0;
        shelf = (dvgk + dvpk) * kRk / (1.0 + kRp * dvpk);
    }

    static constexpr double kE = 250.0, kRp = 100.0e3, kRk = 1.5e3, kCk = 22.0e-6;
    static constexpr double kMu = 100.0, kEx = 1.4, kKg1 = 1060.0, kKp = 600.0, kKvb = 300.0;

    double rc = 1.0, r2 = 1.0, r0 = 1.0, gc = 0.5, hpCoeff = 0.999, biasCoeff = 0.999, bias = 0.0, biasTarget = 0.0;
    double z = 0.0, b = 0.0, vkPrev = 0.0, hpX = 0.0, hpY = 0.0;
    double vkDc = 1.0, vpDc = 180.0, bDc = 0.0, gain = -60.0, shelf = 0.8;
};

} // namespace zygote::distort::dsp
