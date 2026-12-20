#pragma once

#include "DSP/Filters/Svf.h"
#include "DSP/Modules/ModuleBase.h"
#include "DSP/Nonlinear/HarmonicShaper.h"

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

protected:
    int coreDepth() const noexcept override { return 5; }
    void beginBlock (double* const* io, int numChannels, int n, const ModuleControl& ctl) noexcept override;
    void pre (int ch, double* x, int n, bool twin) noexcept override;
    double core (int ch, double x, int i) noexcept override;
    void coreBlock (int channel, double* buf, int n) noexcept override;
    int coreDelayUsed() const noexcept override { return stageCount + (fluxStage ? 1 : 0); }
    void coreLinear (int ch, double* x, int n) noexcept override;
    bool twinOversampled() const noexcept override { return true; }
    double coreLinearSample (int ch, double x, int i) noexcept override;
    void post (int ch, double* x, int n, bool twin) noexcept override;
    void prepareModule() override;
    void resetModule() noexcept override;

private:
    static constexpr int kMaxStages = 4;

    struct Channel
    {
        std::array<HarmonicShaper, kMaxStages> stage {};
        HarmonicShaper fluxShaper;
        std::array<Svf, kMaxStages> couple {}, band {}, twinCouple {}, twinBand {};
        Svf voicing, twinVoicing;
        Svf low, presence, high, loadBump, loadLp, twinLow, twinPresence, twinHigh, twinLoadBump, twinLoadLp;
        TiltFilter tilt, twinTilt;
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
    double headroomLin = 1.0, fluxCoeff = 0.0, fluxPole = 0.0;
};

} // namespace zygote::distort::dsp
