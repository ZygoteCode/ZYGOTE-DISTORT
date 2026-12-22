#pragma once

#include "DSP/Core/Fft.h"
#include "DSP/Filters/Svf.h"
#include "DSP/Modules/ModuleBase.h"
#include "DSP/Nonlinear/CircuitModels.h"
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
    [[nodiscard]] int autoStages (double baseRate) const noexcept override;
    /** Oversampling the algorithm asks for at 48 kHz (stages): 0 for the algorithms whose aliasing
        is the effect (bit and sample-rate reduction), 2 (4x) for hard and folding curves, 1 (2x) else. */
    static int autoStagesAt48k (DistortionType t) noexcept;
    static int autoStagesFor (DistortionType t, double baseRate) noexcept;
    /** Core depth of an algorithm at the module rate: 4, or the STFT frame (+ margin) for FFT Spectral. */
    static int depthFor (DistortionType t, bool zero = false) noexcept
    {
        return t == DistortionType::FftSpectral ? kSpectralDepth : (zero ? 0 : 4);
    }

    static constexpr int kSpectralFrame = 1024; // STFT frame (latency), hop = frame / 4
    static constexpr int kSpectralDepth = kSpectralFrame + 4;

protected:
    int coreDepth() const noexcept override { return configuredDepth; }
    int maxCoreDepth (double) const noexcept override { return kSpectralDepth + 8; }
    void beginBlock (const double* const* io, int numChannels, int n, int stride, const ModuleControl& ctl) noexcept override;
    void pre (int ch, double* x, int nRate, int path) noexcept override;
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
    void applyZeroDelay() noexcept override;
    double coreLinearSample (int ch, double x, int i, int path) noexcept override;
    void post (int ch, double* x, int nRate, int path) noexcept override;
    void allocateModule() override;
    void prepareModule() noexcept override;
    void resetModule() noexcept override;

private:
    /** Linear-model states of one linear path (twin or own). */
    struct Linear
    {
        TiltFilter emphasis, deEmphasis;
        Svf hp1, lp1, hp2, lp2;
        std::vector<double> fmLine;
        int fmWrite = 0;
        DiodeClipperWdf diode;   // linear counterparts of the circuit models
        OpAmpClipperWdf opamp;
        TransistorFuzz fuzz;
    };
    /** Short-time Fourier transform of one channel (Hann analysis and synthesis, 75 % overlap):
        the output is the input frame-processed and exactly kSpectralFrame samples late. */
    struct Stft
    {
        std::vector<double> in, acc, frame;
        std::vector<Fft::Complex> spec, scratch;
        std::vector<double> mag, mag2, phase;
        int write = 0, hopCount = 0;
        std::uint32_t noise = 0x2545F491u;
    };
    struct Channel
    {
        HarmonicShaper main, dense, ceiling, stage2, stage3, pre;
        Stft stft;
        double chebEnv = 0.0;
        DiodeClipperWdf diode;
        OpAmpClipperWdf opamp;
        TransistorFuzz fuzz;
        TiltFilter emphasis, deEmphasis;
        Svf interHp1, interLp1, interHp2, interLp2;          // cascade, at the module rate
        Svf feedbackLp;
        double feedbackState = 0.0;
        std::vector<double> fmLine;
        int fmWrite = 0;
        std::array<Linear, 2> lin {};
        double ringPhase = 0.0, srPhase = 0.0, srHeld = 0.0, srPrevHeld = 0.0, ctrlEnv = 0.0;
        EnvelopeFollower envelope;
        std::array<double, kSubBlock> g {}, b {}, gain {};
    };

    [[nodiscard]] bool isShaperType() const noexcept;
    [[nodiscard]] bool isCircuitType() const noexcept
    {
        return params.type == DistortionType::DiodeClipper || params.type == DistortionType::OpAmpClipper
               || params.type == DistortionType::TransistorFuzz;
    }
    void configureCircuits() noexcept;
    [[nodiscard]] bool spectralActive() const noexcept
    {
        return params.type == DistortionType::FftSpectral && configuredDepth >= kSpectralDepth;
    }
    double spectralSample (Channel& s, double x, double g) noexcept;
    void processSpectralFrame (Stft& st, double g) noexcept;
    [[nodiscard]] double fractionalRead (const std::vector<double>& line, int write, double delaySamples) const noexcept;

    DistortionParams params;
    std::array<Channel, kMaxChannels> ch {};
    HarmonicShaper::Settings sMain, sDense, sCeil, sStage, sPre;
    double thresholdLin = 1.0, ceilingLin = 2.0, emphasisDb = 0.0, densityMix = 0.0;
    bool ceilingOn = false, mirror = false;
    double feedbackNorm = 0.0;
    double fmBaseDelayS = 0.0005;
    int configuredDepth = 4;     // fixed when the stages are set (the group's latency accounting)
    Fft spectralFft;
    std::vector<double> window;
    double chebAttack = 0.0, chebRelease = 0.0;
    DistortionType circuitType = DistortionType::Count;
    double circuitShape = -1.0, circuitSymmetry = -2.0, circuitBias = -2.0, circuitRate = 0.0;
};

} // namespace zygote::distort::dsp
