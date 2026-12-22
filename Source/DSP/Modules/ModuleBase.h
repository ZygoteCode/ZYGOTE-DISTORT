#pragma once

#include "DSP/Core/DelayLine.h"
#include "DSP/Core/Smoothing.h"
#include "DSP/Engine/EngineParams.h"
#include "DSP/Oversampling/Oversampler.h"

#include <array>

namespace zygote::distort::dsp
{
inline constexpr int kSubBlock = 32;     // control interval and maximum module block (base-rate samples)
inline constexpr int kMaxChannels = 2;
inline constexpr int kMaxFactor = 1 << Oversampler::kMaxStages;

/** Per-sub-block control from ZHIA (docs/DSP_MATHEMATICS.md 5): drive modulation from the dynamic
    evolution, transient integrity, modulation and budget controllers, already summed in dB. */
struct ModuleControl
{
    using Lane = std::array<double, kSubBlock>;
    std::array<Lane, kMaxChannels> driveOffsetDb {}; // per channel and base-rate sample
    std::array<Lane, kMaxChannels> transient {};     // per channel and base-rate sample, 0..1
    std::array<double, kMaxChannels> channelDriveDb {};
    std::array<double, kMaxChannels> channelBias {};
    double excitation = 1.0;                         // adaptive excitation gain (exciter)
    bool controlTick = true;                         // sub-block starts on a 32-sample boundary
};

/** Linear paths of processLinear(): the twin of the chain (fed by the chain's linear reference)
    and the module's own linear response to its actual input (per-module harmonics). */
inline constexpr int kTwinPath = 0;
inline constexpr int kOwnPath = 1;
inline constexpr int kMainPath = -1;

/** Common frame of the four engines.

    A module runs at the rate R = F fs chosen by the engine's ModuleGroup (F = 2^S, S = 0..5): the
    group upsamples once for all of its consecutive modules and downsamples once at its end, so a
    module never resamples by itself. Signal path of one channel, all at R:
        input gain -> pre (linear) -> core (nonlinear) -> pad -> post (linear)
        -> output gain -> module mix with the input delayed by the module latency
    The core has a fixed maximum depth K (one-sample shaper delays in series); the pad brings every
    algorithm to K, so the module latency is exactly K samples at R whatever the algorithm.

    Linear reference ("twin", docs/DSP_MATHEMATICS.md 5): processLinear() applies to another signal
    the small-signal linear response of the same path (pre and post filters with their own states,
    the core's per-sample small-signal gain and LTI filters, the same delay), at the same rate. Two
    independent linear paths exist: kTwinPath (the chain's reference) and kOwnPath (the module's
    linear response to its own input, from which the engine gets this module's generated part). */
class ModuleBase
{
public:
    virtual ~ModuleBase() = default;

    /** One-time preparation for the base rate fs: allocates everything for every factor. */
    void prepare (double baseRate);
    virtual void reset();

    /** Runs the module at fs * 2^stages from now on (no allocation; resets the states). */
    void setStages (int stages) noexcept;
    [[nodiscard]] int getStages() const noexcept { return stages; }
    [[nodiscard]] int getFactor() const noexcept { return factor; }
    /** Latency in samples at the module's rate (the core depth K). */
    [[nodiscard]] int latencyAtRate() const noexcept { return coreDepth(); }
    /** Oversampling stages the current algorithm asks for with the Auto setting at base rate fs. */
    [[nodiscard]] virtual int autoStages (double baseRate) const noexcept = 0;

    /** Applies the common parameters (gains, mix, bypass, target); smoothing is internal. */
    void setCommon (const ModuleCommonParams& p, double globalDriveDb, bool soloBypass) noexcept;
    [[nodiscard]] const ModuleCommonParams& getCommon() const noexcept { return common; }
    /** Global shaping options: ADAA on/off and drive compensation k (HarmonicShaper). */
    void setShaping (bool adaa, double driveCompensation, int order = 1) noexcept
    {
        antialias = adaa;
        adaaOrder = order;
        compensation = clamp01 (driveCompensation);
    }

    /** Zero Latency mode: no fixed core padding and shapers without delay (HarmonicShaper
        zeroDelay); takes effect for the latency at the next setStages(). */
    void setZeroLatency (bool on) noexcept
    {
        zeroDelay = on;
        applyZeroDelay();
    }
    [[nodiscard]] bool isZeroLatency() const noexcept { return zeroDelay; }

