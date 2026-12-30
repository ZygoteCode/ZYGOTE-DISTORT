#include "DSP/Engine/ZhiaEngine.h"

#include "DSP/Core/Denormals.h"

#include <algorithm>
#include <cstring>
#include <limits>
#include <thread>

namespace zygote::distort::dsp
{
namespace
{
    constexpr int kBandDelayCapacity = 1024;     // band and lane alignment (base samples)
    constexpr int kSlotDelayCapacity = 8192;     // dry and transient alignment of a slot
    constexpr double kGainTauS = 0.010;
    constexpr double kPreRollExtraS = 0.010;
    constexpr double kCrossfadeS = 0.020;

    struct TieSpec
    {
        double attackDb, sustainDb, dryBlend, punch;
    };
    TieSpec tieFor (TransientMode m) noexcept
    {
        switch (m)
        {
            case TransientMode::Preserve:   return { -12.0, 0.0, 0.6, 0.0 };
            case TransientMode::Balanced:   return { -6.0, 0.0, 0.3, 0.0 };
            case TransientMode::Punch:      return { -6.0, 0.0, 0.0, 0.41 };   // up to +3 dB on transients
            case TransientMode::Aggressive: return { 4.0, 0.0, 0.0, 0.0 };
            case TransientMode::Destroy:    return { 9.0, 3.0, 0.0, 0.0 };
            default:                        return { 0.0, 0.0, 0.0, 0.0 };
        }
    }

    bool isMidSideDomain (StereoMode s) noexcept
    {
        return s == StereoMode::MidSide || s == StereoMode::MidOnly || s == StereoMode::SideOnly;
    }

    const ModuleCommonParams& commonOf (const EngineParams& p, int m) noexcept
    {
        switch ((ModuleId) m)
        {
            case ModuleId::Distortion: return p.distortion.common;
            case ModuleId::Driver:     return p.driver.common;
            case ModuleId::Exciter:    return p.exciter.common;
            default:                   return p.saturator.common;
        }
    }

    /** Oversampling the module's current algorithm asks for with Auto. */
    int autoStagesOf (const EngineParams& p, ModuleId m, double fs) noexcept
    {
        switch (m)
        {
            case ModuleId::Distortion: return DistortionModule::autoStagesFor (p.distortion.type, fs);
            case ModuleId::Driver:     return DriverModule::autoStagesFor (p.driver.mode, fs);
            case ModuleId::Exciter:    return ExciterModule::autoStagesFor (fs);
            default:                   return SaturatorModule::autoStagesFor (p.saturator.type, fs);
        }
    }

    /** Core depth (latency at the module rate) of a module with these parameters (must match the
        module's coreDepth() once configured with the same parameters and stages). */
    int depthOf (const EngineParams& p, ModuleId m, int stages, double fs, bool zero) noexcept
    {
        switch (m)
        {
            case ModuleId::Distortion: return DistortionModule::depthFor (p.distortion.type, zero);
            case ModuleId::Driver:     return zero ? 0 : 5;
            case ModuleId::Exciter:    return zero ? 0 : 2;
            default:
                return SaturatorModule::depthFor (p.saturator.type, p.saturator.wow > 0.0 || p.saturator.flutter > 0.0, stages, fs, zero);
        }
    }

    /** Delay of the output ceiling (one sample; none in Zero Latency mode). */
    int outputDelay (bool zero) noexcept { return zero ? 0 : 1; }

    /** Sorted crossover frequencies, at least 10 % apart, inside (20 Hz, 0.45 fs). */
    std::array<double, 7> sanitisedCrossovers (const EngineParams& p, double fs) noexcept
    {
        std::array<double, 7> f {};
        double lo = 20.0;
        for (int k = 0; k < 7; ++k)
        {
            f[(std::size_t) k] = std::clamp (p.crossoverHz[(std::size_t) k], lo * 1.1, 0.45 * fs);
            lo = f[(std::size_t) k];
        }
        return f;
    }

    /** Oversampling a band needs at most (Auto): its harmonics up to the 10th stay below the
        Nyquist frequency of the module rate. The top band has no limit. */
    int bandLimitStages (const EngineParams& p, int band, double fs) noexcept
    {
        const int bands = std::clamp (p.bands, 1, MultibandSplitter::kMaxBands);
        if (band >= bands - 1)
            return Oversampler::kMaxStages;
        const double upper = sanitisedCrossovers (p, fs)[(std::size_t) band];
        const double need = upper * 10.0 / (0.5 * fs);
        int st = 0;
        while ((double) (1 << st) < need && st < Oversampler::kMaxStages)
            ++st;
        return st;
    }

    /** Group layout of one band (shared by the latency planning and the configuration). */
    struct GroupSpec
    {
        int count = 0;
        std::array<ModuleId, kNumModules> ids {};
        int stages = 0;
        bool parallel = false;
        int lane = 0;
        int latency = 0;
    };
    struct BandPlan
    {
        int count = 0;
        std::array<GroupSpec, kNumModules> group {};
        std::array<int, 2> laneLatency {};
        int latency = 0;
        int parallelCount = 0;
    };

