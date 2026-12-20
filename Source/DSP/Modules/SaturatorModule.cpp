#include "DSP/Modules/SaturatorModule.h"

namespace zygote::distort::dsp
{
namespace
{
    double evenGainFor (double e) noexcept { return std::min (1.0, 1.0 + e) * (1.0 + std::max (e, 0.0)); }
    double oddGainFor (double e) noexcept { return std::min (1.0, 1.0 - e) * (1.0 + std::max (-e, 0.0)); }
    constexpr double kSplitHz = 600.0;
    constexpr double kFluxRefHz = 100.0;
    constexpr double kFluxCornerHz = 5.0;
} // namespace

int SaturatorModule::coreDelayUsed() const noexcept
{
    return params.type == SaturatorType::MultiStage ? stagesUsed : 1;
}

void SaturatorModule::setParameters (const SaturatorParams& p) noexcept
{
    params = p;
    ShapeParams sp;
    ShapeType curve = ShapeType::Tanh;
    double a0 = 1.0;
    beta0 = 0.0;
    dynBias = 0.0;
    driveScale = 1.0;
    residualScale = clamp01 (p.amount);
    dyn = std::clamp (p.dynamicResponse, -1.0, 1.0);
    switch (p.type)
    {
        case SaturatorType::Tube:        curve = ShapeType::AsymSoft; a0 = 0.6; beta0 = 0.10; dynBias = 0.2; break;
        case SaturatorType::Tape:        curve = ShapeType::Tanh; beta0 = 0.03; dyn = std::clamp (dyn - 0.3, -1.0, 1.0); break;
        case SaturatorType::Transformer: curve = ShapeType::Tanh; break;
        case SaturatorType::Console:     curve = ShapeType::Arctan; beta0 = 0.03; driveScale = 0.5; break;
        case SaturatorType::Diode:       curve = ShapeType::DiodeAsym; a0 = 0.6; break;
        case SaturatorType::Transistor:  curve = ShapeType::AsymKnee; a0 = 0.7; sp.knee = 0.4; break;
        case SaturatorType::Soft:        curve = ShapeType::Tanh; break;
        case SaturatorType::Asymmetric:  curve = ShapeType::Tanh; beta0 = 0.25; break;
        case SaturatorType::Dynamic:     curve = ShapeType::Tanh; dyn = std::clamp (dyn + 0.5, -1.0, 1.0); break;
        case SaturatorType::FrequencyDependent: curve = ShapeType::Tanh; break;
        case SaturatorType::MultiStage:  curve = ShapeType::Tanh; break;
        case SaturatorType::Harmonic:
        {
            curve = ShapeType::Chebyshev;
            const double hb = std::clamp (p.harmonicBalance, -1.0, 1.0);
            const double d = clamp01 (p.density);
            sp.cheb[2] = 0.08 * (1.0 + hb);
            sp.cheb[3] = 0.06 * (1.0 - hb);
            sp.cheb[4] = 0.03 * d * (1.0 + hb) * 0.5;
            sp.cheb[5] = 0.02 * d * (1.0 - hb) * 0.5;
            sp.cheb[6] = 0.01 * d * (1.0 + hb) * 0.5;
            break;
        }
        case SaturatorType::Parallel:    curve = ShapeType::AsymSoft; a0 = 0.7; driveScale = 4.0; residualScale *= 0.5; break;
        case SaturatorType::Count:       break;
    }
    if (p.type == SaturatorType::Transistor)
        sp.knee = 0.1 + 0.8 * clamp01 (p.softness);
    sp.asym = a0;
    beta0 += 0.5 * std::clamp (p.bias, -1.0, 1.0);

    sMain = HarmonicShaper::Settings {};
    sMain.type = curve;
    sMain.params = sp;
    sMain.antialias = antialias;
    sMain.compensation = compensation;
    const double e = p.type == SaturatorType::Harmonic ? 0.0 : std::clamp (p.harmonicBalance, -1.0, 1.0);
    sMain.evenGain = evenGainFor (e) * residualScale;
    sMain.oddGain = oddGainFor (e) * residualScale;

    sSoft = sMain;
    sSoft.type = ShapeType::Arctan;
    softMix = (p.type == SaturatorType::Harmonic || p.type == SaturatorType::Transformer) ? 0.0 : clamp01 (p.softness) * 0.8;
    if (p.type == SaturatorType::Transistor)
        softMix = 0.0; // softness already sets its knee

    sDense = sMain;
    sDense.type = ShapeType::KneeClip;
    sDense.params.knee = 0.2;
    denseMix = (p.type == SaturatorType::MultiStage || p.type == SaturatorType::Harmonic) ? 0.0 : 0.5 * clamp01 (p.density);

    sStage = sMain;
    for (auto* st : { &sMain, &sSoft, &sDense, &sStage })
        st->version = HarmonicShaper::nextVersion();
    // Multi-Stage always cascades: two stages, three with Density above 50 %.
    stagesUsed = p.type == SaturatorType::MultiStage ? 2 + (int) std::lround (clamp01 (p.density)) : 1;

    thresholdLin = dbToAmplitude (std::clamp (p.headroomDb, -24.0, 24.0));
    noiseLin = p.noiseDb > -119.0 ? dbToAmplitude (std::clamp (p.noiseDb, -120.0, -30.0)) : 0.0;
    configureFilters();
}

void SaturatorModule::configureFilters() noexcept
{
    const double tilt = std::clamp (params.tilt, -12.0, 12.0);
    const double nyqOs = 0.45 * osRate, nyq = 0.45 * fs;
    for (auto& c : ch)
    {
        c.emphasis.setup (1000.0, tilt, osRate);
        c.deEmphasis.setup (1000.0, -tilt, osRate);
        c.twinEmphasis.setup (1000.0, tilt, osRate);
        c.twinDeEmphasis.setup (1000.0, -tilt, osRate);
        c.tapeEmph.setup (FilterType::HighShelf, 3000.0, 0.6, 4.0, osRate);
        c.tapeDeEmph.setup (FilterType::HighShelf, 3000.0, 0.6, -4.0, osRate);
        c.twinTapeEmph.setup (FilterType::HighShelf, 3000.0, 0.6, 4.0, osRate);
        c.twinTapeDeEmph.setup (FilterType::HighShelf, 3000.0, 0.6, -4.0, osRate);
        const bool tape = params.type == SaturatorType::Tape;
        c.headBump.setup (tape ? FilterType::Bell : FilterType::Off, 70.0, 1.0, 1.5, fs);
        c.twinHeadBump.setup (tape ? FilterType::Bell : FilterType::Off, 70.0, 1.0, 1.5, fs);
        c.hfLoss.setup (tape ? FilterType::LowPass : FilterType::Off, std::min (16000.0, nyq), 0.707, 0.0, fs);
        c.twinHfLoss.setup (tape ? FilterType::LowPass : FilterType::Off, std::min (16000.0, nyq), 0.707, 0.0, fs);
        c.interHp1.setup (FilterType::HighPass, 20.0, 0.707, 0.0, osRate);
        c.interHp2.setup (FilterType::HighPass, 20.0, 0.707, 0.0, osRate);
        c.interLp1.setup (FilterType::LowPass, std::min (16000.0, nyqOs), 0.707, 0.0, osRate);
        c.interLp2.setup (FilterType::LowPass, std::min (16000.0, nyqOs), 0.707, 0.0, osRate);
        c.twinHp1.setup (FilterType::HighPass, 20.0, 0.707, 0.0, osRate);
        c.twinHp2.setup (FilterType::HighPass, 20.0, 0.707, 0.0, osRate);
        c.twinLp1.setup (FilterType::LowPass, std::min (16000.0, nyqOs), 0.707, 0.0, osRate);
        c.twinLp2.setup (FilterType::LowPass, std::min (16000.0, nyqOs), 0.707, 0.0, osRate);
        c.noiseLp.setup (FilterType::LowPass, std::min (9000.0, nyq), 0.5, 0.0, fs);
    }
    if (osRate != lastOs || fs != lastFs)
    {
        for (auto& c : ch)
        {
            c.split.setup (kSplitHz, 4, osRate);
            c.twinSplit.setup (kSplitHz, 4, osRate);
        }
        fluxCoeff = kTwoPi * kFluxRefHz / osRate;
        fluxPole = std::exp (-kTwoPi * kFluxCornerHz / osRate);
        lastOs = osRate;
        lastFs = fs;
    }
}

void SaturatorModule::prepareModule()
{
    for (auto& c : ch)
        c.envelope.setTimes (0.010, 0.150, fs);
    lastOs = lastFs = 0.0;
    setParameters (params);
}

void SaturatorModule::resetModule() noexcept
{
    for (auto& c : ch)
    {
        c.main.reset(); c.soft.reset(); c.dense.reset(); c.stage2.reset(); c.stage3.reset(); c.low.reset(); c.high.reset();
        c.emphasis.reset(); c.deEmphasis.reset(); c.tapeEmph.reset(); c.tapeDeEmph.reset();
        c.twinEmphasis.reset(); c.twinDeEmphasis.reset(); c.twinTapeEmph.reset(); c.twinTapeDeEmph.reset();
        c.headBump.reset(); c.hfLoss.reset(); c.twinHeadBump.reset(); c.twinHfLoss.reset();
        c.interHp1.reset(); c.interLp1.reset(); c.interHp2.reset(); c.interLp2.reset();
        c.twinHp1.reset(); c.twinLp1.reset(); c.twinHp2.reset(); c.twinLp2.reset();
        c.split.reset(); c.twinSplit.reset();
        c.flux = c.residualPrev = c.xPrev = 0.0;
        c.envelope.reset();
        c.ctrlEnv = 0.0;
        c.noiseLp.reset();
    }
    ch[0].noiseState = 0x9E3779B9u;
    ch[1].noiseState = 0x7F4A7C15u;
}

void SaturatorModule::beginBlock (double* const* io, int numChannels, int n, const ModuleControl& ctl) noexcept
{
    for (int c = 0; c < kMaxChannels; ++c)
    {
        auto& s = ch[(std::size_t) c];
        const double* x = io[std::min (c, numChannels - 1)];
        // The level-dependent drive and bias follow the envelope at control rate (once per
        // sub-block): the operating point then stays constant inside the sub-block, which keeps
        // f(b), f'(b) and the small-signal gain cached (the envelope moves over 10-150 ms).
        // Control value taken at the start of each 32-sample segment (host-block independent).
        if (ctl.controlTick)
            s.ctrlEnv = s.envelope.value();
        for (int i = 0; i < n; ++i)
            s.envelope.process (std::abs (x[i] * inLane[(std::size_t) i]));
        const double env = s.ctrlEnv;
        const double dynDb = dyn != 0.0 ? dyn * 0.5 * std::clamp (amplitudeToDb (env) + 18.0, -24.0, 24.0) : 0.0;
        const double staticGain = dbToAmplitude (chDriveDb[(std::size_t) c] + dynDb) * driveScale;
        for (int i = 0; i < n; ++i)
        {
            const double g = std::clamp (driveLin[(std::size_t) c][(std::size_t) i] * staticGain, 1.0e-3, 3000.0);
            const double beta = beta0 + chBias[(std::size_t) c] - dynBias * std::min (env * g, 1.0);
            const double b = std::clamp (g * beta, -1.5, 1.5);
            s.g[(std::size_t) i] = g;
            s.b[(std::size_t) i] = b;
            if (i > 0 && g == s.g[(std::size_t) i - 1] && b == s.b[(std::size_t) i - 1])
            {
                s.gain[(std::size_t) i] = s.gain[(std::size_t) i - 1];
                s.gainLow[(std::size_t) i] = s.gainLow[(std::size_t) i - 1];
                s.gainHigh[(std::size_t) i] = s.gainHigh[(std::size_t) i - 1];
                continue;
            }
            HarmonicShaper::Settings st = sMain;
            st.drive = g;
            st.bias = b;
            switch (params.type)
            {
                case SaturatorType::Transformer:
                    s.gain[(std::size_t) i] = std::pow (g, 1.0 - compensation);
                    break;
                case SaturatorType::MultiStage:
                    st.drive = std::pow (g, 1.0 / stagesUsed);
                    st.bias = 0.0;
                    s.gain[(std::size_t) i] = HarmonicShaper::smallSignalGain (st); // per stage
                    break;
                case SaturatorType::FrequencyDependent:
                    st.bias = 0.0;
                    st.drive = g * std::clamp (params.lowSat, 0.0, 4.0);
                    s.gainLow[(std::size_t) i] = HarmonicShaper::smallSignalGain (st);
                    st.drive = g * std::clamp (params.highSat, 0.0, 4.0);
                    s.gainHigh[(std::size_t) i] = HarmonicShaper::smallSignalGain (st);
                    break;
                default:
                    s.gain[(std::size_t) i] = HarmonicShaper::smallSignalGain (st);
                    break;
            }
        }
    }
}

void SaturatorModule::pre (int, double*, int, bool) noexcept {}

double SaturatorModule::core (int c, double x, int i) noexcept
{
    auto& s = ch[(std::size_t) c];
    const double g = s.g[(std::size_t) i], b = s.b[(std::size_t) i];
    double in = x / thresholdLin;
    double y;
    switch (params.type)
    {
        case SaturatorType::Transformer:
        {
            // Flux of the driven signal; the curve saturates the flux, its residual returns through
            // the inverse of the integrator: low frequencies (large flux) saturate first.
            const double u = g * in;
            s.flux = fluxPole * s.flux + fluxCoeff * u;
            HarmonicShaper::Settings st = sMain;
            st.drive = 1.0;
            st.bias = 0.0;
            st.compensation = 0.0;
            s.main.process (s.flux, st);
            const double r = s.main.lastResidual();
            const double back = (r - fluxPole * s.residualPrev) / fluxCoeff;
            s.residualPrev = r;
            y = std::pow (g, -compensation) * (g * s.xPrev + back);
            s.xPrev = in;
            break;
        }
        case SaturatorType::MultiStage:
        {
            sStage.drive = std::pow (g, 1.0 / stagesUsed);
            sStage.bias = 0.0;
            double v = s.main.process (in, sStage);
            if (stagesUsed >= 2)
                v = s.stage2.process (s.interLp1.process (s.interHp1.process (v)), sStage);
            if (stagesUsed >= 3)
                v = s.stage3.process (s.interLp2.process (s.interHp2.process (v)), sStage);
            y = v;
            break;
        }
        case SaturatorType::FrequencyDependent:
        {
            double lo, hi;
            s.split.process (in, lo, hi);
            HarmonicShaper::Settings st = sMain;
            st.bias = 0.0;
            st.drive = g * std::clamp (params.lowSat, 0.0, 4.0);
            const double yl = s.low.process (lo, st);
            st.drive = g * std::clamp (params.highSat, 0.0, 4.0);
            const double yh = s.high.process (hi, st);
            y = yl + yh;
            break;
        }
        default:
        {
            if (params.tilt != 0.0)
                in = s.emphasis.process (in);
            if (params.type == SaturatorType::Tape)
                in = s.tapeEmph.process (in);
            sMain.drive = g;
            sMain.bias = b;
            double v = s.main.process (in, sMain);
            if (softMix > 0.0)
            {
                sSoft.drive = g;
                sSoft.bias = b;
                v += softMix * (s.soft.process (in, sSoft) - v);
            }
            if (denseMix > 0.0)
            {
                sDense.drive = g;
                sDense.bias = b;
                v += denseMix * (s.dense.process (in, sDense) - v);
            }
            if (params.type == SaturatorType::Tape)
                v = s.tapeDeEmph.process (v);
            if (params.tilt != 0.0)
                v = s.deEmphasis.process (v);
            y = v;
            break;
        }
    }
    return y * thresholdLin;
}

bool SaturatorModule::twinOversampled() const noexcept
{
    switch (params.type)
    {
        case SaturatorType::MultiStage:
        case SaturatorType::FrequencyDependent:
        case SaturatorType::Tape:
            return true;
        case SaturatorType::Transformer:
            return false;
        default:
            return params.tilt != 0.0;
    }
}

double SaturatorModule::coreLinearSample (int c, double x, int i) noexcept
{
    auto& s = ch[(std::size_t) c];
    switch (params.type)
    {
        case SaturatorType::MultiStage:
        {
            const double g1 = s.gain[(std::size_t) i];
            double v = x * g1;
            if (stagesUsed >= 2)
                v = s.twinLp1.process (s.twinHp1.process (v)) * g1;
            if (stagesUsed >= 3)
                v = s.twinLp2.process (s.twinHp2.process (v)) * g1;
            return v;
        }
        case SaturatorType::FrequencyDependent:
        {
            double lo, hi;
            s.twinSplit.process (x, lo, hi);
            return s.gainLow[(std::size_t) i] * lo + s.gainHigh[(std::size_t) i] * hi;
        }
        default:
        {
            double v = x;
            if (params.tilt != 0.0)
                v = s.twinEmphasis.process (v);
            if (params.type == SaturatorType::Tape)
                v = s.twinTapeEmph.process (v);
            v *= s.gain[(std::size_t) i];
            if (params.type == SaturatorType::Tape)
                v = s.twinTapeDeEmph.process (v);
            if (params.tilt != 0.0)
                v = s.twinDeEmphasis.process (v);
            return v;
        }
    }
}

void SaturatorModule::coreLinear (int c, double* x, int n) noexcept
{
    auto& s = ch[(std::size_t) c];
    for (int i = 0; i < n; ++i)
        x[i] *= s.gain[(std::size_t) i];
}

void SaturatorModule::post (int c, double* x, int n, bool twin) noexcept
{
    auto& s = ch[(std::size_t) c];
    auto& bump = twin ? s.twinHeadBump : s.headBump;
    auto& loss = twin ? s.twinHfLoss : s.hfLoss;
    for (int i = 0; i < n; ++i)
        x[i] = loss.process (bump.process (x[i]));
    if (! twin && noiseLin > 0.0)
    {
        // Deterministic noise floor (xorshift32, fixed seed per channel): renders are reproducible.
        for (int i = 0; i < n; ++i)
        {
            s.noiseState ^= s.noiseState << 13;
            s.noiseState ^= s.noiseState >> 17;
            s.noiseState ^= s.noiseState << 5;
            const double r = ((double) s.noiseState / 4294967296.0) * 2.0 - 1.0;
            x[i] += noiseLin * 1.7320508 * s.noiseLp.process (r);
        }
    }
}

void SaturatorModule::coreBlock (int channel, double* buf, int n) noexcept
{
    for (int i = 0, j = 0; i < n; ++i)
        for (int k = 0; k < factor; ++k, ++j)
            buf[j] = SaturatorModule::core (channel, buf[j], i);
}

} // namespace zygote::distort::dsp
