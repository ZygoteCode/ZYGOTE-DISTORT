#pragma once

#include "DSP/Filters/Crossover.h"
#include "DSP/Modules/ModuleBase.h"
#include "DSP/Nonlinear/HarmonicShaper.h"

#include <cmath>
#include <vector>

namespace zygote::distort::dsp
{
/** SATURATOR engine: musical colouration and density (docs/DSP_MATHEMATICS.md 4.4).

    13 types on HGE curves with pre-gain bias, exact even/odd balance, an Amount that scales only
    the generated components, softness (blend towards an arctangent), density (blend towards a
    harder knee, or up to three stages), headroom, pre/de-emphasis, envelope-dependent drive and an
    optional deterministic noise floor. Structural types:
      Tape         emphasis around the curve, level-dependent drive, head-bump and HF-loss post EQ
                   (tape-inspired approximation)
      Tape Hysteresis  Jiles-Atherton magnetisation (RK4 per sample at the module rate), head bump,
                   HF loss, and wow and flutter (modulated delay, identical on the linear paths)
      Transformer  flux phi = leaky integral of the driven signal (unity at 100 Hz) saturates; the
                   residual returns through the inverse filter, so low frequencies saturate first
      FrequencyDependent  LR4 split at 600 Hz with separate low / high drive
      MultiStage   1-3 stages with interstage 20 Hz high-pass and 16 kHz low-pass
    Core depth K = 3. */
class SaturatorModule final : public ModuleBase
{
public:
    void setParameters (const SaturatorParams& p) noexcept;
    [[nodiscard]] int autoStages (double baseRate) const noexcept override { return autoStagesFor (params.type, baseRate); }
    /** Transformer saturation acts on the low frequencies: 1x. Everything else: about 2x 48 kHz. */
    static int autoStagesFor (SaturatorType t, double baseRate) noexcept;
    /** Core depth at the module rate: 3, plus the wow / flutter centre delay when active. */
    static int depthFor (SaturatorType t, bool wowFlutter, int stages, double baseRate, bool zero = false) noexcept
    {
        return (zero ? 0 : 3) + (t == SaturatorType::TapeHysteresis && wowFlutter ? wowCentre (stages, baseRate) : 0);
    }
    static int wowCentre (int stages, double baseRate) noexcept
    {
        return (int) std::lround (kWowCentreS * baseRate * (double) (1 << stages));
    }
    static constexpr double kWowCentreS = 0.0015;

protected:
    int coreDepth() const noexcept override { return configuredDepth; }
    int postDelay() const noexcept override { return wowOn ? wowDelay : 0; }
    int maxCoreDepth (double baseRate) const noexcept override { return 3 + wowCentre (Oversampler::kMaxStages, baseRate) + 8; }
    void allocateModule() override;
    void beginBlock (const double* const* io, int numChannels, int n, int stride, const ModuleControl& ctl) noexcept override;
    void pre (int ch, double* x, int nRate, int path) noexcept override;
    double core (int ch, double x, int i) noexcept override;
    void coreBlock (int channel, double* buf, int n) noexcept override;
    int coreDelayUsed() const noexcept override;
    void applyZeroDelay() noexcept override
    {
        for (auto* st : { &sMain, &sSoft, &sDense, &sStage })
            st->zeroDelay = zeroDelay;
    }
    double coreLinearSample (int ch, double x, int i, int path) noexcept override;
    void post (int ch, double* x, int nRate, int path) noexcept override;
    void prepareModule() noexcept override;
    void resetModule() noexcept override;

private:
    /** Linear-model states of one linear path (twin or own). */
    struct Linear
    {
        TiltFilter emphasis, deEmphasis;
        Svf tapeEmph, tapeDeEmph, headBump, hfLoss;
        Svf hp1, lp1, hp2, lp2;
        LinkwitzRiley split;
    };
    struct Channel
    {
        HarmonicShaper main, soft, dense, stage2, stage3, low, high;
        TiltFilter emphasis, deEmphasis;
        Svf tapeEmph, tapeDeEmph;
        Svf headBump, hfLoss;
        Svf interHp1, interLp1, interHp2, interLp2;
        LinkwitzRiley split;
        std::array<Linear, 2> lin {};
        double flux = 0.0, residualPrev = 0.0, xPrev = 0.0, ctrlEnv = 0.0;
        EnvelopeFollower envelope;
        std::uint32_t noiseState = 0x9E3779B9u;
        Svf noiseLp;
        double magnet = 0.0, hPrev = 0.0;               // Jiles-Atherton state
        std::array<std::vector<double>, 3> wowLine {}; // main, twin, own
        std::array<int, 3> wowWrite {};
        std::array<double, kSubBlock> g {}, b {}, gain {}, gainLow {}, gainHigh {};
    };

    void configureFilters() noexcept;
    [[nodiscard]] double hysteresisSlope (double h, double m, int direction) const noexcept;
    double hysteresis (Channel& s, double h) noexcept;
    /** Recorded magnetisation: AC bias drives the tape towards the anhysteretic curve; the Bias
        control sets how far (under-biased tape keeps more of the hysteretic, gritty response). */
    double tapeOutput (Channel& s, double h) noexcept;
    void calibrateHysteresis() noexcept;

    SaturatorParams params;
    std::array<Channel, kMaxChannels> ch {};
    HarmonicShaper::Settings sMain, sSoft, sDense, sStage;
    double thresholdLin = 1.0, softMix = 0.0, denseMix = 0.0, residualScale = 1.0;
    double beta0 = 0.0, dynBias = 0.0, driveScale = 1.0, dyn = 0.0;
    int stagesUsed = 1;
    double fluxCoeff = 0.0, fluxPole = 0.0;
    double noiseLin = 0.0, noiseRateScale = 1.0;
    double lastFs = 0.0, lastOs = 0.0;
    // Tape Hysteresis (normalised Jiles-Atherton: Ms = 1)
    double jaA = 0.063, jaK = 0.08, jaC = 0.17, jaAlpha = 1.6e-3, hScale = 0.2, outScale = 1.0, biasBlend = 0.9;
    int configuredDepth = 3, wowDelay = 0;
    bool wowOn = false;
    std::array<double, kSubBlock> wowSamples {};
    double wowPhase[4] {};
};

} // namespace zygote::distort::dsp
