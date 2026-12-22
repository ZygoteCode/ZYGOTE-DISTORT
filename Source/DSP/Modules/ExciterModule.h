#pragma once

#include "DSP/Filters/Svf.h"
#include "DSP/Modules/ModuleBase.h"
#include "DSP/Nonlinear/HarmonicShaper.h"

namespace zygote::distort::dsp
{
/** EXCITER engine: generates and manages harmonics in a chosen region (docs/DSP_MATHEMATICS.md 4.3).

        x (oversampled) -> sidechain band (HP lowLimit, LP highLimit, focus bell)
        -> generator: two curves blended by Harmonic Order (low order: asymmetric soft; high order:
           hard knee), drive from Saturation, exact even/odd balance, softness -> knee
        -> only the generated part (curve residual) is kept -> placement filter of the mode
        -> scaled by Amount x adaptive gain -> added to the dry signal

    The dry path is never filtered, so the exciter adds components without equalising the input
    (its linear reference is the dry signal). The adaptive gain (computed at fs from measured
    descriptors) lowers the excitation when the input is sibilant, dense or flux-heavy and when the
    generated energy exceeds a self-limit relative to the input; Transient mode gates it with the
    transient index. Low-End Harmonics follows the published virtual-bass chain shape (half-wave
    rectifier and odd curve on the low band, band-pass fc..4fc). Core depth K = 2. */
class ExciterModule final : public ModuleBase
{
public:
    void setParameters (const ExciterParams& p) noexcept;
    [[nodiscard]] int autoStages (double baseRate) const noexcept override { return autoStagesFor (baseRate); }
    static int autoStagesFor (double baseRate) noexcept { return baseRate >= 75000.0 ? 0 : 1; }
    /** Mean adaptive excitation gain of the last sub-block (0..1), without the budget's share. */
    [[nodiscard]] double adaptiveGain() const noexcept { return lastAdaptive; }

protected:
    int coreDepth() const noexcept override { return zeroDelay ? 0 : 2; }
    void beginBlock (const double* const* io, int numChannels, int n, int stride, const ModuleControl& ctl) noexcept override;
    void pre (int, double*, int, int) noexcept override {}
    double core (int ch, double x, int i) noexcept override;
    void coreBlock (int channel, double* buf, int n) noexcept override;

    struct ModeBand
    {
        double lo, hi, focus, evenBias, orderBias;
    };
    /** Characteristic generation band and harmonic character of a mode (at shift 0, width 1). */
    static ModeBand bandFor (ExciterMode m) noexcept;
    int coreDelayUsed() const noexcept override { return zeroDelay ? 0 : (params.mode == ExciterMode::LowEndHarmonics ? 2 : 1); }
    void applyZeroDelay() noexcept override
    {
        for (auto* st : { &sLow, &sHigh, &sRect, &sOdd })
            st->zeroDelay = zeroDelay;
    }
    /** The exciter's linear reference is its dry input: the generated part is all it adds. */
    double coreLinearSample (int, double x, int, int) noexcept override { return x; }
    void post (int, double*, int, int) noexcept override {}
    void prepareModule() noexcept override;
    void resetModule() noexcept override;

private:
    struct Channel
    {
        Svf bandHp, bandLp, focus, placeA, placeB;
        HarmonicShaper lowOrder, highOrder, rectifier, odd;
        double xPrev = 0.0, xPrev2 = 0.0, sPrev = 0.0, sPrev2 = 0.0;
        double corrSR = 0.0, corrSS = 0.0;   // running E[res s], E[s^2] (fundamental removal)
        // Fs-rate descriptors for the adaptive gain.
        Svf sibBand, bodyBand, hiBand;
        OnePole sibEnv, bodyEnv, hiFast, hiSlow, inEnv, genEnv;
        std::array<double, kSubBlock> gain {};
    };
    void configureFilters() noexcept;

    ExciterParams params;
    std::array<Channel, kMaxChannels> ch {};
    HarmonicShaper::Settings sLow, sHigh, sRect, sOdd;
    double orderMix = 0.5, lastAdaptive = 1.0, corrA = 0.01;
    std::array<double, kMaxChannels> genDbSnapshot { -120.0, -120.0 }; // updated on control ticks only
};

} // namespace zygote::distort::dsp
