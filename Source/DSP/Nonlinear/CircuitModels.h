#pragma once

#include <algorithm>
#include <cmath>

namespace zygote::distort::dsp
{
/** Circuit models solved implicitly per sample (docs/DSP_MATHEMATICS.md 6.1). Every model works in
    volts inside; its process() takes the driven signal in normalised units and returns it
    normalised so that a small signal passes with unity gain at the reference frequency. Each
    model also provides its exact linear (small-signal) counterpart, used by the module's linear
    reference: the same structure with the nonlinear elements removed, so the bilinear capacitor
    models match sample for sample. */
namespace circuit
{
    constexpr double kVt = 0.025852; // thermal voltage at 300 K

    /** Wright omega function, w + ln w = x (w = W(e^x)): starting from e^x (x < -2), the cubic of
        D'Angelo, Gabrielli and Turchet (DAFx-19) or x - ln x (x >= 8), Newton steps on
        w + ln w = x until the step is below 1e-15 relative. Used only to restart a solver after a
        jump of its input, so its cost does not matter. */
    inline double wrightOmega (double x) noexcept
    {
        constexpr double a = -1.314293149877800e-3, b = 4.775931364975583e-2, c = 3.631952663804445e-1, d = 6.313183464296682e-1;
        double w = x < -2.0 ? std::exp (x) : (x < 8.0 ? d + x * (c + x * (b + x * a)) : x - std::log (x));
        for (int it = 0; it < 12; ++it)
        {
            const double step = (w + std::log (w) - x) * w / (1.0 + w);
            w -= step;
            if (std::abs (step) <= 1.0e-15 * w)
                break;
        }
        return w;
    }

    /** Antiparallel diode pair: i = Is (exp(v / Vf) - exp(-v / Vr)); Vr = Vf * reverseCount. */
    struct DiodePair
    {
        double is = 2.52e-9, vf = 1.752 * kVt, vr = 1.752 * kVt;
        double current (double v) const noexcept { return is * (std::exp (std::min (v / vf, 80.0)) - std::exp (std::min (-v / vr, 80.0))); }
        double slope (double v) const noexcept
        {
            return is * (std::exp (std::min (v / vf, 80.0)) / vf + std::exp (std::min (-v / vr, 80.0)) / vr);
        }
        /** Starting point for solve(): the conducting diode alone, v + r0 Is exp(v / Vf) = a, has
            the closed form v = a - Vf w(ln(r0 Is / Vf) + a / Vf) (Wright omega; mirrored for a < 0).
            The other diode only adds a tiny current, which the Newton steps then account for. */
        double estimate (double a, double r0) const noexcept
        {
            if (a >= 0.0)
                return a - vf * wrightOmega (std::log (r0 * is / vf) + a / vf);
            return a + vr * wrightOmega (std::log (r0 * is / vr) - a / vr);
        }
        /** Root of a parallel-adaptor tree: incident wave a, port resistance r0. Solves
            v + r0 i(v) = a (monotone: bracketed Newton between 0 and a) and returns v. Starts from
            the caller's guess (normally the previous solution). A far guess (a jump of the input) shows
            as a first step larger than half a diode voltage scale, or one that leaves the bracket:
            then it restarts once from the closed-form estimate (from a guess beyond the root, deep in
            conduction, Newton would creep by about Vf per step). The exponentials are shared by the
            residual and its slope. */
        double solve (double a, double r0, double guess) const noexcept
        {
            double lo = std::min (0.0, a), hi = std::max (0.0, a);
            double v = std::clamp (guess, lo, hi);
            bool restarted = false;
            for (int it = 0; it < 40; ++it)
            {
                const double ep = std::exp (std::min (v / vf, 80.0)), en = std::exp (std::min (-v / vr, 80.0));
                const double f = v + r0 * is * (ep - en) - a;
                if (f > 0.0)
                    hi = v;
                else
                    lo = v;
                const double df = 1.0 + r0 * is * (ep / vf + en / vr);
                double next = v - f / df;
                // Converged first (at the root the step can round to zero and sit on a bracket edge).
                // Newton converges quadratically: after a step below 1e-9 V the remaining error is
                // about step^2 / (2 Vf), below 1e-16 V, so no confirming iteration is needed.
                if (std::abs (next - v) < 1.0e-9)
                    return next;
                if (! restarted && ((it == 0 && std::abs (next - v) > 0.5 * std::min (vf, vr)) || ! (next > lo && next < hi)))
                {
                    restarted = true;
                    next = estimate (a, r0);
                }
                if (! (next > lo && next < hi))
                    next = 0.5 * (lo + hi); // keep the bracket
                v = next;
            }
            return v;
        }
    };