    /** In place: io holds n * factor samples at the module rate (n <= kSubBlock base samples). */
    void process (double* const* io, int numChannels, int n, const ModuleControl& ctl) noexcept;
    /** In place linear reference of the same sub-block (call after process()); path kTwinPath or kOwnPath. */
    void processLinear (double* const* io, int numChannels, int n, int path) noexcept;
    /** Pure delay of the module latency on one path (kMainPath, kTwinPath, kOwnPath). */
    void passThrough (double* const* io, int numChannels, int n, int path) noexcept;
    /** True when the module output is its delayed input and stays so (bypass, solo-bypassed or mix 0,
        fully faded): the engine can pass it through instead of processing it. */
    [[nodiscard]] bool isQuiet() const noexcept { return wet.target <= 0.0 && wet.current <= 1.0e-9; }

    /** Output/input power ratio (latency-aligned, ~300 ms average), linear. */
    [[nodiscard]] double activity() const noexcept { return activityRatio; }

protected:
    /** Maximum number of one-sample delays in series in the core (the module latency at its rate). */
    virtual int coreDepth() const noexcept = 0;
    /** Once per sub-block before the channels are processed. io is at the module rate; the
        base-rate view is io[c][i * stride] (stride = factor), before the input gain (inLane[i]). */
    virtual void beginBlock (const double* const* io, int numChannels, int n, int stride, const ModuleControl& ctl) noexcept = 0;
    /** Linear processing before the core, nRate samples at the module rate; path kMainPath,
        kTwinPath or kOwnPath (each with its own filter states). Base-rate lane index: j >> stages. */
    virtual void pre (int ch, double* x, int nRate, int path) noexcept = 0;
    /** Nonlinear core, one sample at the module rate; `i` is the base-rate index in the sub-block.
        Must return its output delayed by exactly coreDelayUsed() samples. */
    virtual double core (int ch, double x, int i) noexcept = 0;
    /** The core over a whole sub-block (n base samples, n * factor values in place). Modules
        override it with a loop that calls their core() non-virtually (one virtual call per block). */
    virtual void coreBlock (int channel, double* buf, int n) noexcept
    {
        for (int i = 0, j = 0; i < n; ++i)
            for (int k = 0; k < factor; ++k, ++j)
                buf[j] = core (channel, buf[j], i);
    }
    virtual int coreDelayUsed() const noexcept = 0;
    /** Delay that post() adds on every path (the same on the linear paths), part of coreDepth(). */
    virtual int postDelay() const noexcept { return 0; }
    /** Largest coreDepth() the module can need at base rate fs (sizes the alignment delays). */
    virtual int maxCoreDepth (double) const noexcept { return 16; }
    /** Small-signal model of the core for one sample at the module rate (zero delay) on a linear path. */
    virtual double coreLinearSample (int ch, double x, int i, int path) noexcept = 0;
    /** Linear processing after the core, nRate samples at the module rate. */
    virtual void post (int ch, double* x, int nRate, int path) noexcept = 0;
    /** One-time allocations, sized for the highest rate fs * kMaxFactor. */
    virtual void allocateModule() {}
    /** Rate-dependent set-up after every rate change (fs and osRate set; must not allocate). */
    virtual void prepareModule() noexcept = 0;
    virtual void resetModule() noexcept = 0;

    double fs = 48000.0;      // base rate
    double osRate = 48000.0;  // module rate F fs
    int stages = 0;
    int factor = 1;

    // Per-channel, per-base-sample drive after every modulation, filled by the base class.
    std::array<std::array<double, kSubBlock>, kMaxChannels> driveDb {};
    std::array<std::array<double, kSubBlock>, kMaxChannels> driveLin {};
    ModuleCommonParams common;
    double globalDrive = 0.0;
    bool soloBypassed = false;
    std::array<bool, kMaxChannels> channelActive { true, true };
    std::array<double, kMaxChannels> chDriveDb {}, chBias {};
    std::array<double, kSubBlock> inLane {};
    bool antialias = true;
    int adaaOrder = 1;
    double compensation = 0.5;
    bool zeroDelay = false;
    /** Copies zeroDelay into the module's shaper settings (also at the end of setParameters). */
    virtual void applyZeroDelay() noexcept {}

private:
    void updateDelays() noexcept;

    std::array<DelayLine, kMaxChannels> padDelay {}, dryDelay {};
    std::array<std::array<DelayLine, kMaxChannels>, 2> linPad {}, linDry {};
    SmoothedValue inGain, outGain, wet, drive;
    std::array<double, kSubBlock> outLane {}, wetLane {};
    std::array<double, kSubBlock * kMaxFactor> scratch {}, dryScratch {};
    double activityRatio = 1.0, activityIn = 0.0, activityOut = 0.0;
    std::array<double, kMaxChannels> lastDriveDb { 1.0e9, 1.0e9 }, lastDriveLin { 1.0, 1.0 };
};

} // namespace zygote::distort::dsp
