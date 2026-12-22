#include "DSP/Modules/DriverModule.h"

namespace zygote::distort::dsp
{
DriverModule::ModeSpec DriverModule::specFor (DriverMode m) noexcept
{
    //                                   curve               asym  knee  bias  dynB  bandwidth  voicing               Hz     dB    flux
    switch (m)
    {
        case DriverMode::Clean:       return { ShapeType::Arctan,    1.0,  0.5,  0.00, 0.00, 18000.0, FilterType::Off,      100.0,  0.0, false };
        case DriverMode::Warm:        return { ShapeType::AsymSoft,  0.8,  0.5,  0.05, 0.05, 14000.0, FilterType::Off,      100.0,  0.0, false };
        case DriverMode::Tube:        return { ShapeType::AsymSoft,  0.6,  0.5,  0.10, 0.30, 12000.0, FilterType::Off,      100.0,  0.0, false };
        case DriverMode::SolidState:  return { ShapeType::KneeClip,  1.0,  0.3,  0.00, 0.00, 16000.0, FilterType::Off,      100.0,  0.0, false };
        case DriverMode::Transformer: return { ShapeType::Tanh,      1.0,  0.5,  0.03, 0.05, 15000.0, FilterType::Off,      100.0,  0.0, true  };
        case DriverMode::Push:        return { ShapeType::Tanh,      1.0,  0.5,  0.05, 0.10, 12000.0, FilterType::Bell,     900.0,  5.0, false };
        case DriverMode::Crunch:      return { ShapeType::AsymKnee,  0.7,  0.4,  0.08, 0.15, 10000.0, FilterType::Bell,    1200.0,  3.0, false };
        case DriverMode::Heavy:       return { ShapeType::KneeClip,  1.0,  0.2,  0.04, 0.10,  9000.0, FilterType::HighPass, 110.0,  0.0, false };
        case DriverMode::Extreme:     return { ShapeType::KneeClip,  1.0,  0.05, 0.06, 0.10,  8000.0, FilterType::HighPass, 150.0,  0.0, false };
        case DriverMode::TriodeWdf:   return { ShapeType::AsymSoft,  0.6,  0.5,  0.00, 0.00, 12000.0, FilterType::Off,      100.0,  0.0, false };
        case DriverMode::PowerAmp:    return { ShapeType::Tanh,      1.0,  0.5,  0.00, 0.00, 16000.0, FilterType::Off,      100.0,  0.0, false };
        case DriverMode::Count:       break;
    }
    return specFor (DriverMode::Warm);
}

int DriverModule::autoStagesFor (DriverMode m, double baseRate) noexcept
{
    // Triode (WDF): 2x (as in v0.2); Power Amp (Sag): 4x (a solved circuit has no antiderivative).
    const int at48 = (m == DriverMode::Crunch || m == DriverMode::Heavy || m == DriverMode::Extreme || m == DriverMode::PowerAmp) ? 2 : 1;
    const int down = baseRate >= 150000.0 ? 2 : (baseRate >= 75000.0 ? 1 : 0);
    return std::max (0, at48 - down);
}

void DriverModule::setParameters (const DriverParams& p) noexcept
{
    params = p;
    spec = specFor (p.mode);
    stageCount = std::clamp (p.stages, 1, kMaxStages);
    fluxStage = spec.flux;
    triode = p.mode == DriverMode::TriodeWdf;
    powerAmp = p.mode == DriverMode::PowerAmp;
    for (auto& c : ch)
        for (auto& f : c.path)
            f.amp.configure (osRate, 0.5 + 0.5 * std::clamp (p.bias, -1.0, 1.0), clamp01 (p.sag), clamp01 (p.feedback));
    sStage = HarmonicShaper::Settings {};
    sStage.type = spec.curve;
    sStage.params.asym = spec.asym;
    sStage.params.knee = spec.knee;
    sStage.antialias = antialias;
    sStage.adaaOrder = adaaOrder;
    sStage.compensation = compensation;
    sFlux = sStage;
    sFlux.type = ShapeType::Tanh;
    sFlux.drive = 1.0;
    sFlux.compensation = 0.0;
    sStage.version = HarmonicShaper::nextVersion();
    sFlux.version = HarmonicShaper::nextVersion();
    applyZeroDelay();
    headroomLin = dbToAmplitude (std::clamp (p.headroomDb, -24.0, 24.0));
    configureFilters();
}

void DriverModule::configureFilters() noexcept
{
    // Every filter runs at the module rate (the group's oversampled rate).
    const double nyqOs = 0.45 * osRate;
    const double bw = std::min (spec.bandwidthHz * std::pow (2.0, std::clamp (params.highDb, -12.0, 12.0) / 12.0), nyqOs);
    const double coupleHz = std::clamp (params.couplingHz, 10.0, 400.0);
    const double load = clamp01 (params.load);
    for (auto& c : ch)
        for (auto& f : c.path)
        {
            for (int s = 0; s < kMaxStages; ++s)
            {
                f.couple[(std::size_t) s].setup (FilterType::HighPass, coupleHz, 0.707, 0.0, osRate);
                f.band[(std::size_t) s].setup (FilterType::LowPass, bw, 0.707, 0.0, osRate);
            }
            f.voicing.setup (spec.voicing, spec.voicingHz, 0.8, spec.voicingDb, osRate);
            f.low.setup (FilterType::LowShelf, 120.0, 0.7, std::clamp (params.lowDb, -18.0, 18.0), osRate);
            f.presence.setup (FilterType::Bell, 4000.0, 0.8, std::clamp (params.presenceDb, -18.0, 18.0), osRate);
            f.high.setup (FilterType::HighShelf, 9000.0, 0.7, std::clamp (params.highDb, -18.0, 18.0) * 0.5, osRate);
            f.tilt.setup (800.0, 6.0 * std::clamp (params.tone, -1.0, 1.0), osRate);
            f.loadBump.setup (FilterType::Bell, 110.0, 1.2, 4.0 * load, osRate);
            f.loadLp.setup (FilterType::LowPass, std::min (14000.0 - 8000.0 * load, nyqOs), 0.707, 0.0, osRate);
        }
    fluxCoeff = kTwoPi * 100.0 / osRate;
    fluxPole = std::exp (-kTwoPi * 5.0 / osRate);
}

void DriverModule::prepareModule() noexcept
{
    for (auto& c : ch)
    {
        c.envelope.setTimes (0.010, 0.150, fs);
        c.compEnv.setTimes (0.005, 0.120, fs);
        for (auto& t : c.tube)
        {
            t.setGridBias (0.6 * std::clamp (params.bias, -1.0, 1.0));
            t.prepare (osRate);
        }
    }
    {
        // Linear model of one triode stage (bilinear cathode shelf, as the WDF capacitor).
        const double k = ch[0].tube[0].shelfK(), tau = TriodeWdf::tau(), cc = 2.0 * osRate;
        const double a0 = (1.0 + k) + tau * cc, a1 = (1.0 + k) - tau * cc;
        shB0 = (1.0 + tau * cc) / a0;
        shB1 = (1.0 - tau * cc) / a0;
        shA1 = a1 / a0;
        triHp = ch[0].tube[0].hpCoefficient();
    }
    setParameters (params);
}

void DriverModule::resetModule() noexcept
{
    for (auto& c : ch)
    {
        for (auto& s : c.stage)
            s.reset();
        for (auto& t : c.tube)
            t.reset();
        c.fluxShaper.reset();
        for (auto& f : c.path)
        {
            for (int s = 0; s < kMaxStages; ++s)
            {
                f.couple[(std::size_t) s].reset();
                f.band[(std::size_t) s].reset();
            }
            f.voicing.reset(); f.low.reset(); f.presence.reset(); f.high.reset(); f.loadBump.reset(); f.loadLp.reset(); f.tilt.reset();
            f.shX.fill (0.0); f.shY.fill (0.0); f.hpX.fill (0.0); f.hpY.fill (0.0);
            f.amp.reset();
        }
        c.envelope.reset();
        c.ctrlEnv = 0.0;
        c.compEnv.reset();
        c.flux = c.fluxResPrev = c.fluxXPrev = 0.0;
    }
}

void DriverModule::beginBlock (const double* const* io, int numChannels, int n, int stride, const ModuleControl& ctl) noexcept
{
    const double sag = clamp01 (params.sag);
    const double comp = clamp01 (params.compression);
    const double stageDb = std::clamp (params.stageGainDb, -12.0, 24.0);
    for (int c = 0; c < kMaxChannels; ++c)
    {
        auto& s = ch[(std::size_t) c];
        const double* x = io[std::min (c, numChannels - 1)];
        // Sag and the level-dependent bias at control rate (once per sub-block, from the envelope at
        // its end); the feed-forward compression gain stays per sample.
        // Control value taken at the start of each 32-sample segment (host-block independent).
        if (ctl.controlTick)
            s.ctrlEnv = s.envelope.value();
        const double env = s.ctrlEnv;
        for (int i = 0; i < n; ++i)
        {
            const double xin = x[i * stride] * inLane[(std::size_t) i];
            s.envelope.process (std::abs (xin));
            if (comp > 0.0)
            {
                // Feed-forward compression before the stages: 2:1 above -18 dBFS at full amount.
                const double cenvDb = amplitudeToDb (s.compEnv.process (std::abs (xin)));
                s.compGain[(std::size_t) i] = dbToAmplitude (-comp * 0.5 * std::max (0.0, cenvDb + 18.0));
            }
            else
            {
                s.compGain[(std::size_t) i] = 1.0;
            }
        }
        const double chGain = dbToAmplitude (chDriveDb[(std::size_t) c]);
        for (int i = 0; i < n; ++i)
        {
            const double g = std::clamp (driveLin[(std::size_t) c][(std::size_t) i] * chGain, 1.0e-3, 3000.0);
            // Supply-sag-inspired: the envelope of the driven signal lowers the stage gains.
            const double sagGain = 1.0 / (1.0 + 2.0 * sag * std::min (env * g, 4.0));
            // Power Amp: one stage with its own supply sag takes the whole drive.
            const double gs = powerAmp ? g * dbToAmplitude (stageDb) : std::pow (g, 1.0 / stageCount) * dbToAmplitude (stageDb) * sagGain;
            const double beta = spec.bias + 0.5 * std::clamp (params.bias, -1.0, 1.0) + chBias[(std::size_t) c]
                                - (spec.dynamicBias + 0.3 * sag) * std::min (env * g, 1.0);
            s.gStage[(std::size_t) i] = gs;
            s.bStage[(std::size_t) i] = std::clamp (gs * beta, -1.5, 1.5);
            if (i > 0 && gs == s.gStage[(std::size_t) i - 1] && s.bStage[(std::size_t) i] == s.bStage[(std::size_t) i - 1])
            {
                s.stageGain[(std::size_t) i] = s.stageGain[(std::size_t) i - 1];
                continue;
            }
            if (triode || powerAmp)
            {
                s.stageGain[(std::size_t) i] = std::pow (gs, 1.0 - compensation); // normalised stage: unity at rest
                continue;
            }
            HarmonicShaper::Settings st = sStage;
            st.drive = gs;
            st.bias = s.bStage[(std::size_t) i];
            s.stageGain[(std::size_t) i] = HarmonicShaper::smallSignalGain (st);
        }
    }
}

void DriverModule::pre (int c, double* x, int nRate, int path) noexcept
{
    auto& s = ch[(std::size_t) c];
    auto& v = s.path[(std::size_t) (path + 1)].voicing;
    for (int j = 0; j < nRate; ++j)
        x[j] = v.process (x[j] * s.compGain[(std::size_t) (j >> stages)]) / headroomLin;
}

double DriverModule::core (int c, double x, int i) noexcept
{
    auto& s = ch[(std::size_t) c];
    sStage.drive = s.gStage[(std::size_t) i];
    sStage.bias = s.bStage[(std::size_t) i];
    double v = x;
    auto& f = s.path[0];
    if (powerAmp)
    {
        const double gs = s.gStage[(std::size_t) i];
        return f.amp.process (gs * v) * s.stageGain[(std::size_t) i] / gs;
    }
    if (triode)
    {
        // Each stage: the drive share sets the grid swing; Bias moves the grid operating point.
        const double gs = s.gStage[(std::size_t) i];
        const double biasV = 0.6 * std::clamp (params.bias, -1.0, 1.0) + kGridVolts * chBias[(std::size_t) c];
        const double outScale = std::pow (gs, -compensation) / kGridVolts;
        for (int st = 0; st < stageCount; ++st)
        {
            s.tube[(std::size_t) st].setGridBias (biasV);
            v = s.tube[(std::size_t) st].process (kGridVolts * gs * v) * outScale;
            if (st < stageCount - 1)
                v = f.band[(std::size_t) st].process (f.couple[(std::size_t) st].process (v));
        }
        return v;
    }
    for (int st = 0; st < stageCount; ++st)
    {
        v = s.stage[(std::size_t) st].process (v, sStage);
        if (st < stageCount - 1)
            v = f.band[(std::size_t) st].process (f.couple[(std::size_t) st].process (v));
    }
    if (fluxStage)
    {
        s.flux = fluxPole * s.flux + fluxCoeff * v;
        s.fluxShaper.process (s.flux, sFlux);
        const double r = s.fluxShaper.lastResidual();
        const double back = (r - fluxPole * s.fluxResPrev) / fluxCoeff;
        s.fluxResPrev = r;
        const double y = (zeroDelay ? v : s.fluxXPrev) + back; // aligned with the flux residual
        s.fluxXPrev = v;
        v = y;
    }
    return v;
}

double DriverModule::coreLinearSample (int c, double x, int i, int path) noexcept
{
    auto& s = ch[(std::size_t) c];
    auto& f = s.path[(std::size_t) (path + 1)];
    const double g1 = s.stageGain[(std::size_t) i];
    double v = x;
    if (powerAmp)
    {
        const double gs = s.gStage[(std::size_t) i];
        return PowerAmpSag::processLinear (gs * v) * g1 / gs;
    }
    for (int st = 0; st < stageCount; ++st)
    {
        v *= g1;
        if (triode)
        {
            const auto k = (std::size_t) st;
            const double sh = shB0 * v + shB1 * f.shX[k] - shA1 * f.shY[k];
            f.shX[k] = v;
            f.shY[k] = sh;
            f.hpY[k] = triHp * (f.hpY[k] + sh - f.hpX[k]);
            f.hpX[k] = sh;
            v = f.hpY[k];
        }
        if (st < stageCount - 1)
            v = f.band[(std::size_t) st].process (f.couple[(std::size_t) st].process (v));
    }
    return v;
}

void DriverModule::post (int c, double* x, int nRate, int path) noexcept
{
    auto& f = ch[(std::size_t) c].path[(std::size_t) (path + 1)];
    for (int j = 0; j < nRate; ++j)
    {
        const double v = x[j] * headroomLin;
        x[j] = f.loadLp.process (f.loadBump.process (f.tilt.process (f.high.process (f.presence.process (f.low.process (v))))));
    }
}

void DriverModule::coreBlock (int channel, double* buf, int n) noexcept
{
    for (int i = 0, j = 0; i < n; ++i)
        for (int k = 0; k < factor; ++k, ++j)
            buf[j] = DriverModule::core (channel, buf[j], i);
}

} // namespace zygote::distort::dsp
