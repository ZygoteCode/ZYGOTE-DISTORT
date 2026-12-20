#include "DSP/Engine/ZhiaEngine.h"

#include "DSP/Core/Denormals.h"

#include <cstring>

namespace zygote::distort::dsp
{
namespace
{
    constexpr int kDelayCapacity = 1024;
    constexpr double kGainTauS = 0.010;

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
} // namespace

ZhiaEngine::ZhiaEngine()
{
    for (auto& b : bands)
    {
        b.module[(std::size_t) ModuleId::Distortion] = &b.distortion;
        b.module[(std::size_t) ModuleId::Driver] = &b.driver;
        b.module[(std::size_t) ModuleId::Exciter] = &b.exciter;
        b.module[(std::size_t) ModuleId::Saturator] = &b.saturator;
    }
}

//==================================================================================================
int ZhiaEngine::stagesFor (ModuleId m, int choice) const noexcept
{
    if (choice >= 1)
        return std::clamp (choice - 1, 0, Oversampler::kMaxStages);
    // Auto: aim at about 4x 48 kHz for the hard nonlinearities of the Distortion engine and about
    // 2x 48 kHz elsewhere (with ADAA on), never changing during playback (decided per sample rate).
    if (fs < 60000.0)
        return m == ModuleId::Distortion ? 2 : 1;
    if (fs < 120000.0)
        return m == ModuleId::Distortion ? 1 : 0;
    return 0;
}

ZhiaEngine::Config ZhiaEngine::configFor (const EngineParams& p) const noexcept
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
    c.stages = { stagesFor (ModuleId::Distortion, p.distortion.common.oversampling), stagesFor (ModuleId::Driver, p.driver.common.oversampling),
                 stagesFor (ModuleId::Exciter, p.exciter.common.oversampling), stagesFor (ModuleId::Saturator, p.saturator.common.oversampling) };
    c.quality = std::clamp (p.oversamplingQuality, 0, (int) OversamplingQuality::Count - 1);
    c.bands = std::clamp (p.bands, 1, kMaxBands);
    c.crossoverOrder = p.crossoverOrder >= 8 ? 8 : 4;
    c.stereo = (int) p.stereo < (int) StereoMode::Count ? p.stereo : StereoMode::Stereo;
    return c;
}

int ZhiaEngine::chainLatency (const Config& c) const noexcept
{
    std::array<int, kNumModules> L {};
    for (int m = 0; m < kNumModules; ++m)
        L[(std::size_t) m] = c.enabled[(std::size_t) m]
                                 ? bands[0].module[(std::size_t) m]->latencyFor (c.stages[(std::size_t) m], (OversamplingQuality) c.quality)
                                 : 0;
    switch (c.topology)
    {
        case Topology::Parallel:
            return *std::max_element (L.begin(), L.end());
        case Topology::Split:
        {
            int a = 0, b = 0;
            for (int m = 0; m < kNumModules; ++m)
                (c.lane[(std::size_t) m] == 0 ? a : b) += L[(std::size_t) m];
            return std::max (a, b);
        }
        default:
        {
            int s = 0;
            for (int v : L)
                s += v;
            return s;
        }
    }
}

int ZhiaEngine::latencyFor (const EngineParams& p) const noexcept { return chainLatency (configFor (p)) + 1; }

