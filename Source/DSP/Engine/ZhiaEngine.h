#pragma once

#include "DSP/Core/DelayLine.h"
#include "DSP/Core/Smoothing.h"
#include "DSP/Engine/EngineParams.h"
#include "DSP/Filters/Crossover.h"
#include "DSP/Filters/EqChain.h"
#include "DSP/Modules/DistortionModule.h"
#include "DSP/Modules/DriverModule.h"
#include "DSP/Modules/ExciterModule.h"
#include "DSP/Modules/SaturatorModule.h"
#include "DSP/ZHIA/Zhia.h"

#include <array>
#include <cstdint>

namespace zygote::distort::dsp
{
/** Block summary for meters and the verification display (plain data, filled by process()). */
struct EngineMeters
{
    float inPeak[2] {}, outPeak[2] {};
    float inRmsDb = -120.0f, outRmsDb = -120.0f;
    float inLufsM = -120.0f, outLufsM = -120.0f, inLufsS = -120.0f, outLufsS = -120.0f;
    float crestInDb = 0.0f, crestOutDb = 0.0f;
    float correlation = 1.0f;
    float dcOut = 0.0f;
    float harmonicRatioDb = -120.0f;   // generated components / linear reference, last call (capped at +60 dB)
    float generatedDb = -120.0f;       // the same averaged over 200 ms (as the budget), for display
    double generatedEnergy = 0.0, referenceEnergy = 0.0; // sums over channels and samples of the last process() call
    float budgetReductionDb = 0.0f, budgetTrimDb = 0.0f, budgetRatioDb = -120.0f; // drive reduction, trim of d, weighted ratio after trim
    float conflictGainDb[4] {}, conflictExcessDb[4] {};
    float moduleActivityDb[4] {};
    float transient = 0.0f;
    float autoGainDb = 0.0f;
    float exciterAdaptive = 1.0f;
    float centroidHz = 0.0f, flatness = 0.0f, flux = 0.0f;
    int latency = 0;
    bool fading = false;
};

/** ZHIA engine: the whole plugin signal path, independent of JUCE (docs/ARCHITECTURE.md).

    input gain -> stereo domain (L/R or M/S) -> analysis (HAE) -> pre-EQ -> band split (1-8 LR
    bands, all-pass compensated) -> per band: routing graph of the four modules (serial, parallel
    or two lanes) with its linear reference -> band mix/gain/solo/mute/bypass -> sum -> post-EQ
    -> generated components d = y - r -> conflict management (SCM) -> harmonic EQ -> low preserve
    -> harmonics amount -> decode -> dry/wet with the aligned dry, monitor modes -> auto gain (BS.1770)
    -> output gain -> soft ceiling -> bypass.

    Real-time contract: all memory is allocated in prepare(); process() splits the host block into
    sub-blocks of at most 32 samples aligned to a global sample counter, so the output does not
    depend on the host block size; structural changes (module enable, routing topology, order,
    lanes, oversampling, band count, stereo mode) are applied between a 5 ms fade-out and a 5 ms
    fade-in and change the reported latency. */
class ZhiaEngine
{
public:
    static constexpr int kMaxBands = MultibandSplitter::kMaxBands;

    /** Optional stereo analysis taps written by process() (for the spectrum display): input after
        the input gain, final output, and the generated components ([0] left, [1] right; with one
        channel both get the same signal). Each non-null pointer must hold numSamples. */
    struct Tap
    {
        std::array<float*, 2> input {}, output {}, generated {};
    };

    ZhiaEngine();
    void prepare (double sampleRate, int maxBlockSize, int numChannels);
    void reset() noexcept;
    void setParameters (const EngineParams& p) noexcept;
    void process (float* const* io, int numChannels, int numSamples, const Tap* tap = nullptr) noexcept;