    /** First-order bilinear section y = (b0 x + b1 x1 - a1 y1). */
    struct FirstOrder
    {
        double b0 = 1.0, b1 = 0.0, a1 = 0.0, x1 = 0.0, y1 = 0.0;
        void reset() noexcept { x1 = y1 = 0.0; }
        double process (double x) noexcept
        {
            const double y = b0 * x + b1 * x1 - a1 * y1;
            x1 = x;
            y1 = y;
            return y;
        }
        /** Bilinear transform of (n0 + n1 s) / (d0 + d1 s) at sample rate fs (no prewarping:
            the same transform as the wave digital capacitors). */
        void setAnalog (double n0, double n1, double d0, double d1, double fs) noexcept
        {
            const double c = 2.0 * fs;
            const double a0 = d0 + d1 * c;
            b0 = (n0 + n1 * c) / a0;
            b1 = (n0 - n1 * c) / a0;
            a1 = (d0 - d1 * c) / a0;
        }
    };
} // namespace circuit

/** RC diode clipper (series resistor, capacitor and antiparallel diodes to ground) as a wave
    digital filter: parallel adaptor of the resistive source (Vin, R) and the capacitor, the diode
    pair at the root. Tone sets the corner (C), asymmetry puts two diodes in series on one side. */
class DiodeClipperWdf
{
public:
    void configure (double sampleRate, double toneHz, bool asymmetric) noexcept
    {
        fs = sampleRate;
        const double c = 1.0 / (2.0 * 3.14159265358979323846 * kR * std::clamp (toneHz, 200.0, 0.45 * sampleRate));
        rc = 1.0 / (2.0 * fs * c);
        r0 = kR * rc / (kR + rc);
        gr = (1.0 / kR) / (1.0 / kR + 1.0 / rc);
        diodes.vr = diodes.vf * (asymmetric ? 2.0 : 1.0);
        const double rd = 1.0 / diodes.slope (0.0);
        linK = rd / (rd + r0); // the diodes at rest: a resistor rd at the root
    }
    void reset() noexcept { z = zl = v = 0.0; }