//==================================================================================================
void ZhiaEngine::prepare (double sampleRate, int /*maxBlockSize*/, int numChannels)
{
    fs = sampleRate > 0.0 ? sampleRate : 48000.0;
    preparedChannels = std::clamp (numChannels, 1, kMaxChannels);
    for (auto& b : bands)
    {
        for (auto* m : b.module)
            m->prepare (fs);
        for (auto& row : b.padW) for (auto& d : row) d.prepare (kDelayCapacity);
        for (auto& row : b.padT) for (auto& d : row) d.prepare (kDelayCapacity);
        for (auto& row : b.laneW) for (auto& d : row) d.prepare (kDelayCapacity);
        for (auto& row : b.laneT) for (auto& d : row) d.prepare (kDelayCapacity);
        for (auto& d : b.dry) d.prepare (kDelayCapacity);
        b.mix.setTimeConstant (kGainTauS, fs);
        b.out.setTimeConstant (kGainTauS, fs);
        b.gate.setTimeConstant (0.005, fs);
    }
    for (int c = 0; c < kMaxChannels; ++c)
    {
        preEq[(std::size_t) c].prepare (fs);
        postEqY[(std::size_t) c].prepare (fs);
        postEqR[(std::size_t) c].prepare (fs);
        dryMix[(std::size_t) c].prepare (kDelayCapacity);
        dryBypass[(std::size_t) c].prepare (kDelayCapacity);
        transientDelay[(std::size_t) c].prepare (kDelayCapacity);
        transient[(std::size_t) c].prepare (fs);
    }
    descriptors.prepare (fs);
    loudIn.prepare (fs);
    loudOut.prepare (fs);
    loudFinal.prepare (fs);
    budget.prepare (fs);
    conflict.prepare (fs);
    inGain.setTimeConstant (kGainTauS, fs);
    outGain.setTimeConstant (kGainTauS, fs);
    mixSm.setTimeConstant (kGainTauS, fs);
    harmonicsSm.setTimeConstant (kGainTauS, fs);
    autoGainSm.setTimeConstant (1.0, fs);
    bypassStep = 1.0 / (0.020 * fs);
    structStep = 1.0 / (0.005 * fs);
    ceilingSettings.version = HarmonicShaper::nextVersion();
    appliedLowPreserve = -1.0;
    appliedHarmEq.tiltDb = 1.0e9; // force the first configuration
    appliedCrossover.fill (-1.0);
    prepared = true;
    setParameters (params);
    current = configFor (params);
    applyConfig (current);
    pendingChange = false;
    reset();
}

void ZhiaEngine::reset() noexcept
{
    for (auto& b : bands)
    {
        for (auto* m : b.module)
            m->reset();
        for (auto& row : b.padW) for (auto& d : row) d.reset();
        for (auto& row : b.padT) for (auto& d : row) d.reset();
        for (auto& row : b.laneW) for (auto& d : row) d.reset();
        for (auto& row : b.laneT) for (auto& d : row) d.reset();
        for (auto& d : b.dry) d.reset();
        b.mix.snap();
        b.out.snap();
        b.gate.snap();
    }
    for (int c = 0; c < kMaxChannels; ++c)
    {
        splitter[(std::size_t) c].reset();
        preEq[(std::size_t) c].reset();
        postEqY[(std::size_t) c].reset();
        postEqR[(std::size_t) c].reset();
        harmTilt[(std::size_t) c].reset();
        harmLowCut[(std::size_t) c].reset();
        harmHighCut[(std::size_t) c].reset();
        lowPreserve[(std::size_t) c].reset();
        dryMix[(std::size_t) c].reset();
        dryBypass[(std::size_t) c].reset();
        transientDelay[(std::size_t) c].reset();
        transient[(std::size_t) c].reset();
        ceiling[(std::size_t) c].reset();
    }
    descriptors.reset();
    loudIn.reset();
    loudOut.reset();
    loudFinal.reset();
    budget.reset();
    conflict.reset();
    inGain.snap();
    outGain.snap();
    mixSm.snap();
    harmonicsSm.snap();
    autoGainSm.target = autoGainSm.current = 0.0;
    bypassFade = params.bypass ? 1.0 : 0.0;
    structFade = 1.0;
    structState = 0;
    sampleCounter = 0;
    meters = {};
    meters.latency = latency;
}

void ZhiaEngine::setParameters (const EngineParams& p) noexcept
{
    params = p;
    inGain.target = dbToAmplitude (std::clamp (p.inputDb, -36.0, 36.0));
    outGain.target = dbToAmplitude (std::clamp (p.outputDb, -36.0, 36.0));
    mixSm.target = clamp01 (p.mix);
    harmonicsSm.target = std::clamp (p.zhia.harmonics, 0.0, 2.0);
    bool anySolo = false;
    for (int b = 0; b < std::clamp (p.bands, 1, kMaxBands); ++b)
        anySolo = anySolo || p.band[(std::size_t) b].solo;
    for (int b = 0; b < kMaxBands; ++b)
    {
        const auto& bp = p.band[(std::size_t) b];
        bands[(std::size_t) b].mix.target = clamp01 (bp.mix);
        bands[(std::size_t) b].out.target = dbToAmplitude (std::clamp (bp.outputDb, -36.0, 36.0));
        bands[(std::size_t) b].gate.target = (bp.mute || (anySolo && ! bp.solo)) ? 0.0 : 1.0;
    }
    if (! prepared)
        return;
    const Config want = configFor (params);
    if (! (want == current))
    {
        pending = want;
        pendingChange = true;
    }
    else
    {
        pendingChange = false;
    }
}

