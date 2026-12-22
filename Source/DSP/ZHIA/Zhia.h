#pragma once

#include "DSP/Core/Smoothing.h"
#include "DSP/Engine/EngineParams.h"
#include "DSP/Filters/Crossover.h"
#include "DSP/Filters/Svf.h"
#include "DSP/ZHIA/Perception.h"

#include <array>
#include <complex>

namespace zygote::distort::dsp
{
//==================================================================================================
/** ITU-R BS.1770 K-weighting at any sample rate: the analog-prototype parameters used by
    libebur128 (MIT), which reproduce the standard's 48 kHz coefficients (RESEARCH, multiband/EQ/
    loudness notes):
        shelf:     f0 = 1681.974450955533 Hz, G = 3.999843853973347 dB, Q = 0.7071752369554196
        high-pass: f0 = 38.13547087602444 Hz, Q = 0.5003270373238773                          */
class KWeighting
{
public:
    void prepare (double fs) noexcept
    {
        {
            const double f0 = 1681.974450955533, G = 3.999843853973347, Q = 0.7071752369554196;
            const double K = std::tan (kPi * f0 / fs);
            const double Vh = std::pow (10.0, G / 20.0);
            const double Vb = std::pow (Vh, 0.4996667741545416);
            const double a0 = 1.0 + K / Q + K * K;
            s1 = { (Vh + Vb * K / Q + K * K) / a0, 2.0 * (K * K - Vh) / a0, (Vh - Vb * K / Q + K * K) / a0,
                   2.0 * (K * K - 1.0) / a0, (1.0 - K / Q + K * K) / a0 };
        }
        {
            const double f0 = 38.13547087602444, Q = 0.5003270373238773;
            const double K = std::tan (kPi * f0 / fs);
            const double a0 = 1.0 + K / Q + K * K;
            s2 = { 1.0, -2.0, 1.0, 2.0 * (K * K - 1.0) / a0, (1.0 - K / Q + K * K) / a0 };
        }
        reset();
    }
    void reset() noexcept { z1 = z2 = w1 = w2 = 0.0; }
    double process (double x) noexcept
    {
        // Direct form II transposed, double precision.
        const double y1 = s1.b0 * x + z1;
        z1 = s1.b1 * x - s1.a1 * y1 + z2;
        z2 = s1.b2 * x - s1.a2 * y1;
        const double y2 = s2.b0 * y1 + w1;
        w1 = s2.b1 * y1 - s2.a1 * y2 + w2;
        w2 = s2.b2 * y1 - s2.a2 * y2;
        return y2;
    }
    struct Biquad
    {
        double b0, b1, b2, a1, a2;
    };
    [[nodiscard]] Biquad stage1() const noexcept { return s1; }
    [[nodiscard]] Biquad stage2() const noexcept { return s2; }

private:
    Biquad s1 {}, s2 {};
    double z1 = 0.0, z2 = 0.0, w1 = 0.0, w2 = 0.0;
};

/** Loudness of a 1-2 channel signal: K-weighted mean square summed over channels (G = 1 for
    L/R), smoothed with first-order filters (momentary 0.4 s, short-term 3 s); LUFS = -0.691 +
    10 log10(z). The "matching" value integrates only while the signal is above -70 LUFS (gate). */
class LoudnessMeter
{
public:
    void prepare (double fs) noexcept
    {
        for (auto& k : kw)
            k.prepare (fs);
        aM = onePoleCoefficient (0.4, fs);
        aS = onePoleCoefficient (3.0, fs);
        reset();
    }
    void reset() noexcept
    {
        for (auto& k : kw)
            k.reset();
        zM = zS = zGated = 0.0;
    }
    void process (const double* const* x, int numChannels, int n) noexcept
    {
        for (int i = 0; i < n; ++i)
        {
            double z = 0.0;
            for (int c = 0; c < std::min (numChannels, 2); ++c)
            {
                const double y = kw[(std::size_t) c].process (x[c][i]);
                z += y * y;
            }
            zM = z + aM * (zM - z);
            zS = z + aS * (zS - z);
            if (zM > kGateMs) // -70 LUFS absolute gate, compared in the mean-square domain
                zGated = z + aS * (zGated - z);
        }
    }
    [[nodiscard]] double momentaryLufs() const noexcept { return -0.691 + powerToDb (zM); }
    [[nodiscard]] double shortTermLufs() const noexcept { return -0.691 + powerToDb (zS); }
    [[nodiscard]] double gatedLufs() const noexcept { return -0.691 + powerToDb (zGated); }

private:
    static constexpr double kGateMs = 1.1803206356517297e-7; // 10^((-70 + 0.691) / 10)
    std::array<KWeighting, 2> kw {};
    double aM = 0.0, aS = 0.0, zM = 0.0, zS = 0.0, zGated = 0.0;
};

//==================================================================================================
/** HAE (part): transient index from a fast and a slow envelope of the rectified signal,
        tau = S(L_fast - L_slow; 2 dB, 10 dB)
    plus a running level and its slowly decaying maximum (for the low-level and peak indices).
    Works on any signal (no periodicity assumption). */
class TransientDetector
{
public:
    void prepare (double fs) noexcept
    {
        fast.setTimes (0.001, 0.030, fs);
        slow.setTimes (0.030, 0.300, fs);
        level.setTimes (0.010, 0.200, fs);
        maxDecay = 6.0 / fs; // 6 dB/s decay of the running maximum
        reset();
    }
    void reset() noexcept
    {
        fast.reset();
        slow.reset();
        level.reset();
        maxDb = -120.0;
    }
    /** Returns the transient index for one sample of the (linked) detector input. */
    double process (double x) noexcept
    {
        const double a = std::abs (x);
        const double f = fast.process (a), s = slow.process (a);
        levelDb = amplitudeToDb (level.process (a));
        maxDb = std::max (levelDb, maxDb - maxDecay);
        const double ratioDb = 20.0 * std::log10 (std::max (f, kMinAmp) / std::max (s, kMinAmp));
        return smoothstep (ratioDb, 2.0, 10.0);
    }
    [[nodiscard]] double lowLevelIndex() const noexcept { return levelDb > -90.0 ? smoothstep (maxDb - levelDb, 10.0, 30.0) : 0.0; }
    [[nodiscard]] double peakIndex() const noexcept { return smoothstep (levelDb, -12.0, -3.0); }
    [[nodiscard]] double getLevelDb() const noexcept { return levelDb; }

private:
    EnvelopeFollower fast, slow, level;
    double maxDb = -120.0, levelDb = -120.0, maxDecay = 0.0;
};

/** HAE (descriptors for display and verification): octave filter bank (63 Hz - 8 kHz) on the
    mono sum, spectral centroid, flatness and flux per sub-block. Never used to steer the audio
    path from another thread (reproducible renders). */
class SpectralDescriptors
{
public:
    static constexpr int kBands = 8;
    void prepare (double fs) noexcept
    {
        // Display only: above 64 kHz the mono sum is averaged down to about 48 kHz first.
        decimation = std::max (1, (int) std::lround (fs / 48000.0));
        const double rate = fs / (double) decimation;
        for (int k = 0; k < kBands; ++k)
        {
            freq[(std::size_t) k] = 62.5 * std::pow (2.0, k);
            filters[(std::size_t) k].setup (FilterType::BandPass, std::min (freq[(std::size_t) k], 0.45 * rate), 1.414, 0.0, rate);
            env[(std::size_t) k].setTimeConstant (0.050, rate);
        }
        reset();
    }
    void reset() noexcept
    {
        for (auto& f : filters)
            f.reset();
        for (auto& e : env)
            e.reset();
        prev.fill (0.0);
        centroid = flatness = flux = 0.0;
        decSum = 0.0;
        decCount = 0;
    }
    void process (const double* mono, int n) noexcept
    {
        for (int i = 0; i < n; ++i)
        {
            double v = mono[i];
            if (decimation > 1)
            {
                decSum += v;
                if (++decCount < decimation)
                    continue;
                v = decSum / (double) decimation;
                decSum = 0.0;
                decCount = 0;
            }
            for (int k = 0; k < kBands; ++k)
            {
                const double y = filters[(std::size_t) k].process (v);
                env[(std::size_t) k].process (y * y);
            }
        }
        double sum = 0.0, wsum = 0.0, logSum = 0.0, fl = 0.0;
        for (int k = 0; k < kBands; ++k)
        {
            const double e = std::max (env[(std::size_t) k].value(), 1.0e-14);
            sum += e;
            wsum += e * freq[(std::size_t) k];
            logSum += std::log (e);
            fl += std::max (0.0, e - prev[(std::size_t) k]);
            prev[(std::size_t) k] = e;
        }
        centroid = sum > 1.0e-12 ? wsum / sum : 0.0;
        flatness = sum > 1.0e-12 ? std::exp (logSum / kBands) / (sum / kBands) : 0.0;
        flux = sum > 1.0e-12 ? fl / sum : 0.0;
    }
    double centroid = 0.0, flatness = 0.0, flux = 0.0;

private:
    std::array<Svf, kBands> filters {};
    std::array<OnePole, kBands> env {};
    std::array<double, kBands> freq {}, prev {};
    int decimation = 1, decCount = 0;
    double decSum = 0.0;
};

//==================================================================================================
/** HBC: closed-loop limit on the weighted energy of the generated components.
        R = 10 log10( E[(W d)^2] / E[r^2] )   (d: generated components, r: linear reference,
                                              W: weighting profile, E: 200 ms averages)
    When R exceeds the budget B, a drive reduction rho (dB) integrates at 20 dB/s per dB of
    excess; below the budget it recovers at 6 dB/s; 0 <= rho <= 24 dB. rho is applied to every
    module drive (and to the excitation). The budget is a measured reference, not a promise of
    independent control of individual harmonics. */
class BudgetController
{
public:
    static constexpr int kProfiles = (int) BudgetProfile::Auto; // the fixed weightings