    /** Normalised in (1 = 0.5 V at the clipper: the onset of clipping), normalised out (unity at
        DC for small signals). */
    double process (double x) noexcept
    {
        const double a = gr * (kIn * x) + (1.0 - gr) * z;
        // The previous solution is the guess: an extrapolated one overshoots into the diodes'
        // exponential region at the corners of hard clipping (slower here, unlike the op-amp).
        v = diodes.solve (a, r0, v);
        z = 2.0 * v - z;
        return v / kIn;
    }
    /** The same circuit without the diodes (the bilinear RC low-pass). */
    double processLinear (double x) noexcept
    {
        const double a = gr * x + (1.0 - gr) * zl;
        const double vl = a * linK; // resistive root
        zl = 2.0 * vl - zl;
        return vl;
    }

private:
    static constexpr double kR = 2200.0, kIn = 0.5;
    double fs = 48000.0, rc = 1.0, r0 = 1.0, gr = 0.5, z = 0.0, zl = 0.0, v = 0.0, linK = 1.0;
    circuit::DiodePair diodes;
};

/** Non-inverting op-amp stage with antiparallel diodes in the feedback path (ideal op-amp: the
    inverting input follows the input). The ground leg Rg + Cg draws i = Vin Yg(s) (high-pass);
    that current flows through the feedback network Rf || Cf || diodes, whose voltage Vf is found
    by a wave digital filter (Norton source Rf, capacitor Cf, diode pair at the root):
    Vout = Vin + Vf. Gain sets Rf; the output is normalised by the small-signal gain at 1 kHz and
    soft-limited at the supply rails. */
class OpAmpClipperWdf
{
public:
    void configure (double sampleRate, double gain01, bool asymmetric) noexcept
    {
        fs = sampleRate;
        rf = 51.0e3 + 500.0e3 * gain01 * gain01;
        rcf = 1.0 / (2.0 * fs * kCf);
        r0 = rf * rcf / (rf + rcf);
        gf = (1.0 / rf) / (1.0 / rf + 1.0 / rcf);
        yg.setAnalog (0.0, kCg, 1.0, kRg * kCg, fs); // Yg(s) = s Cg / (1 + s Rg Cg)
        ygLin = yg;
        diodes.vr = diodes.vf * (asymmetric ? 2.0 : 1.0);
        const double rd = 1.0 / diodes.slope (0.0);
        linK = rd / (rd + r0);
        // |H(j 2 pi 1 kHz)|, H = 1 + Yg Zf (analog prototype; the bilinear warp at 1 kHz is tiny).
        const double w = 2.0 * 3.14159265358979323846 * 1000.0;
        const double ygRe = (w * kCg) * (w * kRg * kCg) / (1.0 + std::pow (w * kRg * kCg, 2.0));
        const double ygIm = (w * kCg) / (1.0 + std::pow (w * kRg * kCg, 2.0));
        const double den = 1.0 + std::pow (w * rf * kCf, 2.0);
        const double zfRe = rf / den, zfIm = -w * rf * rf * kCf / den;
        const double hRe = 1.0 + ygRe * zfRe - ygIm * zfIm, hIm = ygRe * zfIm + ygIm * zfRe;
        norm = 1.0 / std::sqrt (hRe * hRe + hIm * hIm);
        inScale = 0.6 * norm;
    }
    void reset() noexcept
    {
        z = zl = vf = vfPrev = 0.0;
        yg.reset();
        ygLin.reset();
    }
    /** Normalised in (1 = the input level at which the 1 kHz output reaches the diode knee),
        normalised out (unity gain at 1 kHz for small signals). */
    double process (double x) noexcept
    {
        const double vin = x * inScale;
        const double ig = yg.process (vin);
        const double a = gf * (ig * rf) + (1.0 - gf) * z;
        const double guess = 2.0 * vf - vfPrev; // linear extrapolation of the last two solutions
        vfPrev = vf;
        vf = diodes.solve (a, r0, guess);
        z = 2.0 * vf - z;
        const double out = vin + vf;
        return kRail * std::tanh (out / kRail) * norm / inScale;
    }
    double processLinear (double x) noexcept
    {
        const double vin = x * inScale;
        const double ig = ygLin.process (vin);
        const double a = gf * (ig * rf) + (1.0 - gf) * zl;
        const double vl = a * linK; // the diodes at rest: a resistor at the root
        zl = 2.0 * vl - zl;
        return (vin + vl) * norm / inScale;
    }

private:
    static constexpr double kRg = 4700.0, kCg = 47.0e-9, kCf = 51.0e-12, kRail = 4.5;
    double fs = 48000.0, rf = 100.0e3, rcf = 1.0, r0 = 1.0, gf = 0.5, z = 0.0, zl = 0.0, vf = 0.0, vfPrev = 0.0, norm = 1.0, inScale = 0.01,
           linK = 1.0;
    circuit::FirstOrder yg, ygLin;
    circuit::DiodePair diodes;
};

/** Two-stage bipolar transistor fuzz: each stage is a common-emitter BJT (Ebers-Moll, forward
    active, collector saturation) whose base is reached through a coupling capacitor and biased by
    a Thevenin source. KCL at the base with the trapezoidal capacitor gives one monotone equation in
    Vb per stage, solved by bracketed Newton every sample; the first collector is loaded by the
    second stage's coupling capacitor (solved together with the second base). The coupling
    capacitors charge through the base-emitter junctions on large swings: the operating points
    shift after loud passages and recover over tens of milliseconds. Bias moves the operating
    points. The output is normalised by the small-signal gain at mid frequencies. */
class TransistorFuzz
{
public:
    void configure (double sampleRate, double bias01) noexcept
    {
        fs = sampleRate;
        // +-0.15 V on the Thevenin sources: the first collector moves from about 6.4 V (cold,
        // clean) to about 1.3 V (hot, close to saturation: gated, sputtering).
        const double shift = 0.3 * (std::clamp (bias01, 0.0, 1.0) - 0.5);
        double rin2 = 1.0;
        for (int s = 0; s < 2; ++s)
        {
            auto& st = stage[s];
            st.gc = 2.0 * (s == 0 ? 2.2e-6 : 100.0e-9) * fs;
            st.rc = s == 0 ? 18.0e3 : 4.7e3; // collectors near mid-rail at the nominal bias
            const double icNom = s == 0 ? 0.25e-3 : 0.9e-3;
            st.vth = kVt * std::log (icNom / kIs) + kRth * icNom / kBeta + shift;
            // DC operating point (capacitor open): (Vth - Vb) / Rth = Is / beta exp(Vb / Vt).
            double vb = st.vth - 0.3;
            for (int it = 0; it < 60; ++it)
            {
                const double e = kIs / kBeta * std::exp (vb / kVt);
                const double f = (st.vth - vb) / kRth - e;
                const double step = f / (-1.0 / kRth - e / kVt);
                vb -= step;
                if (std::abs (step) < 1.0e-13)
                    break;
            }
            st.vbDc = vb;
            st.icDc = std::min (kIs * std::exp (vb / kVt), (kVcc - kVsat) / st.rc);
            st.vcDc = kVcc - st.rc * st.icDc;
            const double gm = st.icDc / kVt, rpi = kBeta / std::max (gm, 1.0e-9);
            st.rin = kRth * rpi / (kRth + rpi);
            st.gm = gm;
            if (s == 1)
                rin2 = st.rin;
        }
        // Small-signal gain at mid frequencies: stage 1 loaded by stage 2's input, stage 2 unloaded.
        gain = stage[0].gm * (stage[0].rc * rin2 / (stage[0].rc + rin2)) * stage[1].gm * stage[1].rc;
        if (gain < 1.0e-6)
            gain = 1.0;
        inScale = 4.0 / gain; // unity input reaches about 4 V at the collector: the clipping onset
        outHp.setAnalog (0.0, kRo * kCo, 1.0, kRo * kCo, fs); // 10 nF into 500 k
        for (int s = 0; s < 2; ++s)
        {
            // Stage 1 is driven by an ideal source; stage 2 through the first collector resistor.
            const double c = (s == 0 ? 2.2e-6 : 100.0e-9), r = stage[s].rin + (s == 0 ? 0.0 : stage[0].rc);
            linHp[s].setAnalog (0.0, r * c, 1.0, r * c, fs);
        }
        linOut = outHp;
        reset();
    }