void ZhiaEngine::applyConfig (const Config& c) noexcept
{
    current = c;
    for (auto& b : bands)
        for (int m = 0; m < kNumModules; ++m)
            b.module[(std::size_t) m]->configureOversampling (c.stages[(std::size_t) m], (OversamplingQuality) c.quality);
    chain = chainLatency (c);
    latency = chain + 1;

    std::array<int, kNumModules> L {};
    int laneLatency[2] = { 0, 0 };
    for (int m = 0; m < kNumModules; ++m)
    {
        L[(std::size_t) m] = c.enabled[(std::size_t) m] ? bands[0].module[(std::size_t) m]->getLatency() : 0;
        laneLatency[c.lane[(std::size_t) m]] += L[(std::size_t) m];
    }
    for (auto& b : bands)
    {
        for (int m = 0; m < kNumModules; ++m)
            for (int ch = 0; ch < kMaxChannels; ++ch)
            {
                b.padW[(std::size_t) m][(std::size_t) ch].setDelay (chain - L[(std::size_t) m]);
                b.padT[(std::size_t) m][(std::size_t) ch].setDelay (chain - L[(std::size_t) m]);
                b.padW[(std::size_t) m][(std::size_t) ch].reset();
                b.padT[(std::size_t) m][(std::size_t) ch].reset();
            }
        for (int l = 0; l < 2; ++l)
            for (int ch = 0; ch < kMaxChannels; ++ch)
            {
                b.laneW[(std::size_t) l][(std::size_t) ch].setDelay (chain - laneLatency[l]);
                b.laneT[(std::size_t) l][(std::size_t) ch].setDelay (chain - laneLatency[l]);
                b.laneW[(std::size_t) l][(std::size_t) ch].reset();
                b.laneT[(std::size_t) l][(std::size_t) ch].reset();
            }
        for (auto& d : b.dry)
        {
            d.setDelay (chain);
            d.reset();
        }
    }
    for (int ch = 0; ch < kMaxChannels; ++ch)
    {
        dryMix[(std::size_t) ch].setDelay (chain);
        dryBypass[(std::size_t) ch].setDelay (chain + 1);
        transientDelay[(std::size_t) ch].setDelay (chain);
        dryMix[(std::size_t) ch].reset();
        dryBypass[(std::size_t) ch].reset();
        transientDelay[(std::size_t) ch].reset();
        postEqY[(std::size_t) ch].reset();
        postEqR[(std::size_t) ch].reset();
        ceiling[(std::size_t) ch].reset();
    }
    appliedCrossover.fill (-1.0); // re-run the splitter set-up with the new band count
    conflict.reset();
    forceModuleUpdate = true;
    meters.latency = latency;
}

void ZhiaEngine::updateModuleParameters() noexcept
{
    const bool globalsChanged = params.antialias != lastAntialias || params.driveCompensation != lastComp;
    const bool dChanged = forceModuleUpdate || globalsChanged || std::memcmp (&params.distortion, &lastDist, sizeof (DistortionParams)) != 0;
    const bool rChanged = forceModuleUpdate || globalsChanged || std::memcmp (&params.driver, &lastDrv, sizeof (DriverParams)) != 0;
    const bool eChanged = forceModuleUpdate || globalsChanged || std::memcmp (&params.exciter, &lastExc, sizeof (ExciterParams)) != 0;
    const bool sChanged = forceModuleUpdate || globalsChanged || std::memcmp (&params.saturator, &lastSat, sizeof (SaturatorParams)) != 0;
    for (auto& b : bands)
    {
        for (auto* m : b.module)
            m->setShaping (params.antialias, params.driveCompensation);
        if (dChanged) b.distortion.setParameters (params.distortion);
        if (rChanged) b.driver.setParameters (params.driver);
        if (eChanged) b.exciter.setParameters (params.exciter);
        if (sChanged) b.saturator.setParameters (params.saturator);
    }
    lastDist = params.distortion;
    lastDrv = params.driver;
    lastExc = params.exciter;
    lastSat = params.saturator;
    lastAntialias = params.antialias;
    lastComp = params.driveCompensation;
    forceModuleUpdate = false;
}