    template <typename CfgT>
    BandPlan planBand (const CfgT& c, const EngineParams& p, int b) noexcept
    {
        BandPlan plan;
        const auto q = (OversamplingQuality) c.quality;
        auto eligible = [&] (ModuleId m) { return c.enabled[(std::size_t) m] && c.use[(std::size_t) b][(std::size_t) m]; };
        (void) p;
        auto finish = [&] (GroupSpec& g) {
            std::array<int, kNumModules> depth {};
            for (int k = 0; k < g.count; ++k)
                depth[(std::size_t) k] = c.depth[(std::size_t) b][(std::size_t) g.ids[(std::size_t) k]];
            g.latency = ModuleGroup::latencyFor (depth.data(), g.count, g.stages, q, g.parallel, c.zero);
        };
        // One chain: consecutive eligible modules of the same kind (oversampled or not) share a
        // group, at the highest rate among them; 1x algorithms keep their own group (their
        // aliasing is intended).
        auto chain = [&] (int laneFilter, int laneIndex) {
            int k = 0;
            while (k < kNumModules)
            {
                const auto m = c.order[(std::size_t) k];
                if (! eligible (m) || (laneFilter >= 0 && c.lane[(std::size_t) m] != laneFilter))
                {
                    ++k;
                    continue;
                }
                GroupSpec g;
                g.lane = laneIndex;
                g.stages = c.stages[(std::size_t) b][(std::size_t) m];
                const bool os = g.stages > 0;
                g.ids[(std::size_t) g.count++] = m;
                ++k;
                while (k < kNumModules)
                {
                    const auto m2 = c.order[(std::size_t) k];
                    if (! eligible (m2) || (laneFilter >= 0 && c.lane[(std::size_t) m2] != laneFilter))
                    {
                        ++k;
                        continue;
                    }
                    if ((c.stages[(std::size_t) b][(std::size_t) m2] > 0) != os)
                        break;
                    g.stages = std::max (g.stages, c.stages[(std::size_t) b][(std::size_t) m2]);
                    g.ids[(std::size_t) g.count++] = m2;
                    ++k;
                }
                finish (g);
                plan.laneLatency[(std::size_t) laneIndex] += g.latency;
                plan.group[(std::size_t) plan.count++] = g;
            }
        };
        switch (c.topology)
        {
            case Topology::Parallel:
            {
                // Oversampled members in one parallel group, 1x members in another.
                for (int kind = 0; kind < 2; ++kind)
                {
                    GroupSpec g;
                    g.parallel = true;
                    g.lane = kind;
                    for (int k = 0; k < kNumModules; ++k)
                    {
                        const auto m = c.order[(std::size_t) k];
                        if (! eligible (m) || ((c.stages[(std::size_t) b][(std::size_t) m] > 0) != (kind == 0)))
                            continue;
                        g.stages = std::max (g.stages, c.stages[(std::size_t) b][(std::size_t) m]);
                        g.ids[(std::size_t) g.count++] = m;
                    }
                    if (g.count == 0)
                        continue;
                    finish (g);
                    plan.parallelCount += g.count;
                    plan.laneLatency[(std::size_t) kind] = g.latency;
                    plan.group[(std::size_t) plan.count++] = g;
                }
                plan.latency = std::max (plan.laneLatency[0], plan.laneLatency[1]);
                break;
            }
            case Topology::Split:
            case Topology::SendReturn:
            {
                chain (0, 0);
                chain (1, 1);
                const bool post = c.topology == Topology::SendReturn && c.sendPoint == SendPoint::Post;
                plan.latency = post ? plan.laneLatency[0] + plan.laneLatency[1] : std::max (plan.laneLatency[0], plan.laneLatency[1]);
                break;
            }
            default:
                chain (-1, 0);
                plan.latency = plan.laneLatency[0];
                break;
        }
        return plan;
    }
} // namespace

//==================================================================================================
ZhiaEngine::ZhiaEngine()
{
    for (auto& s : slots)
        for (auto& b : s.band)
            linkBand (b);
    // Modulation and morph buffers: one value per parameter, allocated once.
    const auto count = paramTable().size();
    hostValues.assign (count, 0.0f);
    effValues.assign (count, 0.0f);
    morphValues.assign (count, 0.0f);
    for (int k = 0; k < kSnapshots; ++k)
    {
        snapshot[(std::size_t) k].assign (count, 0.0f);
        snapshotNorm[(std::size_t) k].assign (count, 0.0f);
        snapStaging[(std::size_t) k].assign (count, 0.0f);
        snapState[(std::size_t) k].store (0);
    }
    morphExcluded.assign (count, 0);
    for (std::size_t k = 0; k < count; ++k)
        morphExcluded[k] = isMorphExcluded (paramTable()[k]) ? 1 : 0;
    morphTableIndex = findParam ("morph");
    (void) modDestinationTableIndex(); // resolved here, not on the audio thread
}

void ZhiaEngine::linkBand (BandGraph& b) noexcept
{
    b.module[(std::size_t) ModuleId::Distortion] = &b.distortion;
    b.module[(std::size_t) ModuleId::Driver] = &b.driver;
    b.module[(std::size_t) ModuleId::Exciter] = &b.exciter;
    b.module[(std::size_t) ModuleId::Saturator] = &b.saturator;
}

int ZhiaEngine::maxStagesAt (double baseRate) noexcept
{
    // The processing rate never exceeds 32 x 48 kHz = 1.536 MHz: beyond it no harmonic that could
    // fold back into the audio band is left, only cost. At 44.1 / 48 kHz every factor stays (32x
    // included); at 96 kHz 32x runs at 16x, at 192 kHz 16x and 32x run at 8x (same rate).
    int s = 0;
    while (s < Oversampler::kMaxStages && baseRate * (double) (2 << s) <= kMaxProcessingRate * 1.0001)
        ++s;
    return s;
}

int ZhiaEngine::stagesFor (const EngineParams& p, ModuleId m, int band) const noexcept
{
    if (m == ModuleId::Distortion && p.distortion.type == DistortionType::FftSpectral)
        return 0; // spectral processing works on bins: no oversampling
    const int choice = commonOf (p, (int) m).oversampling;
    if (choice >= 1)
        return std::clamp (choice - 1, 0, maxStagesAt (fs));
    return std::min (autoStagesOf (p, m, fs), bandLimitStages (p, band, fs));
}

ZhiaEngine::Config ZhiaEngine::configFor (const EngineParams& p, bool planning) const noexcept
{
    Config c;
    c.topology = (int) p.topology < (int) Topology::Count ? p.topology : Topology::Serial;
    // The order must be a permutation of the four modules; otherwise fall back to the default.
    std::array<bool, kNumModules> seen {};
    bool valid = true;
    for (auto m : p.order)
    {
        const int i = (int) m;
        if (i < 0 || i >= kNumModules || seen[(std::size_t) i])
            valid = false;
        else
            seen[(std::size_t) i] = true;
    }
    c.order = valid ? p.order : std::array<ModuleId, kNumModules> { ModuleId::Driver, ModuleId::Distortion, ModuleId::Saturator, ModuleId::Exciter };
    for (int m = 0; m < kNumModules; ++m)
        c.lane[(std::size_t) m] = p.lane[(std::size_t) m] != 0 ? 1 : 0;
    c.enabled = { p.distortion.common.enabled, p.driver.common.enabled, p.exciter.common.enabled, p.saturator.common.enabled };
    c.zero = p.zeroLatency;
    // Zero Latency: minimum-phase filters (no compensated delay), Auto oversampling off (the
    // shapers' ADAA keeps the aliasing down), no offline boost (the latency must not change).
    const bool boost = offlineBoost && ! c.zero;
    c.quality = c.zero ? (int) OversamplingQuality::MinimumPhase : std::clamp (p.oversamplingQuality, 0, (int) OversamplingQuality::Count - 1);
    if (boost && c.quality == (int) OversamplingQuality::High)
        c.quality = (int) OversamplingQuality::Ultra; // offline: the longest filters
    c.bands = std::clamp (p.bands, 1, kMaxBands);
    c.crossoverType = std::clamp (p.crossoverType, 0, (int) CrossoverType::Count - 1);
    c.cabinet = std::clamp (p.cabinetModel, 0, (int) Cabinet::ModelCount - 1);
    c.stereo = (int) p.stereo < (int) StereoMode::Count ? p.stereo : StereoMode::Stereo;
    c.sendPoint = p.sendPoint == SendPoint::Post ? SendPoint::Post : SendPoint::Pre;
    for (int b = 0; b < c.bands; ++b)
    {
        for (int m = 0; m < kNumModules; ++m)
        {
            c.use[(std::size_t) b][(std::size_t) m] = p.band[(std::size_t) b].useModule[(std::size_t) m];
            c.stages[(std::size_t) b][(std::size_t) m] = c.enabled[(std::size_t) m] ? stagesFor (p, (ModuleId) m, b) : 0;
            if (c.zero && commonOf (p, m).oversampling == 0)
                c.stages[(std::size_t) b][(std::size_t) m] = 0;
            // Offline at maximum quality: Auto oversampling two stages (4x) higher where it
            // oversamples at all (an explicit factor is the user's choice and stays).
            if (boost && commonOf (p, m).oversampling == 0 && c.stages[(std::size_t) b][(std::size_t) m] > 0)
                c.stages[(std::size_t) b][(std::size_t) m] = std::min (c.stages[(std::size_t) b][(std::size_t) m] + 2, Oversampler::kMaxStages);
            c.depth[(std::size_t) b][(std::size_t) m] = depthOf (p, (ModuleId) m, c.stages[(std::size_t) b][(std::size_t) m], fs, c.zero);
        }
        c.bandStereo[(std::size_t) b] = (int) p.band[(std::size_t) b].stereo < (int) BandStereo::Count ? p.band[(std::size_t) b].stereo
                                                                                                         : BandStereo::Global;
    }
    // Clean Chords needs a module to act on and the graph copies; no look-ahead in Zero Latency.
    const bool anyModule = c.enabled[0] || c.enabled[1] || c.enabled[2] || c.enabled[3];
    if (p.chords.amount > 0.0 && anyModule && (planning || chordBandsSeen >= c.bands))
        c.chords = p.chords.studio && ! c.zero ? 2 : 1;
    return c;
}

int ZhiaEngine::bandLatency (const Config& c, int b) const noexcept { return planBand (c, params, b).latency; }

int ZhiaEngine::slotLatency (const Config& c) const noexcept
{
    int l = 0;
    for (int b = 0; b < c.bands; ++b)
        l = std::max (l, bandLatency (c, b));
    return l + MultibandSplitter::latencyFor (c.bands, (CrossoverType) c.crossoverType, fs) + (c.cabinet != 0 ? Cabinet::latencyFor (c.zero) : 0);
}

int ZhiaEngine::latencyFor (const EngineParams& p) const noexcept
{
    const auto c = configFor (p, true);
    int l = c.chords == 2 ? ChordSplitter::studioLookAhead (fs) : 0;
    int slowest = 0;
    for (int b = 0; b < c.bands; ++b)
        slowest = std::max (slowest, planBand (c, p, b).latency);
    l += slowest;
    // + the linear-phase crossover, + the output ceiling's one-sample delay
    return l + MultibandSplitter::latencyFor (c.bands, (CrossoverType) c.crossoverType, fs) + (c.cabinet != 0 ? Cabinet::latencyFor (c.zero) : 0)
           + outputDelay (c.zero);
}

//==================================================================================================
void ZhiaEngine::prepareBand (BandGraph& b)
{
    const auto fbSize = (std::size_t) std::ceil (0.1 * fs) + 64;
    for (auto* m : b.module)
        m->prepare (fs);
    for (auto& g : b.groups)
        g.prepare (fs);
    for (auto& row : b.laneW) for (auto& d : row) d.prepare (kBandDelayCapacity);
    for (auto& row : b.laneT) for (auto& d : row) d.prepare (kBandDelayCapacity);
    for (auto& row : b.laneMon) for (auto& d : row) d.prepare (kBandDelayCapacity);
    for (auto* arr : { &b.padW, &b.padT, &b.padMon, &b.dry })
        for (auto& d : *arr)
            d.prepare (kBandDelayCapacity);
    for (auto& row : b.monPass) for (auto& d : row) d.prepare (kBandDelayCapacity);
    for (auto& v : b.fbLine)
        v.assign (fbSize, 0.0);
    for (auto& d : b.fbDc)
        d.prepare (fs, 10.0);
    b.mix.setTimeConstant (kGainTauS, fs);
    b.out.setTimeConstant (kGainTauS, fs);
    b.gate.setTimeConstant (0.005, fs);
    b.appliedFbTone = -1.0;
}

void ZhiaEngine::prepare (double sampleRate, int /*maxBlockSize*/, int numChannels)
{
    const std::lock_guard<std::mutex> lock (chordMutex); // allocateChordGraphs() may run on another thread
    fs = sampleRate > 0.0 ? sampleRate : 48000.0;
    preparedChannels = std::clamp (numChannels, 1, kMaxChannels);
    for (auto& s : slots)
    {
        for (auto& b : s.band)
            prepareBand (b);
        for (auto* arr : { &s.dryMix, &s.dryBypass, &s.transientDelay, &s.ctlTransient, &s.ctlDrive })
            for (auto& d : *arr)
                d.prepare (kSlotDelayCapacity);
        for (auto& sp : s.splitter)
            sp.prepare (fs);
        s.cabinet.prepare (fs);
        for (auto* arr : { &s.cabDryY, &s.cabDryR })
            for (auto& d : *arr)
                d.prepare (Cabinet::latency() + 1);
        s.adaptDelay.prepare (kSlotDelayCapacity + ChordSplitter::studioLookAhead (fs));
        if (s.chords != nullptr)
            prepareChords (*s.chords);
        s.valid = false;
    }
    for (int c = 0; c < kMaxChannels; ++c)
    {
        preEq[(std::size_t) c].prepare (fs);
        postEqY[(std::size_t) c].prepare (fs);
        postEqR[(std::size_t) c].prepare (fs);
        transient[(std::size_t) c].prepare (fs);
    }
    graphicEq.prepare (fs);
    dynamicEq.prepare (fs);
    appliedGeqPosition = -1;
    cabStaging.assign ((std::size_t) Cabinet::maxTapsFor (fs), 0.0);
    cabStagingTaps = 0;
    cabStagingState.store (0);
    descriptors.prepare (fs);
    loudIn.prepare (fs);
    loudOut.prepare (fs);
    loudFinal.prepare (fs);
    truePeak.prepare (fs);
    budget.prepare (fs);
    conflict.prepare (fs);
    masking.prepare (fs);
    classifier.prepare (fs);
    gateCoeff = std::exp (-1.0 / (0.005 * fs));
    {
        // Band workers: up to three, leaving half of the logical processors to the host.
        const int hw = (int) std::thread::hardware_concurrency();
        const int want = std::clamp (hw / 2 - 1, 0, 3);
        if (workers.size() != want)
            workers.start (want);
    }
    inGain.setTimeConstant (kGainTauS, fs);
    outGain.setTimeConstant (kGainTauS, fs);
    mixSm.setTimeConstant (kGainTauS, fs);
    harmonicsSm.setTimeConstant (kGainTauS, fs);
    autoGainSm.setTimeConstant (1.0, fs);
    chordSm.setTimeConstant (kGainTauS, fs);
    adaptSm.setTimeConstant (0.050, fs);
    aRho = onePoleCoefficient (0.060, fs);
    aMatch = onePoleCoefficient (0.400, fs);
    bypassStep = 1.0 / (0.020 * fs);
    structStep = 1.0 / (0.005 * fs);
    fadeLength = std::max (1, (int) std::lround (kCrossfadeS * fs));
    ceilingSettings.version = HarmonicShaper::nextVersion();
    appliedLowPreserve = -1.0;
    appliedHarmEq.tiltDb = 1.0e9; // force the first configuration
    offlineBoost = pendingOffline && params.offlineMaxQuality;
    prepared = true;
    if (params.chords.amount > 0.0)
        chordBandsWanted.store (std::clamp (params.bands, 1, kMaxBands), std::memory_order_relaxed);
    addChordGraphs();
    chordBandsSeen = chordBands.load (std::memory_order_acquire);
    forceModuleUpdate = forceChordUpdate = true;
    applyParameters (params);
    updateModuleParameters();
    active = 0;
    applyConfig (slots[0], configFor (params));
    latency = slots[0].latency() + outputDelay (slots[0].cfg.zero);
    ceilingSettings.zeroDelay = slots[0].cfg.zero;
    phase = Phase::Steady;
    hasRequest = false;
    reset();
}

void ZhiaEngine::resetBand (BandGraph& b) noexcept
{
    for (auto* m : b.module)
        m->reset();
    for (auto& g : b.groups)
        g.reset();
    for (auto& row : b.laneW) for (auto& d : row) d.reset();
    for (auto& row : b.laneT) for (auto& d : row) d.reset();
    for (auto& row : b.laneMon) for (auto& d : row) d.reset();
    for (auto* arr : { &b.padW, &b.padT, &b.padMon, &b.dry })
        for (auto& d : *arr)
            d.reset();
    for (auto& row : b.monPass) for (auto& d : row) d.reset();
    for (auto& v : b.fbLine)
        std::fill (v.begin(), v.end(), 0.0);
    b.fbWrite = 0;
    for (auto& f : b.fbLp)
        f.reset();
    for (auto& d : b.fbDc)
        d.reset();
    b.mix.snap();
    b.out.snap();
    b.gate.snap();
    b.skipped = false;
}

void ZhiaEngine::resetSlot (Slot& s) noexcept
{
    for (auto& b : s.band)
        resetBand (b);
    if (s.cfg.chords != 0 && s.chords != nullptr)
        resetChords (*s.chords, s.cfg.bands);
    s.adaptDelay.reset();
    for (auto& sp : s.splitter)
        sp.reset();
    for (auto* arr : { &s.dryMix, &s.dryBypass, &s.transientDelay, &s.ctlTransient, &s.ctlDrive, &s.cabDryY, &s.cabDryR })
        for (auto& d : *arr)
            d.reset();
    s.cabinet.reset();
}

void ZhiaEngine::reset() noexcept
{
    for (auto& s : slots)
        resetSlot (s);
    for (int c = 0; c < kMaxChannels; ++c)
    {
        preEq[(std::size_t) c].reset();
        postEqY[(std::size_t) c].reset();
        postEqR[(std::size_t) c].reset();
        harmTilt[(std::size_t) c].reset();
        harmLowCut[(std::size_t) c].reset();
        harmHighCut[(std::size_t) c].reset();
        lowPreserve[(std::size_t) c].reset();
        transient[(std::size_t) c].reset();
        ceiling[(std::size_t) c].reset();
    }
    graphicEq.reset();
    dynamicEq.reset();
    lfoPhase = lfoRandom = lfoRandomSmooth = modEnv = 0.0;
    lfoSeed = 0x1234567u;
    lfo2Phase = lfo2Random = lfo2Smooth = lastLfo1 = lastLfo2 = lastEnv = 0.0;
    lfo2Seed = 0x7654321u;
    beatClock = beatOrigin = 0.0;
    anchorValid = false;
    gate = gateTarget = velocityValue = noteValue = 0.0;
    held.fill (false);
    heldCount = 0;
    descriptors.reset();
    loudIn.reset();
    loudOut.reset();
    loudFinal.reset();
    truePeak.reset();
    budget.reset();
    conflict.reset();
    masking.reset();
    classifier.reset();
    inGain.snap();
    outGain.snap();
    mixSm.snap();
    harmonicsSm.snap();
    chordSm.snap();
    adaptSm.snap();
    autoGainSm.target = autoGainSm.current = 0.0;
    lastAutoGainDb = 0.0;
    lastAutoGainLin = 1.0;
    bypassFade = params.bypass ? 1.0 : 0.0;
    structFade = 1.0;
    structState = 0;
    sampleCounter = 0;
    meters = {};
    meters.latency = latency;
}

void ZhiaEngine::setParameters (const EngineParams& p) noexcept
{
    hostParams = p;
    bool wants = p.modulation.morphOn;
    for (const auto& s : p.modulation.slot)
        wants = wants || (s.source > 0 && s.destination > 0 && s.amount != 0.0);
    if (haveHostValues && wants && prepared)
        return; // the effective parameters are built at the next 32-sample boundary
    modActive = false;
    applyParameters (p);
}

void ZhiaEngine::applyParameters (const EngineParams& p) noexcept
{
    params = p;
    inGain.target = dbToAmplitude (std::clamp (p.inputDb, -36.0, 36.0));
    outGain.target = dbToAmplitude (std::clamp (p.outputDb + p.adaptTrimDb, -36.0, 36.0));
    mixSm.target = clamp01 (p.mix);
    harmonicsSm.target = std::clamp (p.zhia.harmonics, 0.0, 2.0);
    chordSm.target = clamp01 (p.chords.amount);
    adaptSm.target = dbToAmplitude (std::clamp (p.adaptDb, -24.0, 24.0));
    if (p.chords.amount > 0.0 && chordBandsWanted.load (std::memory_order_relaxed) < std::clamp (p.bands, 1, kMaxBands))
        chordBandsWanted.store (std::clamp (p.bands, 1, kMaxBands), std::memory_order_relaxed);
    bool anySolo = false;
    for (int b = 0; b < std::clamp (p.bands, 1, kMaxBands); ++b)
        anySolo = anySolo || p.band[(std::size_t) b].solo;
    for (auto& s : slots)
        for (int b = 0; b < kMaxBands; ++b)
        {
            const auto& bp = p.band[(std::size_t) b];
            auto apply = [&] (BandGraph& bg) {
                bg.mix.target = clamp01 (bp.mix);
                bg.out.target = dbToAmplitude (std::clamp (bp.outputDb, -36.0, 36.0));
                bg.gate.target = (bp.mute || (anySolo && ! bp.solo)) ? 0.0 : 1.0;
            };
            apply (s.band[(std::size_t) b]);
            if (b < chordBandsSeen)
                for (auto& stream : s.chords->band)
                    apply (*stream[(std::size_t) b]);
        }
    if (! prepared)
        return;
    const Config want = configFor (params);
    // Compare with the configuration that will be running once the current transition is over.
    const bool incoming = phase != Phase::Steady && slots[(std::size_t) (1 - active)].valid;
    const Config& target = incoming ? slots[(std::size_t) (1 - active)].cfg : slots[(std::size_t) active].cfg;
    if (! (want == target))
    {
        requested = want;
        hasRequest = true;
    }
    else
    {
        hasRequest = false;
    }
}

//==================================================================================================
void ZhiaEngine::configureBand (Slot& s, BandGraph& bg, int b, int chain) noexcept
{
    const auto plan = planBand (s.cfg, params, b);
    bg.groupCount = plan.count;
    bg.parallelCount = plan.parallelCount;
    bg.laneLatency = plan.laneLatency;
    bg.latency = plan.latency;
    for (int g = 0; g < plan.count; ++g)
    {
        const auto& spec = plan.group[(std::size_t) g];
        std::array<ModuleBase*, kNumModules> mods {};
        for (int k = 0; k < spec.count; ++k)
            mods[(std::size_t) k] = bg.module[(std::size_t) spec.ids[(std::size_t) k]];
        bg.groups[(std::size_t) g].configure (mods.data(), spec.ids.data(), spec.count, spec.stages, (OversamplingQuality) s.cfg.quality,
                                              spec.parallel, s.cfg.zero);
        bg.groupLane[(std::size_t) g] = spec.lane;
        for (int c = 0; c < kMaxChannels; ++c)
            bg.monPass[(std::size_t) g][(std::size_t) c].setDelay (spec.latency);
    }
    // Lane alignment: parallel groups and Split / Send-Pre lanes are aligned to the slowest; with
    // Send-Post, lane A's output waits for lane B (which processes it).
    const bool post = s.cfg.topology == Topology::SendReturn && s.cfg.sendPoint == SendPoint::Post;
    for (int l = 0; l < 2; ++l)
    {
        const int d = post ? (l == 0 ? plan.laneLatency[1] : 0) : plan.latency - plan.laneLatency[(std::size_t) l];
        for (int c = 0; c < kMaxChannels; ++c)
        {
            bg.laneW[(std::size_t) l][(std::size_t) c].setDelay (d);
            bg.laneT[(std::size_t) l][(std::size_t) c].setDelay (d);
            bg.laneMon[(std::size_t) l][(std::size_t) c].setDelay (d);
        }
    }
    // The bands are aligned to the slowest one.
    for (int c = 0; c < kMaxChannels; ++c)
    {
        bg.dry[(std::size_t) c].setDelay (plan.latency);
        bg.padW[(std::size_t) c].setDelay (chain - plan.latency);
        bg.padT[(std::size_t) c].setDelay (chain - plan.latency);
        bg.padMon[(std::size_t) c].setDelay (chain - plan.latency);
    }
}

void ZhiaEngine::applyConfig (Slot& s, const Config& c) noexcept
{
    s.cfg = c;
    s.valid = true;
    int chain = 0;
    for (int b = 0; b < c.bands; ++b)
        chain = std::max (chain, planBand (c, params, b).latency);
    for (int b = 0; b < c.bands; ++b)
        configureBand (s, s.band[(std::size_t) b], b, chain);
    // The bands leave the splitter xover samples late (linear phase); they are aligned to the
    // slowest band, and the dry paths to the whole slot.
    const int cab = c.cabinet != 0 ? Cabinet::latencyFor (c.zero) : 0;
    s.chain = chain + MultibandSplitter::latencyFor (c.bands, (CrossoverType) c.crossoverType, fs) + cab;
    s.cabinet.setZeroLatency (c.zero);
    s.cabinet.setModel (c.cabinet);
    applyChordConfig (s, chain);
    s.adaptDelay.setDelay (s.latency());
    for (int ch = 0; ch < kMaxChannels; ++ch)
    {
        s.dryMix[(std::size_t) ch].setDelay (s.chain);
        s.dryBypass[(std::size_t) ch].setDelay (s.chain + outputDelay (c.zero));
        s.transientDelay[(std::size_t) ch].setDelay (s.chain);
        s.ctlTransient[(std::size_t) ch].setDelay (s.chain - chain - cab);
        s.ctlDrive[(std::size_t) ch].setDelay (s.chain - chain - cab);
        s.cabDryY[(std::size_t) ch].setDelay (cab);
        s.cabDryR[(std::size_t) ch].setDelay (cab);
    }
    s.appliedCrossover.fill (-1.0); // re-run the splitter set-up with the band count and slope
    resetSlot (s);
}

void ZhiaEngine::updateModuleParameters() noexcept
{
    const bool globalsChanged = params.antialias != lastAntialias || params.driveCompensation != lastComp || params.adaaOrder != lastAdaaOrder;
    const bool dChanged = forceModuleUpdate || globalsChanged || std::memcmp (&params.distortion, &lastDist, sizeof (DistortionParams)) != 0;
    const bool rChanged = forceModuleUpdate || globalsChanged || std::memcmp (&params.driver, &lastDrv, sizeof (DriverParams)) != 0;
    const bool eChanged = forceModuleUpdate || globalsChanged || std::memcmp (&params.exciter, &lastExc, sizeof (ExciterParams)) != 0;
    const bool sChanged = forceModuleUpdate || globalsChanged || std::memcmp (&params.saturator, &lastSat, sizeof (SaturatorParams)) != 0;
    auto send = [this] (BandGraph& b, bool dist, bool drv, bool exc, bool sat) {
        for (auto* m : b.module)
            m->setShaping (params.antialias, params.driveCompensation, params.adaaOrder);
        if (dist) b.distortion.setParameters (params.distortion);
        if (drv) b.driver.setParameters (params.driver);
        if (exc) b.exciter.setParameters (params.exciter);
        if (sat) b.saturator.setParameters (params.saturator);
    };
    const bool changed = dChanged || rChanged || eChanged || sChanged;
    if (changed)
        for (auto& s : slots)
            for (auto& b : s.band)
                send (b, dChanged, rChanged, eChanged, sChanged);
    if (changed || forceChordUpdate) // the graph copies of Clean Chords (new ones get everything)
        for (auto& s : slots)
            for (int b = 0; b < chordBandsSeen; ++b)
                for (auto& stream : s.chords->band)
                    send (*stream[(std::size_t) b], dChanged || forceChordUpdate, rChanged || forceChordUpdate, eChanged || forceChordUpdate,
                          sChanged || forceChordUpdate);
    forceChordUpdate = false;
    lastDist = params.distortion;
    lastDrv = params.driver;
    lastExc = params.exciter;
    lastSat = params.saturator;
    lastAntialias = params.antialias;
    lastAdaaOrder = params.adaaOrder;
    lastComp = params.driveCompensation;
    forceModuleUpdate = false;
}

void ZhiaEngine::startTransitionIfNeeded() noexcept
{
    if (! hasRequest || structState != 0)
        return;
    auto& act = slots[(std::size_t) active];
    if (requested.stereo != act.cfg.stereo)
    {
        // A stereo-mode change affects the whole engine: fade out, apply, fade in.
        structState = -1;
        return;
    }
    if (phase == Phase::Fade)
        return; // queued until the running crossfade is over
    auto& next = slots[(std::size_t) (1 - active)];
    applyConfig (next, requested);
    hasRequest = false;
    phase = Phase::PreRoll;
    phaseLeft = next.latency() + (int) std::lround (kPreRollExtraS * fs);
    fadePos = 0;
    latency = next.latency() + outputDelay (next.cfg.zero);
    meters.latency = latency;
}

//==================================================================================================
void ZhiaEngine::runLane (BandGraph& bg, int lane, double* const* w, double* const* t, double* const* mon, int C, int n,
                          const ModuleControl& ctl, int monModule) noexcept
{
    // The monitored member's generated part leaves its group aligned with the group output; the
    // following groups of the lane then delay it by their latency (a group's latency delay line
    // is its own alignment of the processed path, so the part is delayed by running it through
    // a pure delay equal to that latency).
    // monModule: the module whose own harmonics are taken (the plugin's monitor or the analysis
    // view), -1 for none.
    const bool monitorOn = monModule >= 0 && mon != nullptr;
    bool haveMon = false;
    if (mon != nullptr)
        for (int c = 0; c < C; ++c)
            std::fill (mon[c], mon[c] + n, 0.0);
    for (int g = 0; g < bg.groupCount; ++g)
    {
        if (bg.groupLane[(std::size_t) g] != lane)
            continue;
        auto& grp = bg.groups[(std::size_t) g];
        const bool here = monitorOn && grp.contains ((ModuleId) monModule);
        if (here)
        {
            grp.process (w, t, C, n, ctl, mon);
            haveMon = true;
            continue;
        }
        grp.process (w, t, C, n, ctl, nullptr);
        if (haveMon)
            for (int c = 0; c < C; ++c)
            {
                auto& d = bg.monPass[(std::size_t) g][(std::size_t) c];
                for (int i = 0; i < n; ++i)
                    mon[c][i] = d.process (mon[c][i]);
            }
    }
}

void ZhiaEngine::runBand (Slot& s, BandGraph& bg, int bi, double* const* w, double* const* t, double* const* mon, int C, int n,
                          const ModuleControl& ctl) noexcept
{
    const auto& bp = params.band[(std::size_t) bi];
    const auto& cfg = s.cfg;
    bool anySolo = false;
    for (int k = 0; k < cfg.bands; ++k)
        anySolo = anySolo || params.band[(std::size_t) k].solo;
    const bool muted = bp.mute || (anySolo && ! bp.solo);
    bg.gate.target = muted ? 0.0 : 1.0;

    // A muted band that has faded out is not processed at all (its states restart on unmute).
    if (muted && bg.gate.current <= 1.0e-6)
    {
        for (int c = 0; c < C; ++c)
        {
            std::fill (w[c], w[c] + n, 0.0);
            std::fill (t[c], t[c] + n, 0.0);
            std::fill (mon[c], mon[c] + n, 0.0);
        }
        bg.skipped = true;
        return;
    }
    if (bg.skipped)
    {
        for (auto* m : bg.module)
            m->reset();
        for (int g = 0; g < bg.groupCount; ++g)
            bg.groups[(std::size_t) g].reset();
        for (auto* arr : { &bg.padW, &bg.padT, &bg.padMon, &bg.dry })
            for (auto& d : *arr)
                d.reset();
        bg.skipped = false;
    }

    // Module common parameters (solo, stereo target override for Mid/Side-only modes) and the
    // per-module harmonics, low preserve and monitor.
    bool anyModuleSolo = false;
    for (int m = 0; m < kNumModules; ++m)
        anyModuleSolo = anyModuleSolo || (cfg.enabled[(std::size_t) m] && commonOf (params, m).solo);
    for (int m = 0; m < kNumModules; ++m)
    {
        ModuleCommonParams cp = commonOf (params, m);
        if (cfg.stereo == StereoMode::MidOnly)
            cp.target = ChannelTarget::First;
        else if (cfg.stereo == StereoMode::SideOnly)
            cp.target = ChannelTarget::Second;
        bg.module[(std::size_t) m]->setCommon (cp, params.globalDriveDb, anyModuleSolo && ! cp.solo);
    }
    const bool monitorOn = params.monitor == MonitorMode::ModuleHarmonics;
    const int monModule = monitorOn ? (int) params.monitorModule
                                    : ((analysisKind == AnalysisKind::ModuleGenerated && (analysisBand < 0 || analysisBand == bi)) ? analysisModule : -1);
    for (int g = 0; g < bg.groupCount; ++g)
    {
        auto& grp = bg.groups[(std::size_t) g];
        for (int k = 0; k < grp.getCount(); ++k)
        {
            const auto id = grp.memberId (k);
            const auto& cp = commonOf (params, (int) id);
            ModuleGroup::MemberControl mc;
            mc.harmonics = cp.harmonics;
            mc.lowPreserveHz = cp.lowPreserveHz;
            // The analysis view of one module's harmonics uses the same monitor path; while the
            // plugin's own monitor plays a module, the view follows that one.
            mc.monitor = (int) id == monModule;
            grp.setMemberControl (k, mc);
        }
    }

    double bd[kMaxChannels][kSubBlock];
    for (int c = 0; c < C; ++c)
        for (int i = 0; i < n; ++i)
        {
            bd[c][i] = bg.dry[(std::size_t) c].process (w[c][i]);
            t[c][i] = w[c][i];
        }

    // Feedback: the band output, delayed (at least one sub-block, plus the processing latency),
    // DC-blocked, low-passed and softly limited, returns to the processed path (not to the linear
    // reference: its effect counts as generated).
    const double fbAmt = std::clamp (params.feedback, -0.95, 0.95);
    const int fbSize = (int) bg.fbLine[0].size();
    if (std::abs (fbAmt) > 1.0e-4)
    {
        if (params.feedbackToneHz != bg.appliedFbTone)
        {
            bg.appliedFbTone = params.feedbackToneHz;
            for (auto& f : bg.fbLp)
                f.setup (FilterType::LowPass, std::clamp (params.feedbackToneHz, 100.0, 0.45 * fs), 0.707, 0.0, fs);
        }
        const int delay = std::clamp ((int) std::lround (params.feedbackDelayMs * 0.001 * fs), kSubBlock, fbSize - kSubBlock - 1);
        for (int c = 0; c < C; ++c)
            for (int i = 0; i < n; ++i)
            {
                const int rd = ((bg.fbWrite + i - delay) % fbSize + fbSize) % fbSize;
                const double v = bg.fbLp[(std::size_t) c].process (bg.fbDc[(std::size_t) c].process (bg.fbLine[(std::size_t) c][(std::size_t) rd]));
                w[c][i] += fbAmt * std::tanh (v);
            }
    }

    // Stereo-domain override of the band.
    const bool globalMs = C == 2 && isMidSideDomain (cfg.stereo);
    const auto bandSt = cfg.bandStereo[(std::size_t) bi];
    const bool toMs = C == 2 && bandSt == BandStereo::MidSide && ! globalMs;
    const bool toLr = C == 2 && bandSt == BandStereo::LeftRight && globalMs;
    auto encode = [n] (double* a, double* b) {
        for (int i = 0; i < n; ++i)
        {
            const double l = a[i], r = b[i];
            a[i] = 0.5 * (l + r);
            b[i] = 0.5 * (l - r);
        }
    };
    auto decode = [n] (double* a, double* b) {
        for (int i = 0; i < n; ++i)
        {
            const double m = a[i], sd = b[i];
            a[i] = m + sd;
            b[i] = m - sd;
        }
    };
    if (toMs)
    {
        encode (w[0], w[1]);
        encode (t[0], t[1]);
    }
    else if (toLr)
    {
        decode (w[0], w[1]);
        decode (t[0], t[1]);
    }
    for (int c = 0; c < C; ++c)
        std::fill (mon[c], mon[c] + n, 0.0);

    if (bp.bypass)
    {
        for (int c = 0; c < C; ++c)
            for (int i = 0; i < n; ++i)
                w[c][i] = t[c][i] = bd[c][i];
    }
    else if (bg.groupCount > 0)
    {
        switch (cfg.topology)
        {
            case Topology::Parallel:
            case Topology::Split:
            case Topology::SendReturn:
            {
                double lw[2][kMaxChannels][kSubBlock] {}, lt[2][kMaxChannels][kSubBlock] {}, lm[2][kMaxChannels][kSubBlock] {};
                const bool parallel = cfg.topology == Topology::Parallel;
                const bool sendRet = cfg.topology == Topology::SendReturn;
                const bool post = sendRet && cfg.sendPoint == SendPoint::Post;
                const double send = clamp01 (params.sendAmount);
                for (int l = 0; l < 2; ++l)
                {
                    for (int c = 0; c < C; ++c)
                        for (int i = 0; i < n; ++i)
                        {
                            double vw = w[c][i], vt = t[c][i];
                            if (post && l == 1)
                            {
                                vw = lw[0][c][i]; // lane B processes lane A's output
                                vt = lt[0][c][i];
                            }
                            if (sendRet && l == 1)
                            {
                                vw *= send;
                                vt *= send;
                            }
                            lw[l][c][i] = vw;
                            lt[l][c][i] = vt;
                        }
                    double* pw[kMaxChannels] = { lw[l][0], lw[l][1] };
                    double* pt[kMaxChannels] = { lt[l][0], lt[l][1] };
                    double* pm[kMaxChannels] = { lm[l][0], lm[l][1] };
                    if (parallel)
                    {
                        // Each parallel group processes the band input; lanes 0/1 index the groups.
                        for (int g = 0; g < bg.groupCount; ++g)
                            if (bg.groupLane[(std::size_t) g] == l)
                            {
                                const bool here = monModule >= 0 && bg.groups[(std::size_t) g].contains ((ModuleId) monModule);
                                bg.groups[(std::size_t) g].process (pw, pt, C, n, ctl, here ? pm : nullptr);
                            }
                    }
                    else
                    {
                        runLane (bg, l, pw, pt, pm, C, n, ctl, monModule);
                    }
                }
                const double bal = clamp01 (params.laneBalance);
                const double ret = clamp01 (params.returnAmount);
                const double norm = parallel ? 1.0 / (double) std::max (1, bg.parallelCount) : 1.0;
                for (int c = 0; c < C; ++c)
                    for (int i = 0; i < n; ++i)
                    {
                        const double aw = bg.laneW[0][(std::size_t) c].process (lw[0][c][i]);
                        const double at = bg.laneT[0][(std::size_t) c].process (lt[0][c][i]);
                        const double am = bg.laneMon[0][(std::size_t) c].process (lm[0][c][i]);
                        const double bw = bg.laneW[1][(std::size_t) c].process (lw[1][c][i]);
                        const double bt = bg.laneT[1][(std::size_t) c].process (lt[1][c][i]);
                        const double bm = bg.laneMon[1][(std::size_t) c].process (lm[1][c][i]);
                        if (parallel)
                        {
                            w[c][i] = (aw + bw) * norm;
                            t[c][i] = (at + bt) * norm;
                            mon[c][i] = (am + bm) * norm;
                        }
                        else if (sendRet)
                        {
                            w[c][i] = aw + ret * bw;
                            t[c][i] = at + ret * bt;
                            mon[c][i] = am + ret * bm;
                        }
                        else
                        {
                            w[c][i] = (1.0 - bal) * aw + bal * bw;
                            t[c][i] = (1.0 - bal) * at + bal * bt;
                            mon[c][i] = (1.0 - bal) * am + bal * bm;
                        }
                    }
                break;
            }
            default:
                runLane (bg, 0, w, t, mon, C, n, ctl, monModule);
                break;
        }
    }

    if (toMs)
    {
        decode (w[0], w[1]);
        decode (t[0], t[1]);
        decode (mon[0], mon[1]);
    }
    else if (toLr)
    {
        encode (w[0], w[1]);
        encode (t[0], t[1]);
        encode (mon[0], mon[1]);
    }

    // Band mix, output gain and mute gate (smoothed).
    for (int i = 0; i < n; ++i)
    {
        const double mx = bg.mix.step(), og = bg.out.step(), gt = bg.gate.step();
        for (int c = 0; c < C; ++c)
        {
            w[c][i] = gt * (bd[c][i] + mx * (w[c][i] * og - bd[c][i]));
            t[c][i] = gt * (bd[c][i] + mx * (t[c][i] * og - bd[c][i]));
            mon[c][i] *= gt * mx * og;
        }
    }

    // Feedback history (always written, so that enabling feedback starts from the real output).
    for (int c = 0; c < C; ++c)
        for (int i = 0; i < n; ++i)
            bg.fbLine[(std::size_t) c][(std::size_t) ((bg.fbWrite + i) % fbSize)] = w[c][i];
    bg.fbWrite = (bg.fbWrite + n) % fbSize;

    // Alignment to the slot latency.
    for (int c = 0; c < C; ++c)
    {
        bg.padW[(std::size_t) c].process (w[c], n);
        bg.padT[(std::size_t) c].process (t[c], n);
        bg.padMon[(std::size_t) c].process (mon[c], n);
    }
}

void ZhiaEngine::processSlot (Slot& s, const Block& in, const Block& x, const Block& u, const Block& tauIn, const ModuleControl& ctl,
                              int C, int n, SlotIO& io) noexcept
{
    if (s.look > 0)
    {
        // Studio mode of Clean Chords: the splitter hears the signal now, the slot works on it
        // (and on every control and dry path) after the look-ahead.
        auto& g = *s.chords;
        Block lateIn, lateX, lateU, lateTau;
        ModuleControl late = ctl;
        for (int c = 0; c < kMaxChannels; ++c)
        {
            const auto cc = (std::size_t) c;
            for (int i = 0; i < n; ++i)
            {
                late.transient[cc][(std::size_t) i] = g.lookTransient[cc].process (ctl.transient[cc][(std::size_t) i]);
                late.driveOffsetDb[cc][(std::size_t) i] = g.lookDrive[cc].process (ctl.driveOffsetDb[cc][(std::size_t) i]);
            }
        }
        for (int c = 0; c < C; ++c)
        {
            const auto cc = (std::size_t) c;
            for (int i = 0; i < n; ++i)
            {
                lateIn[c][i] = g.lookIn[cc].process (in[c][i]);
                lateX[c][i] = g.lookDry[cc].process (x[c][i]);
                lateU[c][i] = g.lookInput[cc].process (u[c][i]);
                lateTau[c][i] = g.lookTau[cc].process (tauIn[c][i]);
            }
        }
        runSlot (s, in, lateIn, lateX, lateU, lateTau, late, C, n, io);
        return;
    }
    runSlot (s, in, in, x, u, tauIn, ctl, C, n, io);
}

void ZhiaEngine::runSlot (Slot& s, const Block& now, const Block& in, const Block& x, const Block& u, const Block& tauIn, const ModuleControl& ctl,
                          int C, int n, SlotIO& io) noexcept
{
    const auto f = sanitisedCrossovers (params, fs);
    if (f != s.appliedCrossover)
    {
        for (auto& sp : s.splitter)
            sp.setup (s.cfg.bands, f.data(), (CrossoverType) s.cfg.crossoverType, fs);
        if (s.cfg.chords != 0)
            for (auto& stream : s.chords->bandSplit)
                for (auto& sp : stream)
                    sp.setup (s.cfg.bands, f.data(), (CrossoverType) s.cfg.crossoverType, fs);
        s.appliedCrossover = f;
    }
    if (s.cfg.chords != 0)
        splitChords (s, now, C, n);
    for (int c = 0; c < C; ++c)
        for (int i = 0; i < n; ++i)
        {
            double tmp[kMaxBands];
            s.splitter[(std::size_t) c].process (in[c][i], tmp);
            for (int b = 0; b < s.cfg.bands; ++b)
                s.bandIo[(std::size_t) b].in[c][i] = tmp[b];
        }
    // A linear-phase split delays the bands: the per-sample controls follow them.
    ModuleControl dctl = ctl;
    if (s.ctlDrive[0].getDelay() > 0)
        for (int c = 0; c < kMaxChannels; ++c)
            for (int i = 0; i < n; ++i)
            {
                dctl.transient[(std::size_t) c][(std::size_t) i] = s.ctlTransient[(std::size_t) c].process (ctl.transient[(std::size_t) c][(std::size_t) i]);
                dctl.driveOffsetDb[(std::size_t) c][(std::size_t) i] = s.ctlDrive[(std::size_t) c].process (ctl.driveOffsetDb[(std::size_t) c][(std::size_t) i]);
            }
    for (int c = 0; c < C; ++c)
    {
        std::fill (io.y[c], io.y[c] + n, 0.0);
        std::fill (io.r[c], io.r[c] + n, 0.0);
        std::fill (io.mon[c], io.mon[c] + n, 0.0);
    }
    // The bands are independent: shared out over the workers, summed here in band order.
    BandJobs jobs;
    jobs.engine = this;
    jobs.slot = &s;
    jobs.ctl = &dctl;
    jobs.channels = C;
    jobs.n = n;
    const bool copies = s.cfg.chords != 0 && s.chords->running();
    workers.run (s.cfg.bands * (copies ? 1 + ChordGraph::kStreams : 1), &ZhiaEngine::bandJob, &jobs);
    if (s.cfg.chords != 0)
        mergeChords (s, C, n);
    for (int b = 0; b < s.cfg.bands; ++b)
    {
        const auto& bio = s.bandIo[(std::size_t) b];
        for (int c = 0; c < C; ++c)
            for (int i = 0; i < n; ++i)
            {
                io.y[c][i] += bio.w[c][i];
                io.r[c][i] += bio.t[c][i];
                io.mon[c][i] += bio.m[c][i];
            }
    }
    // Analysis tap (read only: what is heard does not depend on it).
    if (analysisKind == AnalysisKind::BandOutput || analysisKind == AnalysisKind::BandGenerated)
    {
        const int b = std::clamp (analysisBand, 0, s.cfg.bands - 1);
        const auto& bio = s.bandIo[(std::size_t) b];
        for (int c = 0; c < C; ++c)
            for (int i = 0; i < n; ++i)
                io.an[c][i] = analysisKind == AnalysisKind::BandOutput ? bio.w[c][i] : bio.w[c][i] - bio.t[c][i];
    }
    else if (analysisKind == AnalysisKind::ModuleGenerated)
    {
        for (int c = 0; c < C; ++c)
            for (int i = 0; i < n; ++i)
                io.an[c][i] = io.mon[c][i];
    }
    if (s.cfg.cabinet != 0)
    {
        // Speaker cabinet on the processed path and its reference alike (Mix blends the delayed
        // uncabinet signals, so the blend stays linear and aligned).
        const double cm = clamp01 (params.cabinetMix);
        for (int c = 0; c < C; ++c)
            for (int i = 0; i < n; ++i)
            {
                double y = io.y[c][i], r = io.r[c][i];
                const double dy = s.cabDryY[(std::size_t) c].process (y), dr = s.cabDryR[(std::size_t) c].process (r);
                s.cabinet.process (c, y, r);
                io.y[c][i] = dy + cm * (y - dy);
                io.r[c][i] = dr + cm * (r - dr);
            }
    }
    // ADAPT: the inverse of the gain this output was driven with.
    for (int i = 0; i < n; ++i)
        if (const double g = s.adaptDelay.process (adaptGain[i] - 1.0); g != 0.0)
        {
            const double inverse = 1.0 / (1.0 + g);
            for (int c = 0; c < C; ++c)
            {
                io.y[c][i] *= inverse;
                io.r[c][i] *= inverse;
                io.mon[c][i] *= inverse;
                io.an[c][i] *= inverse;
            }
        }
    for (int c = 0; c < C; ++c)
        for (int i = 0; i < n; ++i)
        {
            io.dm[c][i] = s.dryMix[(std::size_t) c].process (x[c][i]);
            io.db[c][i] = s.dryBypass[(std::size_t) c].process (u[c][i]);
            io.tau[c][i] = s.transientDelay[(std::size_t) c].process (tauIn[c][i]);
        }
}

void ZhiaEngine::bandJob (void* context, int job) noexcept
{
    // Jobs 0 .. bands - 1: the bands of the signal; then the bands of every stream of Clean Chords.
    auto& jobs = *static_cast<BandJobs*> (context);
    auto& e = *jobs.engine;
    const int bands = jobs.slot->cfg.bands, b = job % bands, stream = job / bands - 1;
    auto& bio = stream < 0 ? jobs.slot->bandIo[(std::size_t) b] : jobs.slot->chords->io[(std::size_t) stream][(std::size_t) b];
    auto& graph = stream < 0 ? jobs.slot->band[(std::size_t) b] : *jobs.slot->chords->band[(std::size_t) stream][(std::size_t) b];
    const int C = jobs.channels, n = jobs.n;
    for (int c = 0; c < C; ++c)
        for (int i = 0; i < n; ++i)
        {
            bio.w[c][i] = bio.in[c][i];
            bio.t[c][i] = 0.0;
            bio.m[c][i] = 0.0;
        }
    ModuleControl bc = *jobs.ctl;
    const double bandDrive = std::clamp (e.params.band[(std::size_t) b].driveDb, -24.0, 24.0);
    if (bandDrive != 0.0)
        for (auto& lane : bc.driveOffsetDb)
            for (auto& v : lane)
                v += bandDrive;
    double* pw[kMaxChannels] = { bio.w[0], bio.w[1] };
    double* pt[kMaxChannels] = { bio.t[0], bio.t[1] };
    double* pm[kMaxChannels] = { bio.m[0], bio.m[1] };
    e.runBand (*jobs.slot, graph, b, pw, pt, pm, C, n, bc);
}

//==================================================================================================
double ZhiaEngine::shapeValue (int shape, double ph, double random) noexcept
{
    switch (shape)
    {
        case 1: return 1.0 - 4.0 * std::abs (ph - 0.5);
        case 2: return std::tanh (6.0 * std::sin (kTwoPi * ph)) / std::tanh (6.0);
        case 3: return 2.0 * ph - 1.0;
        case 4: return random;
        default: return std::sin (kTwoPi * ph);
    }
}

void ZhiaEngine::setParameterValues (const float* values, int count) noexcept
{
    if (values == nullptr || count != (int) hostValues.size())
        return;
    if (! haveHostValues || std::memcmp (values, hostValues.data(), sizeof (float) * (std::size_t) count) != 0)
    {
        std::memcpy (hostValues.data(), values, sizeof (float) * (std::size_t) count);
        ++hostValuesVersion;
    }
    haveHostValues = true;
}

void ZhiaEngine::setSnapshot (int slot, const float* values, int count) noexcept
{
    if (slot < 0 || slot >= kSnapshots)
        return;
    const auto k = (std::size_t) slot;
    // Take the staging buffer unless the audio thread is copying it (a few microseconds).
    for (;;)
    {
        int expected = snapState[k].load (std::memory_order_acquire);
        if (expected == 1 || expected == 3)
        {
            std::this_thread::yield();
            continue;
        }
        if (snapState[k].compare_exchange_weak (expected, 1, std::memory_order_acq_rel))
            break;
    }
    const bool valid = values != nullptr && count == (int) snapStaging[k].size();
    if (valid)
        std::memcpy (snapStaging[k].data(), values, sizeof (float) * (std::size_t) count);
    snapStagingValid[k] = valid;
    snapState[k].store (2, std::memory_order_release);
}

void ZhiaEngine::setTransport (bool playing, double bpm, double ppqPosition) noexcept
{
    transport.playing = playing;
    transport.bpm = std::clamp (std::isfinite (bpm) ? bpm : 120.0, 20.0, 999.0);
    transport.ppq = std::isfinite (ppqPosition) ? ppqPosition : 0.0;
}

void ZhiaEngine::addMidiNote (int sampleOffset, bool noteOn, int note, int velocity) noexcept
{
    if (midiCount >= kMaxMidi)
        return;
    midi[(std::size_t) midiCount++] = { std::max (0, sampleOffset), noteOn, std::clamp (note, 0, 127), std::clamp (velocity, 0, 127) };
}

void ZhiaEngine::handleMidi (int offsetInCall) noexcept
{
    while (midiNext < midiCount && midi[(std::size_t) midiNext].offset <= offsetInCall)
    {
        const auto& e = midi[(std::size_t) midiNext++];
        const auto note = (std::size_t) e.note;
        if (e.on && e.velocity > 0)
        {
            velocityValue = (double) e.velocity / 127.0;
            noteValue = std::clamp (((double) e.note - 60.0) / 24.0, -1.0, 1.0);
            if (! held[note])
            {
                held[note] = true;
                ++heldCount;
            }
            gateTarget = 1.0;
            if (hostParams.modulation.retrigger)
            {
                lfoPhase = 0.0;
                lfo2Phase = 0.0;
                beatOrigin = beatClock; // the synchronised LFOs and the sequencer restart here
            }
        }
        else
        {
            if (held[note])
            {
                held[note] = false;
                --heldCount;
            }
            if (heldCount <= 0)
            {
                heldCount = 0;
                gateTarget = 0.0;
            }
        }
    }
}

double ZhiaEngine::sequencerValue (int* step) const noexcept
{
    const auto& md = hostParams.modulation;
    const int steps = std::clamp (md.seqSteps, 1, ModulationParams::kSteps);
    const double stepBeats = syncDivisionBeats (md.seqDivision);
    double pos = (beatClock - beatOrigin) / stepBeats;
    pos -= std::floor (pos / (double) steps) * (double) steps;
    const int k = std::clamp ((int) std::floor (pos), 0, steps - 1);
    const double frac = pos - (double) k;
    double v = md.seqValue[(std::size_t) k];
    const double g = clamp01 (md.seqGlide);
    if (g > 0.0 && frac > 1.0 - g)
    {
        const double next = md.seqValue[(std::size_t) ((k + 1) % steps)];
        double t = (frac - (1.0 - g)) / g;
        t = t * t * (3.0 - 2.0 * t);
        v += (next - v) * t;
    }
    if (step != nullptr)
        *step = k;
    return std::clamp (v, -1.0, 1.0);
}

void ZhiaEngine::applyModulation() noexcept
{
    const auto& table = paramTable();
    const std::size_t count = table.size();
    // Snapshots handed over by another thread.
    for (int k = 0; k < kSnapshots; ++k)
    {
        const auto kk = (std::size_t) k;
        int expected = 2;
        if (snapState[kk].compare_exchange_strong (expected, 3, std::memory_order_acq_rel))
        {
            std::memcpy (snapshot[kk].data(), snapStaging[kk].data(), sizeof (float) * count);
            snapValid[kk] = snapStagingValid[kk];
            snapState[kk].store (0, std::memory_order_release);
            for (std::size_t p = 0; p < count; ++p)
                snapshotNorm[kk][p] = table[p].kind == ParamKind::Float ? (float) toNormalised (table[p], snapshot[kk][p]) : 0.0f;
            snapChanged = true;
        }
    }
    const auto& md = hostParams.modulation;
    const auto& dest = modDestinationTableIndex();
    bool slotsOn = false;
    matrixUsesLfo1 = matrixUsesLfo2 = matrixUsesEnv = false;
    for (const auto& s : md.slot)
        if (s.source > 0 && s.source < (int) ModSource::Count && s.destination > 0 && s.destination <= (int) dest.size() && s.amount != 0.0)
        {
            slotsOn = true;
            matrixUsesLfo1 = matrixUsesLfo1 || s.source == (int) ModSource::Lfo1;
            matrixUsesLfo2 = matrixUsesLfo2 || s.source == (int) ModSource::Lfo2;
            matrixUsesEnv = matrixUsesEnv || s.source == (int) ModSource::Envelope;
        }
    const bool morph = md.morphOn && (snapValid[0] || snapValid[1] || snapValid[2]);
    if (! haveHostValues || (! slotsOn && ! morph))
    {
        if (modActive)
        {
            modActive = false;
            applyParameters (hostParams);
        }
        return;
    }
    modActive = true;
    int step = -1;
    srcValue[(std::size_t) ModSource::Lfo1] = lastLfo1;
    srcValue[(std::size_t) ModSource::Lfo2] = lastLfo2;
    srcValue[(std::size_t) ModSource::Envelope] = lastEnv;
    srcValue[(std::size_t) ModSource::Sequencer] = sequencerValue (&step);
    srcValue[(std::size_t) ModSource::Velocity] = velocityValue;
    srcValue[(std::size_t) ModSource::Gate] = gate;
    srcValue[(std::size_t) ModSource::Note] = noteValue;
    seqStepNow = step;

    std::memcpy (effValues.data(), hostValues.data(), sizeof (float) * count);
    if (morph)
    {
        double m = md.morph;
        const auto mi = (std::size_t) morphTableIndex;
        for (const auto& s : md.slot)
            if (s.source > 0 && s.source < (int) ModSource::Count && s.destination > 0 && s.destination <= (int) dest.size() && s.amount != 0.0
                && dest[(std::size_t) s.destination - 1] == morphTableIndex)
                m = fromNormalised (table[mi], toNormalised (table[mi], m) + s.amount * srcValue[(std::size_t) s.source]);
        m = clamp01 (m);
        if (m != morphCachePosition || snapChanged || hostValuesVersion != morphCacheVersion)
        {
            const bool v0 = snapValid[0], v1 = snapValid[1], v2 = snapValid[2];
            for (std::size_t p = 0; p < count; ++p)
            {
                const float h = hostValues[p];
                if (morphExcluded[p] != 0)
                {
                    morphValues[p] = h;
                    continue;
                }
                const auto& spec = table[p];
                if (spec.kind == ParamKind::Float)
                {
                    const double hn = (v0 && v1 && v2) ? 0.0 : toNormalised (spec, h);
                    const double ua = v0 ? snapshotNorm[0][p] : hn, ub = v1 ? snapshotNorm[1][p] : hn, uc = v2 ? snapshotNorm[2][p] : hn;
                    const double u = m <= 0.5 ? ua + (ub - ua) * (2.0 * m) : ub + (uc - ub) * (2.0 * m - 1.0);
                    morphValues[p] = (float) fromNormalised (spec, u);
                }
                else
                {
                    const float a = v0 ? snapshot[0][p] : h, b = v1 ? snapshot[1][p] : h, c = v2 ? snapshot[2][p] : h;
                    morphValues[p] = m < 0.25 ? a : (m < 0.75 ? b : c);
                }
            }
            morphCachePosition = m;
            morphCacheVersion = hostValuesVersion;
            snapChanged = false;
        }
        std::memcpy (effValues.data(), morphValues.data(), sizeof (float) * count);
        morphNow = m;
    }
    for (const auto& s : md.slot)
    {
        if (! (s.source > 0 && s.source < (int) ModSource::Count && s.destination > 0 && s.destination <= (int) dest.size() && s.amount != 0.0))
            continue;
        const int k = dest[(std::size_t) s.destination - 1];
        if (k < 0 || k == morphTableIndex)
            continue;
        const auto& spec = table[(std::size_t) k];
        const double u = toNormalised (spec, effValues[(std::size_t) k]) + s.amount * srcValue[(std::size_t) s.source];
        effValues[(std::size_t) k] = (float) fromNormalised (spec, u);
    }
    EngineParams eff = hostParams;
    paramsFromValues (effValues.data(), count, eff);
    applyParameters (eff);
}

double ZhiaEngine::lfoValue (double ph) noexcept
{
    switch (params.modulation.lfoShape)
    {
        case 1: return 1.0 - 4.0 * std::abs (ph - 0.5);                                   // triangle
        case 2: return std::tanh (6.0 * std::sin (kTwoPi * ph)) / std::tanh (6.0);       // square (soft edges)
        case 3: return 2.0 * ph - 1.0;                                                     // saw (smoothed below)
        case 4: return lfoRandom;                                                          // random steps (smoothed below)
        default: return std::sin (kTwoPi * ph);
    }
}

void ZhiaEngine::processSubBlock (const float* const* in, float* const* out, int off, int n, int C, const Tap* tap,
                                  const float* const* sc, int scC) noexcept
{
    // Control-rate work happens on 32-sample boundaries of the global counter only (start of a
    // segment) or when a segment completes, never per host call: the output is then independent
    // of how the host partitions the stream.
    const bool segmentStart = (sampleCounter % (std::uint64_t) kSubBlock) == 0;
    const bool segmentEnd = ((sampleCounter + (std::uint64_t) n) % (std::uint64_t) kSubBlock) == 0;
    auto& act = slots[(std::size_t) active];
    const bool ms = C == 2 && isMidSideDomain (act.cfg.stereo);
    const auto& z = params.zhia;
    const auto tie = tieFor (z.transientMode);
    const double tieAmt = clamp01 (z.transientAmount);
    const bool acts = z.intelligence == IntelligenceMode::Adaptive || z.intelligence == IntelligenceMode::Conservative
                      || z.intelligence == IntelligenceMode::Creative;
    const double modeOffset = z.intelligence == IntelligenceMode::Conservative ? -3.0 : (z.intelligence == IntelligenceMode::Creative ? 6.0 : 0.0);
    ConflictMode scmMode = z.conflict;
    if (! acts && scmMode != ConflictMode::Off)
        scmMode = ConflictMode::Monitor;

    updateModuleParameters();

    for (int c = 0; c < kMaxChannels; ++c)
    {
        preEq[(std::size_t) c].configure (params.preEq);
        postEqY[(std::size_t) c].configure (params.postEq);
        postEqR[(std::size_t) c].configure (params.postEq);
    }
    {
        GraphicEq::Settings gs;
        gs.enabled = params.graphicEq.enabled;
        gs.layout = params.graphicEq.layout;
        gs.accurate = params.graphicEq.accurate;
        gs.gainDb = params.graphicEq.gainDb;
        if (params.graphicEq.position != appliedGeqPosition)
        {
            appliedGeqPosition = params.graphicEq.position; // its states belong to the other place
            graphicEq.reset();
        }
        graphicEq.configure (gs);
        DynamicEq::Settings ds;
        ds.enabled = params.dynamicEq.enabled;
        for (int k = 0; k < DynamicEq::kBands; ++k)
        {
            const auto& b = params.dynamicEq.band[(std::size_t) k];
            ds.band[(std::size_t) k] = { b.on, b.hz, b.q, b.rangeDb, b.thresholdDb, b.attackMs, b.releaseMs };
        }
        dynamicEq.setSettings (ds);
        if (segmentStart)
            dynamicEq.controlTick();
    }
    const bool geqPre = graphicEq.isActive() && params.graphicEq.position == 0;
    const bool geqPost = graphicEq.isActive() && params.graphicEq.position == 1;
    const bool deqOn = dynamicEq.isActive();
    if (std::memcmp (&params.harmonicEq, &appliedHarmEq, sizeof (HarmonicEqParams)) != 0)
    {
        appliedHarmEq = params.harmonicEq;
        for (int c = 0; c < kMaxChannels; ++c)
        {
            harmTilt[(std::size_t) c].setup (2000.0, std::clamp (appliedHarmEq.tiltDb, -12.0, 12.0), fs);
            harmLowCut[(std::size_t) c].setup (appliedHarmEq.lowCutHz > 20.5 ? FilterType::HighPass : FilterType::Off,
                                               std::clamp (appliedHarmEq.lowCutHz, 20.0, 0.45 * fs), 0.707, 0.0, fs);
            harmHighCut[(std::size_t) c].setup (appliedHarmEq.highCutHz < 19999.0 ? FilterType::LowPass : FilterType::Off,
                                                std::clamp (appliedHarmEq.highCutHz, 200.0, 0.45 * fs), 0.707, 0.0, fs);
        }
    }
    if (z.lowPreserveHz != appliedLowPreserve)
    {
        appliedLowPreserve = z.lowPreserveHz;
        for (auto& f : lowPreserve)
            f.setup (true, 4, std::clamp (z.lowPreserveHz, 20.0, 0.45 * fs), fs);
    }
    budget.setProfile (effectiveProfile (z));
    if (z.masking)
    {
        // Band weights: the fixed profile, or with Auto the profiles of the sources blended by
        // their probabilities (smooth, no switching).
        if (z.budgetProfile == BudgetProfile::Auto)
        {
            std::array<double, BarkBands::kBands> w {};
            const auto& pr = classifier.probabilities();
            static constexpr BudgetProfile bySource[SourceClassifier::kClasses] = { BudgetProfile::Harshness, BudgetProfile::Air, BudgetProfile::LowEnd,
                                                                                     BudgetProfile::Presence, BudgetProfile::Flat };
            for (int c = 0; c < SourceClassifier::kClasses; ++c)
            {
                const auto& wc = budget.bandWeights (bySource[c]);
                for (int k = 0; k < BarkBands::kBands; ++k)
                    w[(std::size_t) k] += pr[(std::size_t) c] * wc[(std::size_t) k];
            }
            masking.setWeights (w);
        }
        else
            masking.setWeights (budget.bandWeights (z.budgetProfile));
    }
    ceilingSettings.type = ShapeType::KneeClip;
    ceilingSettings.params.knee = 0.3;
    ceilingSettings.compensation = 1.0;
    ceilingSettings.antialias = params.antialias;
    ceilingSettings.adaaOrder = params.adaaOrder;
    const double ceilLin = params.ceilingEnabled ? dbToAmplitude (std::clamp (params.ceilingDb, -24.0, 0.0)) : 1000.0;
    ceilingSettings.drive = 1.0 / ceilLin;
    ceilingLimit = ceilLin;

    Block x {}, u {}, s {}, tauIn {};
    ModuleControl ctl;
    double mono[kSubBlock] {}, modMix[kSubBlock] {};
    const double link = act.cfg.stereo == StereoMode::DualMono ? 0.0 : clamp01 (params.stereoLink);
    // External side-chain: the transient / dynamic-drive detection (and optionally the modulation
    // envelope) read it instead of the input.
    const bool useSc = params.sidechain && sc != nullptr && scC > 0;
    const auto& md = params.modulation;
    const bool modOn = md.lfoDriveDb != 0.0 || md.lfoMix != 0.0 || md.lfoBias != 0.0 || md.envDriveDb != 0.0 || md.envMix != 0.0
                       || md.envBias != 0.0;
    // The matrix reads LFO 1 and the envelope too (their direct routings above may be off).
    const bool runLfoEnv = modOn || (modActive && (matrixUsesLfo1 || matrixUsesEnv));
    const double beatsPerSample = transport.bpm / 60.0 / fs;
    const double lfo1Beats = syncDivisionBeats (md.lfoDivision), lfo2Beats = syncDivisionBeats (md.lfo2Division);
    const double lfo2Step = std::clamp (md.lfo2RateHz, 0.001, 50.0) / fs;
    const double envAtt = std::exp (-1.0 / (std::max (0.1, md.envAttackMs) * 0.001 * fs));
    const double envRel = std::exp (-1.0 / (std::max (1.0, md.envReleaseMs) * 0.001 * fs));
    const double lfoStep = std::clamp (md.lfoRateHz, 0.001, 50.0) / fs;
    const double smooth = std::exp (-1.0 / (0.003 * fs));
    double lfoAtStart = 0.0, envAtStart = 0.0;

    atSegmentStart = segmentStart;
    for (int i = 0; i < n; ++i)
    {
        adaptGain[i] = adaptSm.step();
        chordAmount[i] = chordSm.step();
    }
    for (int i = 0; i < n; ++i)
    {
        const double g = inGain.step(), adapt = adaptGain[i];
        double peakAbs = 0.0;
        for (int c = 0; c < C; ++c)
        {
            // NaN/Inf become 0; absurd values (beyond +36 dBFS) are clamped before any state sees them.
            u[c][i] = std::clamp (sanitise ((double) in[c][off + i]), -64.0, 64.0);
            x[c][i] = u[c][i] * g;
            peakAbs = std::max (peakAbs, std::abs (x[c][i]));
            blockInPeak = std::max (blockInPeak, std::abs (u[c][i]));
            blockInSq += u[c][i] * u[c][i];
        }
        mono[i] = C == 2 ? 0.5 * (x[0][i] + x[1][i]) : x[0][i];
        classifier.push (mono[i]);
        if (tap != nullptr)
            for (int c = 0; c < 2; ++c)
                if (tap->input[(std::size_t) c] != nullptr)
                    tap->input[(std::size_t) c][off + i] = (float) x[std::min (c, C - 1)][i];
        // The detectors hear what the chain hears: the input after ADAPT.
        peakAbs *= adapt;
        double detIn[kMaxChannels] { std::abs (x[0][i]) * adapt, C == 2 ? std::abs (x[1][i]) * adapt : 0.0 };
        if (useSc)
        {
            double scPeak = 0.0;
            for (int c = 0; c < C; ++c)
            {
                detIn[c] = std::abs (std::clamp (sanitise ((double) sc[std::min (c, scC - 1)][off + i]), -64.0, 64.0));
                scPeak = std::max (scPeak, detIn[c]);
            }
            peakAbs = scPeak;
        }
        // Beat clock: the host position while playing, free at the host tempo when stopped.
        if (transport.playing)
            beatClock = ppqAnchor + (double) (sampleCounter + (std::uint64_t) i) * anchorBps;
        else
            beatClock += beatsPerSample;
        if (midiNext < midiCount)
            handleMidi (off + i);
        gate = gateTarget + gateCoeff * (gate - gateTarget);
        // Modulation sources: LFO (smoothed for the shapes with steps) and envelope follower.
        double lfo = 0.0, env = 0.0;
        if (runLfoEnv)
        {
            bool wrapped = false;
            if (md.lfoSync)
            {
                double ph = (beatClock - beatOrigin) / lfo1Beats;
                ph -= std::floor (ph);
                wrapped = ph < lfoPhase;
                lfoPhase = ph;
            }
            else
            {
                lfoPhase += lfoStep;
                if (lfoPhase >= 1.0)
                {
                    lfoPhase -= 1.0;
                    wrapped = true;
                }
            }
            if (wrapped)
            {
                lfoSeed ^= lfoSeed << 13;
                lfoSeed ^= lfoSeed >> 17;
                lfoSeed ^= lfoSeed << 5;
                lfoRandom = ((double) lfoSeed / 4294967296.0) * 2.0 - 1.0;
            }
            const double raw = lfoValue (lfoPhase);
            lfoRandomSmooth = raw + smooth * (lfoRandomSmooth - raw);
            lfo = md.lfoShape >= 2 ? lfoRandomSmooth : raw;
            const double envDet = (md.envSource == 1 && useSc) ? 0.5 * (detIn[0] + detIn[C - 1]) : 0.5 * (std::abs (x[0][i]) + std::abs (x[C - 1][i])) * adapt;
            modEnv = envDet + (envDet > modEnv ? envAtt : envRel) * (modEnv - envDet);
            env = std::clamp ((amplitudeToDb (modEnv) + 48.0) / 48.0, 0.0, 1.0);
            if (modOn)
            {
                modMix[i] = lfo * md.lfoMix + env * md.envMix;
                if (i == 0)
                {
                    lfoAtStart = lfo;
                    envAtStart = env;
                }
            }
            lastLfo1 = lfo;
            lastEnv = env;
        }
        if (modActive && matrixUsesLfo2)
        {
            bool wrapped = false;
            if (md.lfo2Sync)
            {
                double ph = (beatClock - beatOrigin) / lfo2Beats;
                ph -= std::floor (ph);
                wrapped = ph < lfo2Phase;
                lfo2Phase = ph;
            }
            else
            {
                lfo2Phase += lfo2Step;
                if (lfo2Phase >= 1.0)
                {
                    lfo2Phase -= 1.0;
                    wrapped = true;
                }
            }
            if (wrapped)
            {
                lfo2Seed ^= lfo2Seed << 13;
                lfo2Seed ^= lfo2Seed >> 17;
                lfo2Seed ^= lfo2Seed << 5;
                lfo2Random = ((double) lfo2Seed / 4294967296.0) * 2.0 - 1.0;
            }
            const double raw = shapeValue (md.lfo2Shape, lfo2Phase, lfo2Random);
            lfo2Smooth = raw + smooth * (lfo2Smooth - raw);
            lastLfo2 = md.lfo2Shape >= 2 ? lfo2Smooth : raw;
        }
        const double modDrive = modOn ? lfo * md.lfoDriveDb + env * md.envDriveDb : 0.0;
        for (int c = 0; c < C; ++c)
        {
            const double det = link * peakAbs + (1.0 - link) * detIn[c];
            const double tau = transient[(std::size_t) c].process (det);
            ctl.transient[(std::size_t) c][(std::size_t) i] = tau;
            tauIn[c][i] = tau;
            blockTransient = std::max (blockTransient, tau);
            const auto& td = transient[(std::size_t) c];
            const double dhee = clamp01 (z.dynamicsAmount)
                                * (z.attackDriveDb * tau + z.sustainDriveDb * (1.0 - tau) + z.lowLevelDb * td.lowLevelIndex()
                                   - 12.0 * clamp01 (z.peakGuard) * td.peakIndex());
            const double tieOff = tieAmt * (tie.attackDb * tau + tie.sustainDb * (1.0 - tau));
            ctl.driveOffsetDb[(std::size_t) c][(std::size_t) i] = dhee + tieOff - budget.reduction + modDrive;
        }
        if (C == 1)
        {
            ctl.transient[1][(std::size_t) i] = ctl.transient[0][(std::size_t) i];
            ctl.driveOffsetDb[1][(std::size_t) i] = ctl.driveOffsetDb[0][(std::size_t) i];
        }
        if (ms)
        {
            s[0][i] = 0.5 * (x[0][i] + x[1][i]) * adapt;
            s[1][i] = 0.5 * (x[0][i] - x[1][i]) * adapt;
        }
        else
        {
            for (int c = 0; c < C; ++c)
                s[c][i] = x[c][i] * adapt;
        }
        for (int c = 0; c < C; ++c)
        {
            s[c][i] = preEq[(std::size_t) c].process (s[c][i]);
            if (geqPre)
                s[c][i] = graphicEq.process (c, s[c][i]);
        }
    }
    descriptors.process (mono, n);
    if (C == 2)
    {
        ctl.channelDriveDb = { std::clamp (params.channelOffsetDb, -12.0, 12.0), -std::clamp (params.channelOffsetDb, -12.0, 12.0) };
        ctl.channelBias = { 0.15 * clamp01 (params.harmonicSpread), -0.15 * clamp01 (params.harmonicSpread) };
    }
    if (modOn)
    {
        const double biasMod = 0.5 * (lfoAtStart * md.lfoBias + envAtStart * md.envBias); // control rate
        for (auto& b : ctl.channelBias)
            b = std::clamp (b + biasMod, -0.6, 0.6);
    }
    ctl.excitation = dbToAmplitude (-budget.reduction);
    ctl.controlTick = segmentStart;

    // The graph: the active slot, and during a transition the incoming one (pre-rolled, then
    // crossfaded in).
    SlotIO A, B;
    processSlot (act, s, x, u, tauIn, ctl, C, n, A);
    const bool transitioning = phase != Phase::Steady && slots[(std::size_t) (1 - active)].valid;
    if (transitioning)
    {
        processSlot (slots[(std::size_t) (1 - active)], s, x, u, tauIn, ctl, C, n, B);
        if (phase == Phase::Fade)
            for (int i = 0; i < n; ++i)
            {
                const double cf = std::min (1.0, (double) (fadePos + i + 1) / (double) fadeLength);
                for (int c = 0; c < C; ++c)
                {
                    A.y[c][i] += cf * (B.y[c][i] - A.y[c][i]);
                    A.r[c][i] += cf * (B.r[c][i] - A.r[c][i]);
                    A.mon[c][i] += cf * (B.mon[c][i] - A.mon[c][i]);
                    A.dm[c][i] += cf * (B.dm[c][i] - A.dm[c][i]);
                    A.db[c][i] += cf * (B.db[c][i] - A.db[c][i]);
                    A.an[c][i] += cf * (B.an[c][i] - A.an[c][i]);
                    A.tau[c][i] += cf * (B.tau[c][i] - A.tau[c][i]);
                }
            }
    }

    // Generated components, conflict management, harmonic EQ, reconstruction.
    Block wet {}, gen {}, monOut {};
    const double budgetDb = std::clamp (z.budgetDb, -60.0, 0.0) + modeOffset;
    const double scmThreshold = std::clamp (z.conflictThresholdDb, -40.0, 12.0) + modeOffset;
    for (int i = 0; i < n; ++i)
    {
        const double h = harmonicsSm.step();
        const double trim = budget.nextTrim();
        double dRaw[kMaxChannels] {}, rrv[kMaxChannels] {}, gNow[kMaxChannels] {}, dPre[kMaxChannels] {};
        for (int c = 0; c < C; ++c)
        {
            const double yy = postEqY[(std::size_t) c].process (A.y[c][i]);
            const double rr = postEqR[(std::size_t) c].process (A.r[c][i]);
            double d = yy - rr;
            dPre[c] = d;
            if (scmMode != ConflictMode::Off)
                d = conflict.process (c, d, rr);
            d = harmHighCut[(std::size_t) c].process (harmLowCut[(std::size_t) c].process (harmTilt[(std::size_t) c].process (d)));
            if (appliedLowPreserve >= 20.0)
                d = lowPreserve[(std::size_t) c].process (d);
            dRaw[c] = h * d;
            rrv[c] = rr;
            gen[c][i] = gNow[c] = dRaw[c] * trim;
            wet[c][i] = rr + gen[c][i];
            monOut[c][i] = A.mon[c][i];
            blockGenSq += gen[c][i] * gen[c][i];
            blockRefSq += rr * rr;
        }
        // The budget measures the generated components before its own trim (drive control loop,
        // then the trim by the remaining excess); the unweighted meter sees the final ones.
        budget.measure (dRaw, rrv, C);
        budget.observe (gNow, rrv, C);
        if (z.masking)
        {
            // What is heard: left and right (the M/S domain is decoded first).
            if (ms)
            {
                const double r0 = rrv[0], r1 = rrv[1], p0 = dPre[0], p1 = dPre[1], q0 = dRaw[0], q1 = dRaw[1];
                const double rl[2] = { r0 + r1, r0 - r1 }, pl[2] = { p0 + p1, p0 - p1 }, ql[2] = { q0 + q1, q0 - q1 };
                masking.push (rl, pl, ql, 2);
            }
            else
                masking.push (rrv, dPre, dRaw, C);
        }
        if (ms)
        {
            const double m0 = wet[0][i], s0 = wet[1][i];
            wet[0][i] = m0 + s0;
            wet[1][i] = m0 - s0;
            const double gm = gen[0][i], gs = gen[1][i];
            gen[0][i] = gm + gs;
            gen[1][i] = gm - gs;
            const double mm = monOut[0][i], msd = monOut[1][i];
            monOut[0][i] = mm + msd;
            monOut[1][i] = mm - msd;
        }
    }

    // Monitor, mix, auto gain, output, ceiling, bypass, structural fade.
    Block o {}, fin {};
    const double bypassTarget = params.bypass ? 1.0 : 0.0;
    for (int i = 0; i < n; ++i)
    {
        const double mx = clamp01 (mixSm.step() + modMix[i]);
        for (int c = 0; c < C; ++c)
        {
            const double tau = A.tau[c][i];
            const double m = mx * (1.0 - tieAmt * tie.dryBlend * tau);
            switch (params.monitor)
            {
                case MonitorMode::Delta:           o[c][i] = m * (wet[c][i] - A.dm[c][i]); break;
                case MonitorMode::Harmonics:       o[c][i] = gen[c][i]; break;
                case MonitorMode::ModuleHarmonics: o[c][i] = monOut[c][i]; break;
                default:
                    o[c][i] = A.dm[c][i] + m * (wet[c][i] - A.dm[c][i]);
                    o[c][i] *= 1.0 + tieAmt * tie.punch * tau;
                    break;
            }
        }
        // Output EQs (Normal monitoring only, so the monitors stay truthful); before the loudness
        // measurement, so Auto Gain compensates them.
        if (params.monitor == MonitorMode::Normal && (geqPost || deqOn))
        {
            double v[kMaxChannels] = { o[0][i], C == 2 ? o[1][i] : 0.0 };
            if (geqPost)
                for (int c = 0; c < C; ++c)
                    v[c] = graphicEq.process (c, v[c]);
            if (deqOn)
                dynamicEq.process (v, C);
            for (int c = 0; c < C; ++c)
                o[c][i] = v[c];
        }
    }
    {
        const double* dmp[kMaxChannels] = { A.dm[0], A.dm[1] };
        const double* op[kMaxChannels] = { o[0], o[1] };
        loudIn.process (dmp, C, n);
        loudOut.process (op, C, n);
    }
    const bool autoOn = params.autoGain && params.monitor == MonitorMode::Normal;
    for (int i = 0; i < n; ++i)
    {
        const double ag = autoGainSm.step();
        if (autoOn && ag != lastAutoGainDb) // the smoother settles exactly: skip the exp when it has
        {
            lastAutoGainDb = ag;
            lastAutoGainLin = dbToAmplitude (ag);
        }
        const double og = outGain.step() * (autoOn ? lastAutoGainLin : 1.0);
        if (bypassFade < bypassTarget)
            bypassFade = std::min (bypassTarget, bypassFade + bypassStep);
        else if (bypassFade > bypassTarget)
            bypassFade = std::max (bypassTarget, bypassFade - bypassStep);
        if (structState < 0)
        {
            structFade -= structStep;
            if (structFade <= 0.0)
                structFade = 0.0;
        }
        else if (structState > 0)
        {
            structFade += structStep;
            if (structFade >= 1.0)
            {
                structFade = 1.0;
                structState = 0;
            }
        }
        double lr[kMaxChannels] {};
        for (int c = 0; c < C; ++c)
        {
            double v = ceiling[(std::size_t) c].process (o[c][i] * og, ceilingSettings);
            // The antialiased knee can overshoot by a fraction of a dB on sharp edges (its linear
            // part and its averaged residual do not cancel exactly within one sample); the ceiling
            // is a promise, so the rare overshoot is clamped.
            v = std::clamp (v, -ceilingLimit, ceilingLimit);
            v = v + bypassFade * (A.db[c][i] - v);
            v *= structFade;
            out[c][off + i] = (float) v;
            fin[c][i] = v;
            lr[c] = v;
            blockOutPeak = std::max (blockOutPeak, std::abs (v));
            blockOutSq += v * v;
            blockDc += v;
        }
        if (C == 2)
        {
            blockLR += lr[0] * lr[1];
            blockLL += lr[0] * lr[0];
            blockRR += lr[1] * lr[1];
        }
        if (tap != nullptr)
            for (int c = 0; c < 2; ++c)
            {
                const int cc = std::min (c, C - 1);
                if (tap->output[(std::size_t) c] != nullptr)
                    tap->output[(std::size_t) c][off + i] = (float) lr[cc];
                if (tap->generated[(std::size_t) c] != nullptr)
                    tap->generated[(std::size_t) c][off + i] = (float) gen[cc][i];
                if (tap->analysis[(std::size_t) c] != nullptr)
                    tap->analysis[(std::size_t) c][off + i] = (float) (analysisKind == AnalysisKind::Output ? lr[cc] : A.an[cc][i]);
            }
    }
    {
        const double* fp[kMaxChannels] = { fin[0], fin[1] };
        loudFinal.process (fp, C, n);
        truePeak.process (fp, C, n);
    }
    if (segmentEnd)
    {
        budget.setMasked (z.masking, masking.audibleRatioDb());
        budget.update (kSubBlock, budgetDb, acts && z.budgetEnabled);
        if (scmMode != ConflictMode::Off)
        {
            double regionDb[ConflictManager::kRegions] {};
            for (int k = 0; k < ConflictManager::kRegions; ++k)
                regionDb[k] = masking.regionAudibleDb (k);
            conflict.update (kSubBlock, scmMode, scmThreshold, z.masking ? regionDb : nullptr);
        }
        // The new auto-gain target applies from the next segment on (partition independent).
        const double lin = loudIn.gatedLufs(), lout = loudOut.gatedLufs();
        if (lin > -70.0 && lout > -90.0)
            autoGainSm.target = std::clamp (lin - lout, -24.0, 24.0);
    }

    // Transition bookkeeping (phase changes only at segment ends: partition independent).
    if (transitioning)
    {
        if (phase == Phase::PreRoll)
        {
            phaseLeft -= n;
            if (phaseLeft <= 0 && segmentEnd)
            {
                phase = Phase::Fade;
                fadePos = 0;
            }
        }
        else if (phase == Phase::Fade)
        {
            fadePos += n;
            if (fadePos >= fadeLength && segmentEnd)
            {
                slots[(std::size_t) active].valid = false;
                active = 1 - active;
                phase = Phase::Steady;
                // The shared output ceiling follows the slot that is now heard alone.
                ceilingSettings.zeroDelay = slots[(std::size_t) active].cfg.zero;
            }
        }
    }
    blockSamples += n;
}

BudgetProfile ZhiaEngine::effectiveProfile (const ZhiaParams& z) const noexcept
{
    if (z.budgetProfile != BudgetProfile::Auto)
        return z.budgetProfile;
    switch (classifier.source())
    {
        case SourceClassifier::Vocal:      return BudgetProfile::Harshness;
        case SourceClassifier::Drums:      return BudgetProfile::Air;
        case SourceClassifier::Bass:       return BudgetProfile::LowEnd;
        case SourceClassifier::Instrument: return BudgetProfile::Presence;
        default:                           return BudgetProfile::Flat;
    }
}

void ZhiaEngine::submitUserCabinet (const float* taps, int numTaps) noexcept
{
    int expected = 0;
    if (! cabStagingState.compare_exchange_strong (expected, 1))
    {
        expected = 2; // replace an unconsumed response
        if (! cabStagingState.compare_exchange_strong (expected, 1))
            return;   // the audio thread is reading it right now: the caller may retry
    }
    const int n = std::clamp (numTaps, 0, (int) cabStaging.size());
    for (int i = 0; i < n; ++i)
        cabStaging[(std::size_t) i] = (double) taps[i];
    cabStagingTaps = n;
    cabStagingState.store (2, std::memory_order_release);
}

void ZhiaEngine::process (float* const* io, int numChannels, int numSamples, const Tap* tap, const float* const* sidechain,
                          int sidechainChannels) noexcept
{
    const int C = std::clamp (std::min (numChannels, preparedChannels), 1, kMaxChannels);
    if (numSamples <= 0)
        return;
    ScopedFlushDenormals noDenormals;
    blockInSq = blockOutSq = blockLR = blockLL = blockRR = blockDc = 0.0;
    blockInPeak = blockOutPeak = blockGenSq = blockRefSq = blockTransient = 0.0;
    blockSamples = 0;
    callStartSample = sampleCounter;
    {
        const int req = analysisRequest.load (std::memory_order_relaxed);
        analysisKind = (AnalysisKind) std::clamp (req & 0xFF, 0, (int) AnalysisKind::ModuleGenerated);
        analysisBand = ((req >> 8) & 0xFF) - 1;
        analysisModule = std::clamp ((req >> 16) & 0xFF, 0, kNumModules - 1);
        if (integratedReset.exchange (false, std::memory_order_relaxed))
        {
            loudIn.resetIntegrated();
            loudFinal.resetIntegrated();
        }
    }
    if (pendingOffline && chordGraphsMissing())
        allocateChordGraphs(); // an offline render may allocate: the feature starts at once
    auto shared = [] (const Slot& s) { return s.cfg.bands >= 2 || (s.cfg.chords != 0 && s.chords->running()); }; // more than one job
    const bool threaded = params.multithreading && workers.size() > 0
                          && (shared (slots[(std::size_t) active]) || (phase != Phase::Steady && shared (slots[(std::size_t) (1 - active)])));
    if (threaded)
        workers.beginCall();
    if (transport.playing)
    {
        const double bps = transport.bpm / 60.0 / fs;
        const double anchor = transport.ppq - (double) callStartSample * bps;
        if (! anchorValid || bps != anchorBps || std::abs (anchor - ppqAnchor) > 1.0e-6)
        {
            ppqAnchor = anchor;
            anchorBps = bps;
            anchorValid = true;
        }
    }
    else
        anchorValid = false;
    // MIDI notes in time order (stable: same-offset events keep their order).
    for (int a = 1; a < midiCount; ++a)
        for (int b = a; b > 0 && midi[(std::size_t) b].offset < midi[(std::size_t) b - 1].offset; --b)
            std::swap (midi[(std::size_t) b], midi[(std::size_t) b - 1]);
    midiNext = 0;

    int offset = 0;
    while (offset < numSamples)
    {
        if ((sampleCounter % (std::uint64_t) kSubBlock) == 0)
        {
            if (const int ready = chordBands.load (std::memory_order_acquire); ready != chordBandsSeen)
            {
                chordBandsSeen = ready; // new graph copies: they get every parameter, then the feature can start
                forceChordUpdate = true;
                applyParameters (params);
            }
            applyModulation();
            updateModuleParameters();
            // Stereo-mode change: fade out, apply between sub-blocks, fade in.
            if (structState < 0 && structFade <= 0.0)
            {
                if (hasRequest)
                {
                    applyConfig (slots[(std::size_t) active], requested);
                    hasRequest = false;
                }
                slots[(std::size_t) (1 - active)].valid = false;
                phase = Phase::Steady;
                latency = slots[(std::size_t) active].latency() + outputDelay (slots[(std::size_t) active].cfg.zero);
                ceilingSettings.zeroDelay = slots[(std::size_t) active].cfg.zero;
                meters.latency = latency;
                structState = 1;
            }
            startTransitionIfNeeded();
        }
        const int toBoundary = kSubBlock - (int) (sampleCounter % (std::uint64_t) kSubBlock);
        const int n = std::min (toBoundary, numSamples - offset);
        if ((sampleCounter % (std::uint64_t) kSubBlock) == 0 && cabStagingState.load (std::memory_order_acquire) == 2)
        {
            int expected = 2;
            if (cabStagingState.compare_exchange_strong (expected, 3))
            {
                for (auto& sl : slots)
                    sl.cabinet.setUserResponse (cabStaging.data(), cabStagingTaps);
                cabStagingState.store (0, std::memory_order_release);
            }
        }
        processSubBlock (io, io, offset, n, C, tap, sidechain, sidechainChannels);
        sampleCounter += (std::uint64_t) n;
        offset += n;
    }

    workers.endCall();
    handleMidi (std::numeric_limits<int>::max()); // notes past the end of the call
    midiCount = midiNext = 0;
    const double denom = (double) std::max (1, blockSamples * C);
    meters.inPeak[0] = meters.inPeak[1] = (float) blockInPeak;
    meters.outPeak[0] = meters.outPeak[1] = (float) blockOutPeak;
    meters.inRmsDb = (float) powerToDb (blockInSq / denom);
    meters.outRmsDb = (float) powerToDb (blockOutSq / denom);
    meters.inLufsM = (float) loudIn.momentaryLufs();
    meters.outLufsM = (float) loudFinal.momentaryLufs();
    meters.inLufsS = (float) loudIn.shortTermLufs();
    meters.outLufsS = (float) loudFinal.shortTermLufs();
    meters.crestInDb = (float) (amplitudeToDb (blockInPeak) - powerToDb (blockInSq / denom));
    meters.crestOutDb = (float) (amplitudeToDb (blockOutPeak) - powerToDb (blockOutSq / denom));
    meters.correlation = (float) ((blockLL > 1.0e-12 && blockRR > 1.0e-12) ? blockLR / std::sqrt (blockLL * blockRR) : 1.0);
    meters.dcOut = (float) (blockDc / denom);
    // Generated energy relative to the linear reference; when the reference vanishes (full-depth
    // ring modulation, rectifiers: no linear component) the ratio is capped at +60 dB, not hidden.
    meters.harmonicRatioDb = (float) (blockGenSq <= 1.0e-12 ? -120.0
                                                            : std::min (60.0, powerToDb (blockGenSq) - powerToDb (std::max (blockRefSq, blockGenSq * 1.0e-6))));
    meters.generatedDb = (float) budget.generatedDb();
    meters.generatedEnergy = blockGenSq;
    meters.referenceEnergy = blockRefSq;
    meters.budgetReductionDb = (float) budget.reduction;
    meters.budgetTrimDb = (float) budget.trimDb();
    meters.budgetRatioDb = (float) (budget.ratioDb + budget.trimDb());
    for (int k = 0; k < ConflictManager::kRegions; ++k)
    {
        meters.conflictGainDb[k] = (float) conflict.gainDb[(std::size_t) k];
        meters.conflictExcessDb[k] = (float) conflict.excessDb[(std::size_t) k];
    }
    const auto& b0 = slots[(std::size_t) active].band[0];
    for (int m = 0; m < kNumModules; ++m)
        meters.moduleActivityDb[m] = (float) powerToDb (b0.module[(std::size_t) m]->activity());
    meters.transient = (float) blockTransient;
    meters.autoGainDb = (float) autoGainSm.current;
    meters.exciterAdaptive = (float) b0.exciter.adaptiveGain();
    meters.centroidHz = (float) descriptors.centroid;
    meters.flatness = (float) descriptors.flatness;
    meters.flux = (float) descriptors.flux;
    meters.outTruePeakDb = (float) amplitudeToDb (truePeak.take());
    meters.inLufsI = (float) loudIn.integratedLufs();
    meters.outLufsI = (float) loudFinal.integratedLufs();
    meters.maskingOn = params.zhia.masking;
    meters.audibleDb = (float) masking.audibleRatioDb();
    meters.maskedShare = (float) masking.maskedFraction();
    for (int k = 0; k < BarkBands::kBands; ++k)
    {
        meters.maskThresholdDb[k] = (float) masking.thresholdDb[(std::size_t) k];
        meters.maskReferenceDb[k] = (float) masking.referenceDb[(std::size_t) k];
        meters.maskGeneratedDb[k] = (float) masking.generatedDb[(std::size_t) k];
    }
    meters.modActive = modActive;
    for (int k = 0; k < (int) ModSource::Count; ++k)
        meters.modValue[k] = (float) srcValue[(std::size_t) k];
    meters.morphPosition = (float) morphNow;
    meters.seqStep = modActive ? seqStepNow : -1;
    meters.source = classifier.source();
    meters.sourceConfidence = (float) classifier.confidence();
    for (int k = 0; k < SourceClassifier::kClasses; ++k)
        meters.sourceProbability[k] = (float) classifier.probabilities()[(std::size_t) k];
    meters.latency = latency;
    meters.fading = inTransition();
    meters.adaptDb = (float) amplitudeToDb (adaptSm.current);
    const auto& now = slots[(std::size_t) active];
    meters.chordsOn = now.cfg.chords != 0;
    meters.chordNotes = 0;
    meters.chordTrust = meters.chordMatchDb = 0.0f;
    if (meters.chordsOn)
    {
        const auto& g = *now.chords;
        for (int k = 0; k < g.splitter.noteCount(); ++k)
            if (const auto& nt = g.splitter.note (k); nt.confirmed)
                meters.chordNote[meters.chordNotes++] = { (float) nt.f0, (float) nt.energy, nt.stream };
        meters.chordTrust = (float) (g.trust[0] * g.opening);
        meters.chordMatchDb = (float) amplitudeToDb (g.match);
    }
}

} // namespace zygote::distort::dsp