    [[nodiscard]] int getLatencySamples() const noexcept { return latency; }
    [[nodiscard]] const EngineMeters& getMeters() const noexcept { return meters; }
    [[nodiscard]] const EngineParams& getParameters() const noexcept { return params; }
    /** Latency the engine will report for a parameter set (planning, e.g. for the host). */
    [[nodiscard]] int latencyFor (const EngineParams& p) const noexcept;
    /** Oversampling stages actually used for a module (resolves Auto). */
    [[nodiscard]] int stagesFor (ModuleId m, int choice) const noexcept;

private:
    struct Config
    {
        Topology topology = Topology::Serial;
        std::array<ModuleId, kNumModules> order {};
        std::array<int, kNumModules> lane {};
        std::array<bool, kNumModules> enabled {};
        std::array<int, kNumModules> stages {};
        int quality = 0;
        int bands = 1;
        int crossoverOrder = 4;
        StereoMode stereo = StereoMode::Stereo;
        bool operator== (const Config&) const = default;
    };

    struct Band
    {
        DistortionModule distortion;
        DriverModule driver;
        ExciterModule exciter;
        SaturatorModule saturator;
        std::array<ModuleBase*, kNumModules> module {};
        std::array<std::array<DelayLine, kMaxChannels>, kNumModules> padW {}, padT {};
        std::array<std::array<DelayLine, kMaxChannels>, 2> laneW {}, laneT {};
        std::array<DelayLine, kMaxChannels> dry {};
        SmoothedValue mix, out, gate;
    };

    Config configFor (const EngineParams& p) const noexcept;
    void applyConfig (const Config& c) noexcept;
    int chainLatency (const Config& c) const noexcept;
    void processSubBlock (const float* const* in, float* const* out, int offset, int n, int numChannels, const Tap* tap) noexcept;
    void runBand (int b, double* const* w, double* const* t, int C, int n, const ModuleControl& ctl) noexcept;
    void updateModuleParameters() noexcept;

    double fs = 48000.0;
    int preparedChannels = 2;
    bool prepared = false;
    EngineParams params;
    Config current, pending;
    bool pendingChange = false;
    int latency = 1, chain = 0;

    std::array<Band, kMaxBands> bands;
    std::array<MultibandSplitter, kMaxChannels> splitter {};
    std::array<double, 7> appliedCrossover {};
    std::array<EqChain, kMaxChannels> preEq {}, postEqY {}, postEqR {};
    std::array<TiltFilter, kMaxChannels> harmTilt {};
    std::array<Svf, kMaxChannels> harmLowCut {}, harmHighCut {};
    std::array<ButterworthFilter, kMaxChannels> lowPreserve {};
    HarmonicEqParams appliedHarmEq {};
    double appliedLowPreserve = -1.0;
    std::array<DelayLine, kMaxChannels> dryMix {}, dryBypass {}, transientDelay {};
    std::array<TransientDetector, kMaxChannels> transient {};
    SpectralDescriptors descriptors;
    LoudnessMeter loudIn, loudOut, loudFinal;
    BudgetController budget;
    ConflictManager conflict;
    std::array<HarmonicShaper, kMaxChannels> ceiling {};
    double ceilingLimit = 1000.0;
    HarmonicShaper::Settings ceilingSettings {};

    SmoothedValue inGain, outGain, mixSm, harmonicsSm, autoGainSm;
    double bypassFade = 0.0, bypassStep = 0.0;
    double structFade = 1.0, structStep = 0.0;
    int structState = 0; // 0 steady, -1 fading out, +1 fading in
    std::uint64_t sampleCounter = 0;

    // Last parameter copies handed to the modules (re-sent only when they change).
    DistortionParams lastDist {};
    DriverParams lastDrv {};
    ExciterParams lastExc {};
    SaturatorParams lastSat {};
    bool lastAntialias = true;
    double lastComp = -1.0;
    bool forceModuleUpdate = true;

    EngineMeters meters;
    double blockInSq = 0.0, blockOutSq = 0.0, blockLR = 0.0, blockLL = 0.0, blockRR = 0.0, blockDc = 0.0;
    double blockInPeak = 0.0, blockOutPeak = 0.0, blockGenSq = 0.0, blockRefSq = 0.0, blockTransient = 0.0;
    int blockSamples = 0;
};

} // namespace zygote::distort::dsp