//==================================================================================================
void ZhiaEngine::runBand (int bi, double* const* w, double* const* t, int C, int n, const ModuleControl& ctl) noexcept
{
    auto& b = bands[(std::size_t) bi];
    const auto& bp = params.band[(std::size_t) bi];
    bool anySolo = false;
    for (int k = 0; k < current.bands; ++k)
        anySolo = anySolo || params.band[(std::size_t) k].solo;
    const bool muted = bp.mute || (anySolo && ! bp.solo);

    double bd[kMaxChannels][kSubBlock];
    for (int c = 0; c < C; ++c)
        for (int i = 0; i < n; ++i)
        {
            bd[c][i] = b.dry[(std::size_t) c].process (w[c][i]);
            t[c][i] = w[c][i];
        }

    // Module common parameters (solo, stereo target override for Mid/Side-only modes).
    const std::array<const ModuleCommonParams*, kNumModules> commons { &params.distortion.common, &params.driver.common,
                                                                        &params.exciter.common, &params.saturator.common };
    bool anyModuleSolo = false;
    for (int m = 0; m < kNumModules; ++m)
        anyModuleSolo = anyModuleSolo || (current.enabled[(std::size_t) m] && commons[(std::size_t) m]->solo);
    for (int m = 0; m < kNumModules; ++m)
    {
        ModuleCommonParams cp = *commons[(std::size_t) m];
        if (current.stereo == StereoMode::MidOnly)
            cp.target = ChannelTarget::First;
        else if (current.stereo == StereoMode::SideOnly)
            cp.target = ChannelTarget::Second;
        b.module[(std::size_t) m]->setCommon (cp, params.globalDriveDb, anyModuleSolo && ! cp.solo);
    }

    if (bp.bypass)
    {
        for (int c = 0; c < C; ++c)
            for (int i = 0; i < n; ++i)
                w[c][i] = t[c][i] = bd[c][i];
    }
    else
    {
        switch (current.topology)
        {
            case Topology::Parallel:
            {
                double accW[kMaxChannels][kSubBlock] {}, accT[kMaxChannels][kSubBlock] {};
                int count = 0;
                for (int m = 0; m < kNumModules; ++m)
                {
                    if (! current.enabled[(std::size_t) m] || ! bp.useModule[(std::size_t) m])
                        continue;
                    double tw[kMaxChannels][kSubBlock], tt[kMaxChannels][kSubBlock];
                    double* pw[kMaxChannels] = { tw[0], tw[1] };
                    double* pt[kMaxChannels] = { tt[0], tt[1] };
                    for (int c = 0; c < C; ++c)
                        for (int i = 0; i < n; ++i)
                            tw[c][i] = tt[c][i] = w[c][i];
                    b.module[(std::size_t) m]->process (pw, C, n, ctl);
                    b.module[(std::size_t) m]->processLinear (pt, C, n);
                    for (int c = 0; c < C; ++c)
                        for (int i = 0; i < n; ++i)
                        {
                            accW[c][i] += b.padW[(std::size_t) m][(std::size_t) c].process (tw[c][i]);
                            accT[c][i] += b.padT[(std::size_t) m][(std::size_t) c].process (tt[c][i]);
                        }
                    ++count;
                }
                for (int c = 0; c < C; ++c)
                    for (int i = 0; i < n; ++i)
                    {
                        w[c][i] = count > 0 ? accW[c][i] / count : bd[c][i];
                        t[c][i] = count > 0 ? accT[c][i] / count : bd[c][i];
                    }
                break;
            }
            case Topology::Split:
            {
                double lw[2][kMaxChannels][kSubBlock], lt[2][kMaxChannels][kSubBlock];
                for (int l = 0; l < 2; ++l)
                {
                    for (int c = 0; c < C; ++c)
                        for (int i = 0; i < n; ++i)
                            lw[l][c][i] = lt[l][c][i] = w[c][i];
                    double* pw[kMaxChannels] = { lw[l][0], lw[l][1] };
                    double* pt[kMaxChannels] = { lt[l][0], lt[l][1] };
                    for (int k = 0; k < kNumModules; ++k)
                    {
                        const int m = (int) current.order[(std::size_t) k];
                        if (! current.enabled[(std::size_t) m] || current.lane[(std::size_t) m] != l)
                            continue;
                        if (bp.useModule[(std::size_t) m])
                        {
                            b.module[(std::size_t) m]->process (pw, C, n, ctl);
                            b.module[(std::size_t) m]->processLinear (pt, C, n);
                        }
                        else
                        {
                            b.module[(std::size_t) m]->passThrough (pw, pt, C, n);
                        }
                    }
                    for (int c = 0; c < C; ++c)
                        for (int i = 0; i < n; ++i)
                        {
                            lw[l][c][i] = b.laneW[(std::size_t) l][(std::size_t) c].process (lw[l][c][i]);
                            lt[l][c][i] = b.laneT[(std::size_t) l][(std::size_t) c].process (lt[l][c][i]);
                        }
                }
                const double bal = clamp01 (params.laneBalance);
                for (int c = 0; c < C; ++c)
                    for (int i = 0; i < n; ++i)
                    {
                        w[c][i] = (1.0 - bal) * lw[0][c][i] + bal * lw[1][c][i];
                        t[c][i] = (1.0 - bal) * lt[0][c][i] + bal * lt[1][c][i];
                    }
                break;
            }
            default:
            {
                for (int k = 0; k < kNumModules; ++k)
                {
                    const int m = (int) current.order[(std::size_t) k];
                    if (! current.enabled[(std::size_t) m])
                        continue;
                    if (bp.useModule[(std::size_t) m])
                    {
                        b.module[(std::size_t) m]->process (w, C, n, ctl);
                        b.module[(std::size_t) m]->processLinear (t, C, n);
                    }
                    else
                    {
                        b.module[(std::size_t) m]->passThrough (w, t, C, n);
                    }
                }
                break;
            }
        }
    }

    // Band mix, output gain and mute gate (smoothed).
    b.gate.target = muted ? 0.0 : 1.0;
    for (int i = 0; i < n; ++i)
    {
        const double mx = b.mix.step(), og = b.out.step(), gt = b.gate.step();
        for (int c = 0; c < C; ++c)
        {
            w[c][i] = gt * (bd[c][i] + mx * (w[c][i] * og - bd[c][i]));
            t[c][i] = gt * (bd[c][i] + mx * (t[c][i] * og - bd[c][i]));
        }
    }
}