    void reset() noexcept
    {
        for (int s = 0; s < 2; ++s)
        {
            auto& st = stage[s];
            st.vb = st.vbPrev = st.vbDc;
            // Capacitor at rest: its voltage is the input's DC (0, or the previous collector) minus the base.
            st.vcap = (s == 0 ? 0.0 : stage[0].vcDc) - st.vbDc;
            st.icap = 0.0;
        }
        outHp.reset();
        outHp.x1 = stage[1].vcDc; // the coupling capacitor holds the collector's DC: no start-up thump
        outHp.y1 = 0.0;
        for (auto& h : linHp)
            h.reset();
        linOut.reset();
    }

    /** Normalised in (1 = the clipping onset), normalised out (unity small-signal gain at 1 kHz). */
    double process (double x) noexcept { return raw (x * inScale) / (gain * inScale); }
    double processLinear (double x) noexcept { return linOut.process (linHp[1].process (linHp[0].process (x))); }

private:
    struct Stage
    {
        double gc = 0.0, rc = 10.0e3, vth = 0.9, vb = 0.6, vbPrev = 0.6, vcap = 0.0, icap = 0.0;
        double vbDc = 0.6, icDc = 0.3e-3, vcDc = 4.5, gm = 0.01, rin = 2.0e3;
    };

