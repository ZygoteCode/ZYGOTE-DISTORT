#pragma once

#include "DSP/Core/DelayLine.h"
#include "DSP/Core/Smoothing.h"
#include "DSP/Engine/EngineParams.h"
#include "DSP/Oversampling/Oversampler.h"

#include <array>

namespace zygote::distort::dsp
{
inline constexpr int kSubBlock = 32;     // control interval and maximum module block (samples)
inline constexpr int kMaxChannels = 2;

/** Per-sub-block control from ZHIA (docs/DSP_MATHEMATICS.md 5): drive modulation from the dynamic
    evolution, transient integrity and budget controllers, already summed in dB. */
struct ModuleControl
{
    using Lane = std::array<double, kSubBlock>;
    std::array<Lane, kMaxChannels> driveOffsetDb {}; // per channel and sample
    std::array<Lane, kMaxChannels> transient {};     // per channel and sample, 0..1
    std::array<double, kMaxChannels> channelDriveDb {};
    std::array<double, kMaxChannels> channelBias {};
    double excitation = 1.0;                         // adaptive excitation gain (exciter)
    bool controlTick = true;                         // sub-block starts on a 32-sample boundary
};

/** Common frame of the four engines.

    Signal path of one channel (base rate fs, oversampling factor F = 2^S):
        input gain -> pre (linear, fs) -> up F -> core (nonlinear, F fs) -> pad -> down F -> post (linear, fs)
        -> output gain -> module mix with the input delayed by the module latency
    The core of every module has a fixed maximum depth K (number of one-sample shaper delays in
    series at F fs); the pad delay brings it to ceil(K / F) F samples, so the module latency is the
    integer L = L_os(F) + ceil(K / F) whatever the selected algorithm.

    Linear reference ("twin", docs/DSP_MATHEMATICS.md 5.6): processLinear() applies to another
    signal the small-signal linear response of the same path (pre and post filters with their own
    states, the core's per-sample small-signal gain and LTI filters, the same delay). The
    difference between a module's output and the twin of its input is what the nonlinearity
    added: harmonics, intermodulation, gain change and the residual alias. */
class ModuleBase
{
public:
    virtual ~ModuleBase() = default;

    void prepare (double sampleRate);
    virtual void reset();

    /** Oversampling: stages 0..5. Resets the states (structural change). */
    void configureOversampling (int stages, OversamplingQuality quality);
    [[nodiscard]] int getStages() const noexcept { return stages; }
    [[nodiscard]] int getLatency() const noexcept { return latency; }
    /** Latency the module would have with these settings (for planning structural changes). */
    [[nodiscard]] int latencyFor (int st, OversamplingQuality q) const noexcept;

    /** Applies the common parameters (gains, mix, bypass, target); smoothing is internal. */
    void setCommon (const ModuleCommonParams& p, double globalDriveDb, bool soloBypass) noexcept;
    /** Global shaping options: ADAA on/off and drive compensation k (HarmonicShaper). */
    void setShaping (bool adaa, double driveCompensation) noexcept
    {
        antialias = adaa;
        compensation = clamp01 (driveCompensation);
    }

    /** In-place processing of n <= kSubBlock samples of numChannels channels. */
    void process (double* const* io, int numChannels, int n, const ModuleControl& ctl) noexcept;
    /** In-place linear reference of the same sub-block (call after process()). */
    void processLinear (double* const* io, int numChannels, int n) noexcept;
    /** The module is not used in this band: both paths are only delayed by the module latency. */
    void passThrough (double* const* wet, double* const* twin, int numChannels, int n) noexcept;

    /** Mean output/input power ratio of the last sub-block (activity meter), linear. */
    [[nodiscard]] double activity() const noexcept { return activityRatio; }

protected:
    /** Maximum number of one-sample (oversampled-rate) delays in series in the core. */
    virtual int coreDepth() const noexcept = 0;
    /** Called once per sub-block before the channels are processed (io = module input, before
        the input gain, whose per-sample values are in inLane): fill per-sample settings. */
    virtual void beginBlock (double* const* io, int numChannels, int n, const ModuleControl& ctl) noexcept = 0;
    /** Linear processing before oversampling (fs). Twin variant uses separate states. */
    virtual void pre (int ch, double* x, int n, bool twin) noexcept = 0;
    /** Nonlinear core, one sample at F fs; `i` is the base-rate sample index in the sub-block.
        Must return its output delayed by exactly coreDelayUsed() samples. */
    virtual double core (int ch, double x, int i) noexcept = 0;
    /** The core over a whole sub-block at F fs (n base samples, n F values in place). Modules
        override it with a loop that calls their core() non-virtually (one virtual call per block). */
    virtual void coreBlock (int channel, double* buf, int n) noexcept
    {
        for (int i = 0, j = 0; i < n; ++i)
            for (int k = 0; k < factor; ++k, ++j)
                buf[j] = core (channel, buf[j], i);
    }
    virtual int coreDelayUsed() const noexcept = 0;
    /** Small-signal LTI model of the core at fs (twin), applied in place. */
    virtual void coreLinear (int ch, double* x, int n) noexcept = 0;
    /** True when the core contains linear filters running at the oversampled rate: the twin is
        then computed through the same oversampling, with coreLinearSample() at F fs, because a
        TPT filter at fs and the same filter at F fs differ towards the base Nyquist frequency. */
    virtual bool twinOversampled() const noexcept { return false; }
    /** Small-signal model of the core for one oversampled sample (zero delay; see above). */
    virtual double coreLinearSample (int, double x, int) noexcept { return x; }
    /** Linear processing after oversampling (fs). */
    virtual void post (int ch, double* x, int n, bool twin) noexcept = 0;
    virtual void prepareModule() = 0;
    virtual void resetModule() noexcept = 0;

    double fs = 48000.0;
    double osRate = 48000.0;  // F fs
    int stages = 0;
    int factor = 1;
    OversamplingQuality quality = OversamplingQuality::High;

    // Per-channel, per-sample drive after every modulation, filled by the base class.
    std::array<std::array<double, kSubBlock>, kMaxChannels> driveDb {};
    std::array<std::array<double, kSubBlock>, kMaxChannels> driveLin {};
    ModuleCommonParams common;
    double globalDrive = 0.0;
    bool soloBypassed = false;
    std::array<bool, kMaxChannels> channelActive { true, true };
    std::array<double, kMaxChannels> chDriveDb {}, chBias {};
    std::array<double, kSubBlock> inLane {};
    bool antialias = true;
    double compensation = 0.5;

private:
    void updateLatency() noexcept;

    std::array<Oversampler, kMaxChannels> os {}, twinOs {};
    std::array<DelayLine, kMaxChannels> padDelay {}, twinPadDelay {}, dryDelay {}, twinDryDelay {}, twinCoreDelay {};
    SmoothedValue inGain, outGain, wet, drive;
    std::array<double, kSubBlock> outLane {}, wetLane {};
    std::array<double, kSubBlock> scratch {}, dryScratch {};
    int latency = 0;
    double activityRatio = 1.0, activityIn = 0.0, activityOut = 0.0;
    std::array<double, kMaxChannels> lastDriveDb { 1.0e9, 1.0e9 }, lastDriveLin { 1.0, 1.0 };
};

} // namespace zygote::distort::dsp