//==================================================================================================
void ZhiaEngine::processSubBlock (const float* const* in, float* const* out, int off, int n, int C, const Tap* tap) noexcept
{
    // Control-rate work happens on 32-sample boundaries of the global counter only (start of a
    // segment) or when a segment completes, never per host call: the output is then independent
    // of how the host partitions the stream.
    const bool segmentStart = (sampleCounter % (std::uint64_t) kSubBlock) == 0;
    const bool segmentEnd = ((sampleCounter + (std::uint64_t) n) % (std::uint64_t) kSubBlock) == 0;
    const bool ms = C == 2 && isMidSideDomain (current.stereo);
    const auto& z = params.zhia;
    const auto tie = tieFor (z.transientMode);
    const double tieAmt = clamp01 (z.transientAmount);
    const bool act = z.intelligence == IntelligenceMode::Adaptive || z.intelligence == IntelligenceMode::Conservative
                     || z.intelligence == IntelligenceMode::Creative;
    const double modeOffset = z.intelligence == IntelligenceMode::Conservative ? -3.0 : (z.intelligence == IntelligenceMode::Creative ? 6.0 : 0.0);
    ConflictMode scmMode = z.conflict;
    if (! act && scmMode != ConflictMode::Off)
        scmMode = ConflictMode::Monitor;

    updateModuleParameters();

    // Crossover frequencies: sorted, at least 10 % apart, inside (20 Hz, 0.45 fs).
    {
        std::array<double, 7> f {};
        double lo = 20.0;
        for (int k = 0; k < 7; ++k)
        {
            f[(std::size_t) k] = std::clamp (params.crossoverHz[(std::size_t) k], lo * 1.1, 0.45 * fs);
            lo = f[(std::size_t) k];
        }
        if (f != appliedCrossover)
        {
            for (auto& s : splitter)
                s.setup (current.bands, f.data(), current.crossoverOrder, fs);
            appliedCrossover = f;
        }
    }
    for (int c = 0; c < kMaxChannels; ++c)
    {
        preEq[(std::size_t) c].configure (params.preEq);
        postEqY[(std::size_t) c].configure (params.postEq);
        postEqR[(std::size_t) c].configure (params.postEq);
    }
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
    budget.setProfile (z.budgetProfile);
    ceilingSettings.type = ShapeType::KneeClip;
    ceilingSettings.params.knee = 0.3;
    ceilingSettings.compensation = 1.0;
    ceilingSettings.antialias = params.antialias;
    const double ceilLin = params.ceilingEnabled ? dbToAmplitude (std::clamp (params.ceilingDb, -24.0, 0.0)) : 1000.0;
    ceilingSettings.drive = 1.0 / ceilLin;
    ceilingLimit = ceilLin;

    double x[kMaxChannels][kSubBlock] {}, u[kMaxChannels][kSubBlock] {}, dm[kMaxChannels][kSubBlock] {}, db[kMaxChannels][kSubBlock] {};
    double s[kMaxChannels][kSubBlock] {};
    ModuleControl ctl;
    double mono[kSubBlock] {};
    const double link = current.stereo == StereoMode::DualMono ? 0.0 : clamp01 (params.stereoLink);
    std::array<std::array<double, kSubBlock>, kMaxChannels> tauDelayed {};

    for (int i = 0; i < n; ++i)
    {
        const double g = inGain.step();
        double peakAbs = 0.0;
        for (int c = 0; c < C; ++c)
        {
            // NaN/Inf become 0; absurd values (beyond +36 dBFS) are clamped before any state sees them.
            u[c][i] = std::clamp (sanitise ((double) in[c][off + i]), -64.0, 64.0);
            x[c][i] = u[c][i] * g;
            peakAbs = std::max (peakAbs, std::abs (x[c][i]));
            dm[c][i] = dryMix[(std::size_t) c].process (x[c][i]);
            db[c][i] = dryBypass[(std::size_t) c].process (u[c][i]);
            blockInPeak = std::max (blockInPeak, std::abs (u[c][i]));
            blockInSq += u[c][i] * u[c][i];
        }
        mono[i] = C == 2 ? 0.5 * (x[0][i] + x[1][i]) : x[0][i];
        if (tap != nullptr)
            for (int c = 0; c < 2; ++c)
                if (tap->input[(std::size_t) c] != nullptr)
                    tap->input[(std::size_t) c][off + i] = (float) x[std::min (c, C - 1)][i];
        for (int c = 0; c < C; ++c)
        {
            const double det = link * peakAbs + (1.0 - link) * std::abs (x[c][i]);
            const double tau = transient[(std::size_t) c].process (det);
            ctl.transient[(std::size_t) c][(std::size_t) i] = tau;
            tauDelayed[(std::size_t) c][(std::size_t) i] = transientDelay[(std::size_t) c].process (tau);
            blockTransient = std::max (blockTransient, tau);
            const auto& td = transient[(std::size_t) c];
            const double dhee = clamp01 (z.dynamicsAmount)
                                * (z.attackDriveDb * tau + z.sustainDriveDb * (1.0 - tau) + z.lowLevelDb * td.lowLevelIndex()
                                   - 12.0 * clamp01 (z.peakGuard) * td.peakIndex());
            const double tieOff = tieAmt * (tie.attackDb * tau + tie.sustainDb * (1.0 - tau));
            ctl.driveOffsetDb[(std::size_t) c][(std::size_t) i] = dhee + tieOff - budget.reduction;
        }
        if (C == 1)
        {
            ctl.transient[1][(std::size_t) i] = ctl.transient[0][(std::size_t) i];
            ctl.driveOffsetDb[1][(std::size_t) i] = ctl.driveOffsetDb[0][(std::size_t) i];
        }
        if (ms)
        {
            s[0][i] = 0.5 * (x[0][i] + x[1][i]);
            s[1][i] = 0.5 * (x[0][i] - x[1][i]);
        }
        else
        {
            for (int c = 0; c < C; ++c)
                s[c][i] = x[c][i];
        }
        for (int c = 0; c < C; ++c)
            s[c][i] = preEq[(std::size_t) c].process (s[c][i]);
    }
    descriptors.process (mono, n);
    if (C == 2)
    {
        ctl.channelDriveDb = { std::clamp (params.channelOffsetDb, -12.0, 12.0), -std::clamp (params.channelOffsetDb, -12.0, 12.0) };
        ctl.channelBias = { 0.15 * clamp01 (params.harmonicSpread), -0.15 * clamp01 (params.harmonicSpread) };
    }
    ctl.excitation = dbToAmplitude (-budget.reduction);
    ctl.controlTick = segmentStart;

    // Band split of the wet input.
    double bandSig[kMaxBands][kMaxChannels][kSubBlock];
    for (int c = 0; c < C; ++c)
        for (int i = 0; i < n; ++i)
        {
            double tmp[kMaxBands];
            splitter[(std::size_t) c].process (s[c][i], tmp);
            for (int b = 0; b < current.bands; ++b)
                bandSig[b][c][i] = tmp[b];
        }

    double y[kMaxChannels][kSubBlock] {}, r[kMaxChannels][kSubBlock] {};
    for (int b = 0; b < current.bands; ++b)
    {
        double tw[kMaxChannels][kSubBlock] {}, tt[kMaxChannels][kSubBlock] {};
        for (int c = 0; c < C; ++c)
            for (int i = 0; i < n; ++i)
                tw[c][i] = bandSig[b][c][i];
        ModuleControl bc = ctl;
        const double bandDrive = std::clamp (params.band[(std::size_t) b].driveDb, -24.0, 24.0);
        for (auto& lane : bc.driveOffsetDb)
            for (auto& v : lane)
                v += bandDrive;
        double* pw[kMaxChannels] = { tw[0], tw[1] };
        double* pt[kMaxChannels] = { tt[0], tt[1] };
        runBand (b, pw, pt, C, n, bc);
        for (int c = 0; c < C; ++c)
            for (int i = 0; i < n; ++i)
            {
                y[c][i] += tw[c][i];
                r[c][i] += tt[c][i];
            }
    }

    // Generated components, conflict management, harmonic EQ, reconstruction.
    double wet[kMaxChannels][kSubBlock], gen[kMaxChannels][kSubBlock];
    const double budgetDb = std::clamp (z.budgetDb, -60.0, 0.0) + modeOffset;
    const double scmThreshold = std::clamp (z.conflictThresholdDb, -40.0, 12.0) + modeOffset;
    for (int i = 0; i < n; ++i)
    {
        const double h = harmonicsSm.step();
        const double trim = budget.nextTrim();
        double dRaw[kMaxChannels] {}, rrv[kMaxChannels] {}, gNow[kMaxChannels] {};
        for (int c = 0; c < C; ++c)
        {
            const double yy = postEqY[(std::size_t) c].process (y[c][i]);
            const double rr = postEqR[(std::size_t) c].process (r[c][i]);
            double d = yy - rr;
            if (scmMode != ConflictMode::Off)
                d = conflict.process (c, d, rr);
            d = harmHighCut[(std::size_t) c].process (harmLowCut[(std::size_t) c].process (harmTilt[(std::size_t) c].process (d)));
            if (appliedLowPreserve >= 20.0)
                d = lowPreserve[(std::size_t) c].process (d);
            dRaw[c] = h * d;
            rrv[c] = rr;
            gen[c][i] = gNow[c] = dRaw[c] * trim;
            wet[c][i] = rr + gen[c][i];
            blockGenSq += gen[c][i] * gen[c][i];
            blockRefSq += rr * rr;
        }
        // The budget measures the generated components before its own trim (drive control loop,
        // then the trim by the remaining excess); the unweighted meter sees the final ones.
        budget.measure (dRaw, rrv, C);
        budget.observe (gNow, rrv, C);
        if (ms)
        {
            const double m0 = wet[0][i], s0 = wet[1][i];
            wet[0][i] = m0 + s0;
            wet[1][i] = m0 - s0;
            const double gm = gen[0][i], gs = gen[1][i];
            gen[0][i] = gm + gs;
            gen[1][i] = gm - gs;
        }
    }

    // Monitor, mix, auto gain, output, ceiling, bypass, structural fade.
    double o[kMaxChannels][kSubBlock];
    double fin[kMaxChannels][kSubBlock] {};
    const double bypassTarget = params.bypass ? 1.0 : 0.0;
    for (int i = 0; i < n; ++i)
    {
        const double mx = mixSm.step();
        for (int c = 0; c < C; ++c)
        {
            const double tau = tauDelayed[(std::size_t) c][(std::size_t) i];
            const double m = mx * (1.0 - tieAmt * tie.dryBlend * tau);
            switch (params.monitor)
            {
                case MonitorMode::Delta:     o[c][i] = m * (wet[c][i] - dm[c][i]); break;
                case MonitorMode::Harmonics: o[c][i] = gen[c][i]; break;
                default:
                    o[c][i] = dm[c][i] + m * (wet[c][i] - dm[c][i]);
                    o[c][i] *= 1.0 + tieAmt * tie.punch * tau;
                    break;
            }
        }
    }
    {
        const double* dmp[kMaxChannels] = { dm[0], dm[1] };
        const double* op[kMaxChannels] = { o[0], o[1] };
        loudIn.process (dmp, C, n);
        loudOut.process (op, C, n);
    }
    const bool autoOn = params.autoGain && params.monitor == MonitorMode::Normal;
    for (int i = 0; i < n; ++i)
    {
        const double ag = autoGainSm.step();
        const double og = outGain.step() * (autoOn ? dbToAmplitude (ag) : 1.0);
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
            v = v + bypassFade * (db[c][i] - v);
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
            }
    }
    {
        const double* fp[kMaxChannels] = { fin[0], fin[1] };
        loudFinal.process (fp, C, n);
    }
    if (segmentEnd)
    {
        budget.update (kSubBlock, budgetDb, act && z.budgetEnabled);
        if (scmMode != ConflictMode::Off)
            conflict.update (kSubBlock, scmMode, scmThreshold);
        // The new auto-gain target applies from the next segment on (partition independent).
        const double lin = loudIn.gatedLufs(), lout = loudOut.gatedLufs();
        if (lin > -70.0 && lout > -90.0)
            autoGainSm.target = std::clamp (lin - lout, -24.0, 24.0);
    }
    blockSamples += n;
}