    /** Base node: G (E - Vb) - Ihist + (Vth - Vb) / Rth - Ib(Vb) = 0 (monotone in Vb), by
        bracketed Newton from the guess (the previous solution, extrapolated). When a step leaves
        the bracket (a jump of the input) it restarts once from the closed form: with
        Gt = G + 1 / Rth the equation reads Vb + c exp(Vb / Vt) = k, c = Is / (beta Gt),
        k = (G E - Ihist + Vth / Rth) / Gt, whose root is k - Vt w(ln(c / Vt) + k / Vt) (Wright omega). */
    double solveBase (const Stage& st, double g, double e, double ihist, double guess) const noexcept
    {
        double lo = -6.0, hi = 1.2, vb = std::clamp (guess, lo, hi);
        bool restarted = false;
        for (int it = 0; it < 40; ++it)
        {
            const double ib = kIs / kBeta * std::exp (std::min (vb / kVt, 60.0));
            const double f = g * (e - vb) - ihist + (st.vth - vb) / kRth - ib;
            if (f > 0.0)
                lo = vb;
            else
                hi = vb;
            const double df = -g - 1.0 / kRth - ib / kVt;
            double next = vb - f / df;
            if (std::abs (next - vb) < 1.0e-9)
                return next; // converged (quadratic; checked before the bracket: see DiodePair::solve)
            if (! restarted && ((it == 0 && std::abs (next - vb) > 0.5 * kVt) || ! (next > lo && next < hi)))
            {
                restarted = true;
                const double gt = g + 1.0 / kRth;
                const double k = (g * e - ihist + st.vth / kRth) / gt, c = kIs / (kBeta * gt);
                next = k - kVt * circuit::wrightOmega (std::log (c / kVt) + k / kVt);
            }
            if (! (next > lo && next < hi))
                next = 0.5 * (lo + hi);
            vb = next;
        }
        return vb;
    }

    double raw (double x) noexcept
    {
        auto& s1 = stage[0];
        auto& s2 = stage[1];
        // Stage 1: the input drives C1 directly (trapezoidal: i = Gc v - Ihist, Ihist = Gc v[n-1] + i[n-1]).
        const double ih1 = s1.gc * s1.vcap + s1.icap;
        const double guess1 = 2.0 * s1.vb - s1.vbPrev; // linear extrapolation of the last two solutions
        s1.vbPrev = s1.vb;
        s1.vb = solveBase (s1, s1.gc, x, ih1, guess1);
        s1.vcap = x - s1.vb;
        s1.icap = s1.gc * s1.vcap - ih1;
        const double ic1 = kIs * std::exp (std::min (s1.vb / kVt, 60.0));
        // Collector 1 is loaded by C2: Vc1 = Vcc - Rc1 (Ic1 + i2), i2 = Gc2 (Vc1 - Vb2) - Ihist2,
        // so Vc1 = A + B Vb2 and stage 2's base equation keeps one unknown.
        const double ih2 = s2.gc * s2.vcap + s2.icap;
        const double den = 1.0 + s1.rc * s2.gc;
        const double A = (kVcc - s1.rc * ic1 + s1.rc * ih2) / den, B = s1.rc * s2.gc / den;
        const double g2 = s2.gc * (1.0 - B);
        const double guess2 = 2.0 * s2.vb - s2.vbPrev;
        s2.vbPrev = s2.vb;
        s2.vb = solveBase (s2, g2, A / (1.0 - B), ih2, guess2);
        double vc1 = A + B * s2.vb;
        if (vc1 < kVsat)
        {
            // The first transistor saturates: its collector holds Vsat whatever C2 draws.
            vc1 = kVsat;
            s2.vb = solveBase (s2, s2.gc, kVsat, ih2, s2.vb);
        }
        s2.vcap = vc1 - s2.vb;
        s2.icap = s2.gc * s2.vcap - ih2;
        const double ic2 = std::min (kIs * std::exp (std::min (s2.vb / kVt, 60.0)), (kVcc - kVsat) / s2.rc);
        return outHp.process (kVcc - s2.rc * ic2);
    }

