#pragma once

#include "DSP/Filters/Svf.h"
#include "DSP/Modules/ModuleBase.h"
#include "DSP/Nonlinear/HarmonicShaper.h"
#include "DSP/Nonlinear/CircuitModels.h"
#include "DSP/Nonlinear/TriodeWdf.h"

namespace zygote::distort::dsp
{
/** DRIVER engine: a cascaded gain-stage architecture (docs/DSP_MATHEMATICS.md 4.2).

        pre (mode voicing, feed-forward compression)
        -> [stage s: gain g_s -> curve (pre-gain bias, level-dependent bias) -> coupling high-pass
            -> bandwidth low-pass] x S (S = 1..4)
        -> optional flux stage (Transformer mode)
        -> tone network (low, presence, high, tilt) -> load response (low resonance, high roll-off)

    The drive is spread over the stages (g_s = g^(1/S) times the stage gain); interstage filters
    make the cascade frequency dependent (without them a cascade of smooth stages collapses into
    one curve, RESEARCH). Sag: a feed-forward envelope lowers every stage gain and shifts the
    bias (supply-sag-inspired compression). Mode names describe algorithmic behaviours, not
    emulations of specific circuits. Core depth K = 5 (four stages + flux stage). */
class DriverModule final : public ModuleBase
{
public:
    void setParameters (const DriverParams& p) noexcept;
    [[nodiscard]] int autoStages (double baseRate) const noexcept override { return autoStagesFor (params.mode, baseRate); }
    /** Crunch, Heavy and Extreme: about 4x 48 kHz; the cleaner voicings about 2x. */
    static int autoStagesFor (DriverMode m, double baseRate) noexcept;

protected:
    int coreDepth() const noexcept override { return zeroDelay ? 0 : 5; }
    void beginBlock (const double* const* io, int numChannels, int n, int stride, const ModuleControl& ctl) noexcept override;
    void pre (int ch, double* x, int nRate, int path) noexcept override;
    double core (int ch, double x, int i) noexcept override;
    void coreBlock (int channel, double* buf, int n) noexcept override;
    int coreDelayUsed() const noexcept override { return (zeroDelay || triode || powerAmp) ? 0 : stageCount + (fluxStage ? 1 : 0); }
    void applyZeroDelay() noexcept override
    {
        sStage.zeroDelay = zeroDelay;
        sFlux.zeroDelay = zeroDelay;
    }
    double coreLinearSample (int ch, double x, int i, int path) noexcept override;
    void post (int ch, double* x, int nRate, int path) noexcept override;
    void prepareModule() noexcept override;
    void resetModule() noexcept override;

private:
    static constexpr int kMaxStages = 4;

    /** Linear filters of one path: the main path and the two linear paths each have their own. */
    struct Filters
    {
        std::array<Svf, kMaxStages> couple {}, band {};
        std::array<double, kMaxStages> shX {}, shY {}, hpX {}, hpY {}; // triode stage linear model (linear paths)
        PowerAmpSag amp;                                                 // Power Amp: the main path's stage, or its linear loop
        Svf voicing, low, presence, high, loadBump, loadLp;
        TiltFilter tilt;
    };
    struct Channel
    {
        std::array<HarmonicShaper, kMaxStages> stage {};
        std::array<TriodeWdf, kMaxStages> tube {};      // Triode (WDF) mode
        HarmonicShaper fluxShaper;
        std::array<Filters, 3> path {};   // [0] main, [1] twin, [2] own
        EnvelopeFollower envelope, compEnv;
        double flux = 0.0, fluxResPrev = 0.0, fluxXPrev = 0.0, ctrlEnv = 0.0;
        std::array<double, kSubBlock> gStage {}, bStage {}, stageGain {}, compGain {};
    };

    struct ModeSpec
    {
        ShapeType curve;
        double asym, knee, bias, dynamicBias, bandwidthHz;
        FilterType voicing;
        double voicingHz, voicingDb;
        bool flux;
    };
    static ModeSpec specFor (DriverMode m) noexcept;
    void configureFilters() noexcept;

    DriverParams params;
    std::array<Channel, kMaxChannels> ch {};
    HarmonicShaper::Settings sStage, sFlux;
    ModeSpec spec {};
    int stageCount = 2;
    bool fluxStage = false;
    bool triode = false;
    bool powerAmp = false;
    double shB0 = 1.0, shB1 = 0.0, shA1 = 0.0, triHp = 0.999; // triode stage linear model coefficients
    static constexpr double kGridVolts = 1.5; // grid swing of a full-scale input at 0 dB drive
    double headroomLin = 1.0, fluxCoeff = 0.0, fluxPole = 0.0;
};

} // namespace zygote::distort::dsp