    void prepare (double fs) noexcept
    {
        rate = fs;
        aE = onePoleCoefficient (0.200, fs);
        aTrimAtt = onePoleCoefficient (0.010, fs);
        aTrimRel = onePoleCoefficient (0.150, fs);
        setProfile (profile, true);
        computeBandWeights();
        reset();
    }
    void reset() noexcept
    {
        for (auto& w : weight)
            w.reset();
        for (auto& w : weight2)
            w.reset();
        ed = er = genFlat = refFlat = 0.0;
        reduction = 0.0;
        trimTargetDb = 0.0;
        trimLin = 1.0;
    }
    /** One of the fixed weightings (Auto is resolved by the engine from the recognised source). */
    void setProfile (BudgetProfile p, bool force = false) noexcept
    {
        if (p == BudgetProfile::Auto || p == BudgetProfile::Count)
            p = BudgetProfile::Flat;
        if (p == profile && ! force)
            return;
        profile = p;
        for (int c = 0; c < 2; ++c)
            setupWeighting (p, weight[(std::size_t) c], weight2[(std::size_t) c], rate);
    }
    static void setupWeighting (BudgetProfile p, Svf& w1, Svf& w2, double fs) noexcept
    {
        switch (p)
        {
            case BudgetProfile::Presence:  w1.setup (FilterType::Bell, 2500.0, 0.7, 6.0, fs); w2.setup (FilterType::Off, 1000.0, 0.7, 0.0, fs); break;
            case BudgetProfile::Harshness: w1.setup (FilterType::HighShelf, 3000.0, 0.7, 6.0, fs); w2.setup (FilterType::Bell, 6000.0, 1.0, 4.0, fs); break;
            case BudgetProfile::LowEnd:    w1.setup (FilterType::LowShelf, 200.0, 0.7, 9.0, fs); w2.setup (FilterType::Off, 1000.0, 0.7, 0.0, fs); break;
            case BudgetProfile::Air:       w1.setup (FilterType::HighShelf, 9000.0, 0.7, 9.0, fs); w2.setup (FilterType::Off, 1000.0, 0.7, 0.0, fs); break;
            default:                       w1.setup (FilterType::Off, 1000.0, 0.7, 0.0, fs); w2.setup (FilterType::Off, 1000.0, 0.7, 0.0, fs); break;
        }
    }
    /** |W(f)|^2 of every fixed weighting at the Bark band centres (for the masking model). */
    [[nodiscard]] const std::array<double, BarkBands::kBands>& bandWeights (BudgetProfile p) const noexcept
    {
        const int i = std::clamp ((int) p, 0, kProfiles - 1);
        return bandW[(std::size_t) i];
    }
    /** The masking model's audible ratio replaces the weighted ratio while masking is on. */
    void setMasked (bool use, double audibleRatioDb) noexcept
    {
        useMasked = use;
        maskedDb = audibleRatioDb;
    }
    /** One sample of every channel: generated components before the budget's own trim (d) and
        linear reference (r). Each channel has its own weighting filters; the power averages
        (200 ms) are updated once per sample with the channel sum. */
    void measure (const double* d, const double* r, int numChannels) noexcept
    {
        double wd = 0.0, rr = 0.0;
        for (int c = 0; c < numChannels; ++c)
        {
            const double w = weight2[(std::size_t) c].process (weight[(std::size_t) c].process (d[c]));
            wd += w * w;
            rr += r[c] * r[c];
        }
        ed = wd + aE * (ed - wd);
        er = rr + aE * (er - rr);
    }
    /** Final generated components (after every ZHIA action) for the unweighted meter: same 200 ms
        averaging as the budget, so with the Flat profile both read the same value. */
    void observe (const double* gen, const double* r, int numChannels) noexcept
    {
        double gg = 0.0, rr = 0.0;
        for (int c = 0; c < numChannels; ++c)
        {
            gg += gen[c] * gen[c];
            rr += r[c] * r[c];
        }
        genFlat = gg + aE * (genFlat - gg);
        refFlat = rr + aE * (refFlat - rr);
    }
    /** Unweighted generated / reference ratio (dB); +60 dB cap when the reference vanishes. */
    [[nodiscard]] double generatedDb() const noexcept
    {
        if (genFlat <= 1.0e-15)
            return -120.0;
        return std::min (60.0, powerToDb (genFlat) - powerToDb (std::max (refFlat, genFlat * 1.0e-6)));
    }
    /** Control update once per sub-block of n samples. The drive reduction is the primary, musical
        action; when it cannot reach the budget (curves with curvature at the origin, cascaded
        stages that share the drive, excitation that does not depend on the drive) the generated
        components themselves are trimmed by the remaining excess, so the budget holds. */
    void update (int n, double budgetDb, bool act) noexcept
    {
        ratioDb = useMasked ? maskedDb : (er > 1.0e-12 ? powerToDb (ed) - powerToDb (er) : -120.0);
        const double dt = (double) n / rate;
        if (! act)
        {
            reduction = std::max (0.0, reduction - 24.0 * dt);
            trimTargetDb = 0.0;
            return;
        }
        const double excess = ratioDb - budgetDb;
        if (excess > 0.0)
            reduction += 20.0 * excess * dt;
        else
            reduction -= 6.0 * dt;
        reduction = std::clamp (reduction, 0.0, 24.0);
        trimTargetDb = std::max (-40.0, -std::max (0.0, excess));
    }
    /** Per-sample gain of the generated components (10 ms attack, 150 ms release). */
    double nextTrim() noexcept
    {
        const double target = dbToAmplitude (trimTargetDb);
        const double a = target < trimLin ? aTrimAtt : aTrimRel;
        trimLin = target + a * (trimLin - target);
        return trimLin;
    }
    [[nodiscard]] double trimDb() const noexcept { return amplitudeToDb (trimLin); }
    double reduction = 0.0, ratioDb = -120.0;

private:
    void computeBandWeights() noexcept
    {
        // Impulse response of each weighting, evaluated at the band centres (rotating phasors).
        constexpr int kLength = 16384;
        for (int p = 0; p < kProfiles; ++p)
        {
            Svf w1, w2;
            setupWeighting ((BudgetProfile) p, w1, w2, rate);
            std::array<std::complex<double>, BarkBands::kBands> acc {}, phase {}, step {};
            for (int k = 0; k < BarkBands::kBands; ++k)
            {
                const double f = std::min (BarkBands::centreHz (k), 0.49 * rate);
                step[(std::size_t) k] = std::polar (1.0, -kTwoPi * f / rate);
                phase[(std::size_t) k] = 1.0;
            }
            for (int i = 0; i < kLength; ++i)
            {
                const double h = w2.process (w1.process (i == 0 ? 1.0 : 0.0));
                for (int k = 0; k < BarkBands::kBands; ++k)
                {
                    acc[(std::size_t) k] += h * phase[(std::size_t) k];
                    phase[(std::size_t) k] *= step[(std::size_t) k];
                }
            }
            for (int k = 0; k < BarkBands::kBands; ++k)
                bandW[(std::size_t) p][(std::size_t) k] = std::norm (acc[(std::size_t) k]);
        }
    }

