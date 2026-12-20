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
        case DriverMode::Count:       break;
    }
    return specFor (DriverMode::Warm);
}

void DriverModule::setParameters (const DriverParams& p) noexcept
{
    params = p;
    spec = specFor (p.mode);
    stageCount = std::clamp (p.stages, 1, kMaxStages);
    fluxStage = spec.flux;
    sStage = HarmonicShaper::Settings {};
    sStage.type = spec.curve;
    sStage.params.asym = spec.asym;
    sStage.params.knee = spec.knee;
    sStage.antialias = antialias;
    sStage.compensation = compensation;
    sFlux = sStage;
    sFlux.type = ShapeType::Tanh;
    sFlux.drive = 1.0;
    sFlux.compensation = 0.0;
    sStage.version = HarmonicShaper::nextVersion();
    sFlux.version = HarmonicShaper::nextVersion();
    headroomLin = dbToAmplitude (std::clamp (p.headroomDb, -24.0, 24.0));
    configureFilters();
}

void DriverModule::configureFilters() noexcept
{
    const double nyqOs = 0.45 * osRate, nyq = 0.45 * fs;
    const double bw = std::min (spec.bandwidthHz * std::pow (2.0, std::clamp (params.highDb, -12.0, 12.0) / 12.0), nyqOs);
    const double coupleHz = std::clamp (params.couplingHz, 10.0, 400.0);
    const double load = clamp01 (params.load);
    for (auto& c : ch)
    {
        for (int s = 0; s < kMaxStages; ++s)
        {
            c.couple[(std::size_t) s].setup (FilterType::HighPass, coupleHz, 0.707, 0.0, osRate);
            c.band[(std::size_t) s].setup (FilterType::LowPass, bw, 0.707, 0.0, osRate);
            c.twinCouple[(std::size_t) s].setup (FilterType::HighPass, coupleHz, 0.707, 0.0, osRate);
            c.twinBand[(std::size_t) s].setup (FilterType::LowPass, bw, 0.707, 0.0, osRate);
        }
        c.voicing.setup (spec.voicing, spec.voicingHz, 0.8, spec.voicingDb, fs);
        c.twinVoicing.setup (spec.voicing, spec.voicingHz, 0.8, spec.voicingDb, fs);
        c.low.setup (FilterType::LowShelf, 120.0, 0.7, std::clamp (params.lowDb, -18.0, 18.0), fs);
        c.twinLow.setup (FilterType::LowShelf, 120.0, 0.7, std::clamp (params.lowDb, -18.0, 18.0), fs);
        c.presence.setup (FilterType::Bell, 4000.0, 0.8, std::clamp (params.presenceDb, -18.0, 18.0), fs);
        c.twinPresence.setup (FilterType::Bell, 4000.0, 0.8, std::clamp (params.presenceDb, -18.0, 18.0), fs);
        c.high.setup (FilterType::HighShelf, 9000.0, 0.7, std::clamp (params.highDb, -18.0, 18.0) * 0.5, fs);
        c.twinHigh.setup (FilterType::HighShelf, 9000.0, 0.7, std::clamp (params.highDb, -18.0, 18.0) * 0.5, fs);
        c.tilt.setup (800.0, 6.0 * std::clamp (params.tone, -1.0, 1.0), fs);
        c.twinTilt.setup (800.0, 6.0 * std::clamp (params.tone, -1.0, 1.0), fs);
        c.loadBump.setup (FilterType::Bell, 110.0, 1.2, 4.0 * load, fs);
        c.twinLoadBump.setup (FilterType::Bell, 110.0, 1.2, 4.0 * load, fs);
        c.loadLp.setup (FilterType::LowPass, std::min (14000.0 - 8000.0 * load, nyq), 0.707, 0.0, fs);
        c.twinLoadLp.setup (FilterType::LowPass, std::min (14000.0 - 8000.0 * load, nyq), 0.707, 0.0, fs);
    }
    fluxCoeff = kTwoPi * 100.0 / osRate;
    fluxPole = std::exp (-kTwoPi * 5.0 / osRate);
}

void DriverModule::prepareModule()
{
    for (auto& c : ch)
    {
        c.envelope.setTimes (0.010, 0.150, fs);
        c.compEnv.setTimes (0.005, 0.120, fs);
    }
    setParameters (params);
}

void DriverModule::resetModule() noexcept
{
    for (auto& c : ch)
    {
        for (auto& s : c.stage)
            s.reset();
        c.fluxShaper.reset();
        for (int s = 0; s < kMaxStages; ++s)
        {
            c.couple[(std::size_t) s].reset(); c.band[(std::size_t) s].reset();
            c.twinCouple[(std::size_t) s].reset(); c.twinBand[(std::size_t) s].reset();
        }
        c.voicing.reset(); c.twinVoicing.reset();
        c.low.reset(); c.presence.reset(); c.high.reset(); c.loadBump.reset(); c.loadLp.reset(); c.tilt.reset();
        c.twinLow.reset(); c.twinPresence.reset(); c.twinHigh.reset(); c.twinLoadBump.reset(); c.twinLoadLp.reset(); c.twinTilt.reset();
        c.envelope.reset();
        c.ctrlEnv = 0.0;
        c.compEnv.reset();
        c.flux = c.fluxResPrev = c.fluxXPrev = 0.0;
    }
}