void ZhiaEngine::process (float* const* io, int numChannels, int numSamples, const Tap* tap) noexcept
{
    const int C = std::clamp (std::min (numChannels, preparedChannels), 1, kMaxChannels);
    if (numSamples <= 0)
        return;
    ScopedFlushDenormals noDenormals;
    blockInSq = blockOutSq = blockLR = blockLL = blockRR = blockDc = 0.0;
    blockInPeak = blockOutPeak = blockGenSq = blockRefSq = blockTransient = 0.0;
    blockSamples = 0;

    int offset = 0;
    while (offset < numSamples)
    {
        // Structural change: fade out, apply between sub-blocks, fade in.
        if (pendingChange && structState == 0)
            structState = -1;
        if (structState < 0 && structFade <= 0.0 && (sampleCounter % (std::uint64_t) kSubBlock) == 0)
        {
            applyConfig (pending);
            pendingChange = false;
            structState = 1;
        }
        const int toBoundary = kSubBlock - (int) (sampleCounter % (std::uint64_t) kSubBlock);
        const int n = std::min (toBoundary, numSamples - offset);
        processSubBlock (io, io, offset, n, C, tap);
        sampleCounter += (std::uint64_t) n;
        offset += n;
    }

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
    for (int m = 0; m < kNumModules; ++m)
        meters.moduleActivityDb[m] = (float) powerToDb (bands[0].module[(std::size_t) m]->activity());
    meters.transient = (float) blockTransient;
    meters.autoGainDb = (float) autoGainSm.current;
    meters.exciterAdaptive = (float) bands[0].exciter.adaptiveGain();
    meters.centroidHz = (float) descriptors.centroid;
    meters.flatness = (float) descriptors.flatness;
    meters.flux = (float) descriptors.flux;
    meters.latency = latency;
    meters.fading = structState != 0;
}

} // namespace zygote::distort::dsp