    BudgetProfile profile = BudgetProfile::Flat;
    std::array<Svf, 2> weight {}, weight2 {};
    std::array<std::array<double, BarkBands::kBands>, kProfiles> bandW {};
    bool useMasked = false;
    double maskedDb = -120.0;
    double rate = 48000.0, aE = 0.0, ed = 0.0, er = 0.0, genFlat = 0.0, refFlat = 0.0;
    double trimTargetDb = 0.0, trimLin = 1.0, aTrimAtt = 0.0, aTrimRel = 0.0;
};

/** SCM: monitoring and optional control of the build-up of generated components per region
    (< 250 Hz, 250 Hz - 2 kHz, 2 - 6 kHz, > 6 kHz). The generated signal d is split with a
    subtractive splitter (parts sum exactly to d), the reference r with an identical one; region
    excess x_k = L(d_k) - L(r_k) - T; Guard applies g_k = -(1 - 1/2) max(0, x_k) dB, Strict
    -(1 - 1/4) max(0, x_k) dB, smoothed (20 ms attack, 200 ms release). Only the generated
    components are attenuated; the input signal is never touched. */
class ConflictManager
{
public:
    static constexpr int kRegions = SubtractiveSplitter::kRegions;

    void prepare (double fs) noexcept
    {
        static constexpr double edges[3] = { 250.0, 2000.0, 6000.0 };
        for (auto& s : splitD)
            s.setup (edges, fs);
        for (auto& s : splitR)
            s.setup (edges, fs);
        aE = onePoleCoefficient (0.100, fs);
        aAtt = onePoleCoefficient (0.020, fs);
        aRel = onePoleCoefficient (0.200, fs);
        reset();
    }
    void reset() noexcept
    {
        for (auto& s : splitD)
            s.reset();
        for (auto& s : splitR)
            s.reset();
        ed.fill (0.0);
        er.fill (0.0);
        gainDb.fill (0.0);
        gainLin.fill (1.0);
        excessDb.fill (-120.0);
    }