void DriverModule::beginBlock (double* const* io, int numChannels, int n, const ModuleControl& ctl) noexcept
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
            const double xin = x[i] * inLane[(std::size_t) i];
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
            const double gs = std::pow (g, 1.0 / stageCount) * dbToAmplitude (stageDb) * sagGain;
            const double beta = spec.bias + 0.5 * std::clamp (params.bias, -1.0, 1.0) + chBias[(std::size_t) c]
                                - (spec.dynamicBias + 0.3 * sag) * std::min (env * g, 1.0);
            s.gStage[(std::size_t) i] = gs;
            s.bStage[(std::size_t) i] = std::clamp (gs * beta, -1.5, 1.5);
            if (i > 0 && gs == s.gStage[(std::size_t) i - 1] && s.bStage[(std::size_t) i] == s.bStage[(std::size_t) i - 1])
            {
                s.stageGain[(std::size_t) i] = s.stageGain[(std::size_t) i - 1];
                continue;
            }
            HarmonicShaper::Settings st = sStage;
            st.drive = gs;
            st.bias = s.bStage[(std::size_t) i];
            s.stageGain[(std::size_t) i] = HarmonicShaper::smallSignalGain (st);
        }
    }
}

void DriverModule::pre (int c, double* x, int n, bool twin) noexcept
{
    auto& s = ch[(std::size_t) c];
    auto& v = twin ? s.twinVoicing : s.voicing;
    for (int i = 0; i < n; ++i)
        x[i] = v.process (x[i] * s.compGain[(std::size_t) i]) / headroomLin;
}

double DriverModule::core (int c, double x, int i) noexcept
{
    auto& s = ch[(std::size_t) c];
    sStage.drive = s.gStage[(std::size_t) i];
    sStage.bias = s.bStage[(std::size_t) i];
    double v = x;
    for (int st = 0; st < stageCount; ++st)
    {
        v = s.stage[(std::size_t) st].process (v, sStage);
        if (st < stageCount - 1)
            v = s.band[(std::size_t) st].process (s.couple[(std::size_t) st].process (v));
    }
    if (fluxStage)
    {
        s.flux = fluxPole * s.flux + fluxCoeff * v;
        s.fluxShaper.process (s.flux, sFlux);
        const double r = s.fluxShaper.lastResidual();
        const double back = (r - fluxPole * s.fluxResPrev) / fluxCoeff;
        s.fluxResPrev = r;
        const double y = s.fluxXPrev + back;
        s.fluxXPrev = v;
        v = y;
    }
    return v;
}

double DriverModule::coreLinearSample (int c, double x, int i) noexcept
{
    auto& s = ch[(std::size_t) c];
    const double g1 = s.stageGain[(std::size_t) i];
    double v = x;
    for (int st = 0; st < stageCount; ++st)
    {
        v *= g1;
        if (st < stageCount - 1)
            v = s.twinBand[(std::size_t) st].process (s.twinCouple[(std::size_t) st].process (v));
    }
    return v;
}

void DriverModule::coreLinear (int c, double* x, int n) noexcept
{
    auto& s = ch[(std::size_t) c];
    for (int i = 0; i < n; ++i)
    {
        const double g1 = s.stageGain[(std::size_t) i];
        double v = x[i];
        for (int st = 0; st < stageCount; ++st)
        {
            v *= g1;
            if (st < stageCount - 1)
                v = s.twinBand[(std::size_t) st].process (s.twinCouple[(std::size_t) st].process (v));
        }
        x[i] = v;
    }
}

void DriverModule::post (int c, double* x, int n, bool twin) noexcept
{
    auto& s = ch[(std::size_t) c];
    for (int i = 0; i < n; ++i)
    {
        double v = x[i] * headroomLin;
        if (twin)
            v = s.twinLoadLp.process (s.twinLoadBump.process (s.twinTilt.process (s.twinHigh.process (s.twinPresence.process (s.twinLow.process (v))))));
        else
            v = s.loadLp.process (s.loadBump.process (s.tilt.process (s.high.process (s.presence.process (s.low.process (v))))));
        x[i] = v;
    }
}

void DriverModule::coreBlock (int channel, double* buf, int n) noexcept
{
    for (int i = 0, j = 0; i < n; ++i)
        for (int k = 0; k < factor; ++k, ++j)
            buf[j] = DriverModule::core (channel, buf[j], i);
}

} // namespace zygote::distort::dsp