    static constexpr double kVt = circuit::kVt, kIs = 1.0e-14, kBeta = 100.0, kRth = 100.0e3, kVcc = 9.0, kVsat = 0.15;
    static constexpr double kRo = 500.0e3, kCo = 10.0e-9;
    double fs = 48000.0, gain = 1.0, inScale = 1.0;
    Stage stage[2];
    circuit::FirstOrder outHp, linOut, linHp[2];
};

/** Push-pull power stage with supply sag and global negative feedback. Two halves driven in
    opposition, each I = softplus(bias + u)^1.5 (class AB: both conduct around zero, one cuts off on
    large swings); the output is their difference, soft-limited by the headroom the supply leaves.
    The supply is a rectifier and reservoir: it sags with the average current drawn above idle
    (about 30 ms down, 150 ms back up). The sag lowers the headroom and, through the screen grids,
    moves the bias towards cut-off: loud passages compress and "bloom", heavy sag adds crossover
    grit. The negative feedback loop is solved without delay (bracketed Newton per sample), so the
    response stays flat at every rate; the output is normalised to unity small-signal gain, and its
    linear counterpart is the identity. */
class PowerAmpSag
{
public:
    void configure (double sampleRate, double bias01, double sag01, double feedback01) noexcept
    {
        fs = sampleRate;
        bias = 0.15 + 0.6 * std::clamp (bias01, 0.0, 1.0);
        sagAmount = 1.5 * std::clamp (sag01, 0.0, 1.0);
        fb = 0.6 * std::clamp (feedback01, 0.0, 1.0);
        down = std::exp (-1.0 / (0.030 * fs));
        up = std::exp (-1.0 / (0.150 * fs));
        idle = 2.0 * half (0.0, bias);
        full = half (1.0, bias) + half (-1.0, bias); // the draw near full output: the sag scale
        // d(I1 - I2)/du at u = 0 = 2 dI/du(0).
        const double h = 1.0e-6;
        slope = (half (h, bias) - half (-h, bias)) / h;
        if (! configured)
            reset(); // later changes keep the state (no click while automating)
        configured = true;
    }
    void reset() noexcept
    {
        supply = 1.0;
        avg = idle;
        y = 0.0;
    }
    double process (double x) noexcept
    {
        const double be = bias - kScreen * (1.0 - supply);
        const double head = 1.6 * supply;
        const double drive = kScale * x;
        // y = head tanh(D(u) / head), u = drive - fb y: the residual grows strictly with y.
        double lo = -head, hi = head, v = std::clamp (y, -0.999 * head, 0.999 * head), i1 = 0.0, i2 = 0.0;
        for (int it = 0; it < 40; ++it)
        {
            const double u = drive - fb * v;
            double d1 = 0.0, d2 = 0.0;
            i1 = half (u, be, &d1);
            i2 = half (-u, be, &d2);
            const double t = std::tanh ((i1 - i2) / (slope * head));
            const double r = v - head * t;
            if (r > 0.0)
                hi = v;
            else
                lo = v;
            const double dr = 1.0 + fb * (1.0 - t * t) * (d1 + d2) / slope;
            double next = v - r / dr;
            const bool done = std::abs (next - v) < 1.0e-9; // quadratic convergence; before the bracket (DiodePair::solve)
            if (! done && ! (next > lo && next < hi))
                next = 0.5 * (lo + hi);
            v = next;
            if (done)
                break;
        }
        y = v;
        const double draw = i1 + i2;
        avg = draw + (draw > avg ? down : up) * (avg - draw);
        supply = std::clamp (1.0 - sagAmount * std::max (0.0, avg - idle) / full, 0.4, 1.0);
        return y * (1.0 + fb) / kScale;
    }
    /** Small signals: y = kScale x / (1 + fb), normalised back to unity. */
    static double processLinear (double x) noexcept { return x; }
    [[nodiscard]] double supplyLevel() const noexcept { return supply; }

private:
    /** One half's current softplus(b + u)^1.5 (smooth cut-off), and its derivative. */
    static double half (double u, double b, double* slopeOut = nullptr) noexcept
    {
        constexpr double w = 0.05;
        const double t = (b + u) / w;
        const double et = std::exp (std::min (t, 30.0)); // shared by softplus and its slope
        const double sp = t > 30.0 ? t * w : w * std::log1p (et);
        const double root = std::sqrt (sp);
        if (slopeOut != nullptr)
            *slopeOut = t > 30.0 ? 1.5 * root : 1.5 * root * et / (1.0 + et);
        return sp * root;
    }
    static constexpr double kScale = 0.4;  // unity input: one half close to cut-off
    static constexpr double kScreen = 0.8; // bias shift per unit of supply drop
    double fs = 48000.0, bias = 0.45, sagAmount = 0.45, fb = 0.18, down = 0.999, up = 0.9999, idle = 0.6, full = 1.7, slope = 2.0;
    double supply = 1.0, avg = 0.6, y = 0.0;
    bool configured = false;
};

} // namespace zygote::distort::dsp