    /** Processes one sample of channel c: returns the controlled generated component. The
        region energies average both channels; the gains are updated at control rate. */
    double process (int c, double d, double r) noexcept
    {
        std::array<double, kRegions> dk {}, rk {};
        splitD[(std::size_t) c].process (d, dk.data());
        splitR[(std::size_t) c].process (r, rk.data());
        double out = 0.0;
        for (int k = 0; k < kRegions; ++k)
        {
            const auto kk = (std::size_t) k;
            ed[kk] = dk[kk] * dk[kk] + aE * (ed[kk] - dk[kk] * dk[kk]);
            er[kk] = rk[kk] * rk[kk] + aE * (er[kk] - rk[kk] * rk[kk]);
            out += dk[kk] * gainLin[kk];
        }
        return out;
    }

    /** Control-rate update (every n samples): region excess and smoothed gains. With the masking
        model, maskedDb holds the audible generated energy over the reference per region. */
    void update (int n, ConflictMode mode, double thresholdDb, const double* maskedDb = nullptr) noexcept
    {
        const double att = std::pow (aAtt, (double) n), rel = std::pow (aRel, (double) n);
        for (int k = 0; k < kRegions; ++k)
        {
            const auto kk = (std::size_t) k;
            const double level = maskedDb != nullptr ? maskedDb[k] : powerToDb (ed[kk]) - powerToDb (er[kk]);
            const double x = level - thresholdDb;
            excessDb[kk] = x;
            double target = 0.0;
            if (mode == ConflictMode::Guard)
                target = -0.5 * std::max (0.0, x);
            else if (mode == ConflictMode::Strict)
                target = -0.75 * std::max (0.0, x);
            target = std::max (target, -24.0);
            const double a = target < gainDb[kk] ? att : rel;
            gainDb[kk] = target + a * (gainDb[kk] - target);
            gainLin[kk] = dbToAmplitude (gainDb[kk]);
        }
    }

    std::array<double, kRegions> gainDb {}, excessDb {};

private:
    std::array<double, kRegions> gainLin { 1.0, 1.0, 1.0, 1.0 };
    std::array<SubtractiveSplitter, 2> splitD {}, splitR {};
    std::array<double, kRegions> ed {}, er {};
    double aE = 0.0, aAtt = 0.0, aRel = 0.0;
};

} // namespace zygote::distort::dsp
