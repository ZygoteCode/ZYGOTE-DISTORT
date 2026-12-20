#pragma once

#include "DSP/Filters/Svf.h"
#include "DSP/Modules/ModuleBase.h"
#include "DSP/Nonlinear/HarmonicShaper.h"

#include <vector>

namespace zygote::distort::dsp
{
/** DISTORTION engine: the creative and aggressive module (docs/DSP_MATHEMATICS.md 4.1).

    24 algorithms on one frame: memoryless curves of the HGE (with ADAA, exact even/odd control,
    pre-gain bias, threshold and pre/de-emphasis around the curve), quantisers, sample-rate
    reduction, ring and frequency modulation, a stabilised feedback shaper and a three-stage cascade
    with interstage filters. Common stages: envelope-dependent drive (Dynamics), drive reduction on
    transients (Transient Preserve), blend towards a hard knee (Density) and an output soft ceiling.
    Core depth K = 4 (three cascade stages + ceiling). */
class DistortionModule final : public ModuleBase
{
public:
    void setParameters (const DistortionParams& p) noexcept;

protected:
    int coreDepth() const noexcept override { return 4; }
    void beginBlock (double* const* io, int numChannels, int n, const ModuleControl& ctl) noexcept override;
    void pre (int ch, double* x, int n, bool twin) noexcept override;
    double core (int ch, double x, int i) noexcept override;
    void coreBlock (int channel, double* buf, int n) noexcept override;

    /** mu-law compressor / expander around the quantizer (Quantization type); |x| up to 4. */
    double compand (double x) const noexcept
    {
        const double a = std::min (std::abs (x), 4.0);
        return std::copysign (std::log1p (muLaw * a) * muNorm, x);
    }
    double expand (double y) const noexcept
    {
        // Limited to the compressor's range (|x| <= 4): driven staircase values beyond it would
        // otherwise grow exponentially.
        const double a = std::min (std::abs (y), std::log1p (muLaw * 4.0) * muNorm);
        return std::copysign (std::expm1 (a / muNorm) / muLaw, y);
    }
    bool companding = false;
    double muLaw = 128.0, muNorm = 1.0;
    int coreDelayUsed() const noexcept override;
    void coreLinear (int ch, double* x, int n) noexcept override;
    bool twinOversampled() const noexcept override;
    double coreLinearSample (int ch, double x, int i) noexcept override;
    void post (int ch, double* x, int n, bool twin) noexcept override;
    void prepareModule() override;
    void resetModule() noexcept override;

private:
    struct Channel
    {
        HarmonicShaper main, dense, ceiling, stage2, stage3, pre;
        TiltFilter emphasis, deEmphasis, twinEmphasis, twinDeEmphasis;
        Svf interHp1, interLp1, interHp2, interLp2;          // cascade, at the oversampled rate
        Svf twinHp1, twinLp1, twinHp2, twinLp2;              // the same filters for the twin, at fs
        Svf feedbackLp;
        double feedbackState = 0.0;
        std::vector<double> fmLine;
        int fmWrite = 0;
        std::vector<double> twinFmLine;
        int twinFmWrite = 0;
        double ringPhase = 0.0, srPhase = 0.0, srHeld = 0.0, srPrevHeld = 0.0, ctrlEnv = 0.0;
        EnvelopeFollower envelope;
        std::array<double, kSubBlock> g {}, b {}, gain {};
    };

    [[nodiscard]] bool isShaperType() const noexcept;
    [[nodiscard]] double fractionalRead (const std::vector<double>& line, int write, double delaySamples) const noexcept;

    DistortionParams params;
    std::array<Channel, kMaxChannels> ch {};
    HarmonicShaper::Settings sMain, sDense, sCeil, sStage, sPre;
    double thresholdLin = 1.0, ceilingLin = 2.0, emphasisDb = 0.0, densityMix = 0.0;
    bool ceilingOn = false, mirror = false;
    double feedbackNorm = 0.0;
    double fmBaseDelayS = 0.0005;
};

} // namespace zygote::distort::dsp
