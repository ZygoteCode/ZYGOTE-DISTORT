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

int SaturatorModule::autoStagesFor (SaturatorType t, double baseRate) noexcept
{
    if (t == SaturatorType::TapeHysteresis) // the magnetisation curve is sharp: about 4x 48 kHz
        return baseRate >= 150000.0 ? 0 : (baseRate >= 75000.0 ? 1 : 2);
    if (t == SaturatorType::TransformerHysteresis) // low-frequency flux: about 2x 48 kHz
        return baseRate >= 75000.0 ? 0 : 1;
    if (t == SaturatorType::Transformer || baseRate >= 75000.0)
        return 0;
    return 1;
}

int SaturatorModule::coreDelayUsed() const noexcept
{
    if (zeroDelay)
        return 0; // every curve without delay (the wow / flutter line is the post delay)
    if (params.type == SaturatorType::TapeHysteresis || params.type == SaturatorType::TransformerHysteresis)
        return 0; // the magnetisation follows the field within the sample
    return params.type == SaturatorType::MultiStage ? stagesUsed : 1;
}

void SaturatorModule::allocateModule()
{
    const auto size = (std::size_t) (2 * wowCentre (Oversampler::kMaxStages, fs) + 8);
    for (auto& c : ch)
        for (auto& line : c.wowLine)
            line.assign (size, 0.0);
}

double SaturatorModule::hysteresisSlope (double h, double m, int direction) const noexcept
{
    // dM/dH of the Jiles-Atherton model (Ms = 1):
    //   [(1-c) dM (Man - M) / ((1-c) d k - alpha (Man - M)) + c Man'] / (1 - c alpha Man'),
    //   Man = L(Q), Q = (H + alpha M) / a, Man' = L'(Q) / a, L = Langevin, d = sign(dH),
    //   dM = 1 when Man - M has the sign of dH (irreversible motion), else 0.
    const double q = (h + jaAlpha * m) / jaA;
    double lq, dlq;
    if (std::abs (q) < 1.0e-3)
    {
        lq = q / 3.0 - q * q * q / 45.0;
        dlq = 1.0 / 3.0 - q * q / 15.0;
    }
    else if (std::abs (q) > 30.0)
    {
        lq = (q > 0.0 ? 1.0 : -1.0) - 1.0 / q;
        dlq = 1.0 / (q * q);
    }
    else
    {
        const double sh = std::sinh (q);
        lq = std::cosh (q) / sh - 1.0 / q;
        dlq = 1.0 / (q * q) - 1.0 / (sh * sh);
    }
    const double diff = lq - m;
    const double dM = (direction > 0) == (diff > 0.0) ? 1.0 : 0.0;
    const double den1 = (1.0 - jaC) * (double) direction * jaK - jaAlpha * diff;
    const double irr = (dM > 0.0 && std::abs (den1) > 1.0e-9) ? (1.0 - jaC) * diff / den1 : 0.0;
    const double rev = jaC * dlq / jaA;
    const double den = 1.0 - jaC * jaAlpha * dlq / jaA;
    return (irr + rev) / (std::abs (den) > 1.0e-9 ? den : 1.0e-9);
}

double SaturatorModule::hysteresis (Channel& s, double h) noexcept
{
    // RK4 in the field: the field moves linearly from hPrev to h during the sample.
    const double dh = h - s.hPrev;
    const int dir = dh >= 0.0 ? 1 : -1;
    const double hm = s.hPrev + 0.5 * dh;
    const double m = s.magnet;
    const double k1 = hysteresisSlope (s.hPrev, m, dir);
    const double k2 = hysteresisSlope (hm, m + 0.5 * dh * k1, dir);
    const double k3 = hysteresisSlope (hm, m + 0.5 * dh * k2, dir);
    const double k4 = hysteresisSlope (h, m + dh * k3, dir);
    double mn = m + dh * (k1 + 2.0 * k2 + 2.0 * k3 + k4) / 6.0;
    if (! std::isfinite (mn))
        mn = m;
    s.magnet = std::clamp (mn, -1.0, 1.0);
    s.hPrev = h;
    return s.magnet;
}

double SaturatorModule::tapeOutput (Channel& s, double h) noexcept
{
    const double m = hysteresis (s, h);
    const double q = h / jaA;
    const double anhysteretic = std::abs (q) < 1.0e-3 ? q / 3.0 - q * q * q / 45.0
                                                      : (std::abs (q) > 30.0 ? (q > 0.0 ? 1.0 : -1.0) - 1.0 / q : 1.0 / std::tanh (q) - 1.0 / q);
    return biasBlend * anhysteretic + (1.0 - biasBlend) * m;
}

void SaturatorModule::calibrateHysteresis() noexcept
{
    // Small-signal gain of the model (the in-phase fundamental of a tiny sine around the
    // demagnetised state): the output is normalised by it, so the type has unity small-signal
    // gain at 0 dB drive like every other curve.
    Channel probe;
    const int period = 64;
    const double amp = 1.0e-4;
    double acc = 0.0;
    for (int n = 0; n < 6 * period; ++n)
    {
        const double sn = std::sin (kTwoPi * (double) n / (double) period);
        const double m = tapeOutput (probe, amp * sn);
        if (n >= 5 * period)
            acc += m * sn;
    }
    const double mu = 2.0 * acc / ((double) period * amp);
    outScale = mu > 1.0e-6 ? 1.0 / (mu * hScale) : 1.0;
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
        case SaturatorType::TapeHysteresis: curve = ShapeType::Tanh; break; // the curve is the magnetisation model
        case SaturatorType::TransformerHysteresis: curve = ShapeType::Tanh; break;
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
    sMain.adaaOrder = adaaOrder;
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
    applyZeroDelay();
    // Multi-Stage always cascades: two stages, three with Density above 50 %.
    stagesUsed = p.type == SaturatorType::MultiStage ? 2 + (int) std::lround (clamp01 (p.density)) : 1;

    thresholdLin = dbToAmplitude (std::clamp (p.headroomDb, -24.0, 24.0));
    noiseLin = p.noiseDb > -119.0 ? dbToAmplitude (std::clamp (p.noiseDb, -120.0, -30.0)) : 0.0;
    if (p.type == SaturatorType::TapeHysteresis || p.type == SaturatorType::TransformerHysteresis)
    {
        // Softness widens the magnetisation curve, Density widens the hysteresis loop.
        const double a = 0.045 + 0.06 * clamp01 (p.softness);
        const double k = 0.03 + 0.12 * clamp01 (p.density);
        const double blend = 0.9 + 0.1 * std::clamp (p.bias, -1.0, 1.0) - 0.2 * std::max (0.0, -p.bias); // 0.6 .. 1.0
        beta0 = 0.0; // Bias is the tape bias here, not an operating-point offset
        if (a != jaA || k != jaK || blend != biasBlend)
        {
            jaA = a;
            jaK = k;
            biasBlend = blend;
            hScale = 3.0 * jaA; // full scale at 0 dB drive reaches Q = 3: the knee of the curve
            calibrateHysteresis();
        }
    }
    configureFilters();
}

void SaturatorModule::configureFilters() noexcept
{
    const double tilt = std::clamp (params.tilt, -12.0, 12.0);
    const double nyqOs = 0.45 * osRate;
    const bool tape = params.type == SaturatorType::Tape || params.type == SaturatorType::TapeHysteresis;
    auto setupLinear = [&] (TiltFilter& emph, TiltFilter& deEmph, Svf& tEmph, Svf& tDeEmph, Svf& bump, Svf& loss,
                            Svf& hp1, Svf& lp1, Svf& hp2, Svf& lp2) {
        emph.setup (1000.0, tilt, osRate);
        deEmph.setup (1000.0, -tilt, osRate);
        tEmph.setup (FilterType::HighShelf, 3000.0, 0.6, 4.0, osRate);
        tDeEmph.setup (FilterType::HighShelf, 3000.0, 0.6, -4.0, osRate);
        bump.setup (tape ? FilterType::Bell : FilterType::Off, 70.0, 1.0, 1.5, osRate);
        loss.setup (tape ? FilterType::LowPass : FilterType::Off, std::min (16000.0, nyqOs), 0.707, 0.0, osRate);
        hp1.setup (FilterType::HighPass, 20.0, 0.707, 0.0, osRate);
        hp2.setup (FilterType::HighPass, 20.0, 0.707, 0.0, osRate);
        lp1.setup (FilterType::LowPass, std::min (16000.0, nyqOs), 0.707, 0.0, osRate);
        lp2.setup (FilterType::LowPass, std::min (16000.0, nyqOs), 0.707, 0.0, osRate);
    };
    for (auto& c : ch)
    {
        setupLinear (c.emphasis, c.deEmphasis, c.tapeEmph, c.tapeDeEmph, c.headBump, c.hfLoss, c.interHp1, c.interLp1, c.interHp2, c.interLp2);
        for (auto& l : c.lin)
            setupLinear (l.emphasis, l.deEmphasis, l.tapeEmph, l.tapeDeEmph, l.headBump, l.hfLoss, l.hp1, l.lp1, l.hp2, l.lp2);
        c.noiseLp.setup (FilterType::LowPass, std::min (9000.0, nyqOs), 0.5, 0.0, osRate);
    }
    // White noise at the module rate: the in-band level is kept independent of the rate.
    noiseRateScale = std::sqrt ((double) factor);
    if (osRate != lastOs || fs != lastFs)
    {
        for (auto& c : ch)
        {
            c.split.setup (kSplitHz, 4, osRate);
            for (auto& l : c.lin)
                l.split.setup (kSplitHz, 4, osRate);
        }
        fluxCoeff = kTwoPi * kFluxRefHz / osRate;
        fluxPole = std::exp (-kTwoPi * kFluxCornerHz / osRate);
        lastOs = osRate;
        lastFs = fs;
    }
}

void SaturatorModule::prepareModule() noexcept
{
    for (auto& c : ch)
        c.envelope.setTimes (0.010, 0.150, fs);
    lastOs = lastFs = 0.0;
    wowOn = params.type == SaturatorType::TapeHysteresis && (params.wow > 0.0 || params.flutter > 0.0);
    wowDelay = wowCentre (stages, fs);
    configuredDepth = depthFor (params.type, wowOn, stages, fs, zeroDelay);
    jaA = -1.0; // force the calibration
    setParameters (params);
}

void SaturatorModule::resetModule() noexcept
{
    for (auto& c : ch)
    {
        c.main.reset(); c.soft.reset(); c.dense.reset(); c.stage2.reset(); c.stage3.reset(); c.low.reset(); c.high.reset();
        c.emphasis.reset(); c.deEmphasis.reset(); c.tapeEmph.reset(); c.tapeDeEmph.reset();
        c.headBump.reset(); c.hfLoss.reset();
        c.interHp1.reset(); c.interLp1.reset(); c.interHp2.reset(); c.interLp2.reset();
        c.split.reset();
        for (auto& l : c.lin)
        {
            l.emphasis.reset(); l.deEmphasis.reset(); l.tapeEmph.reset(); l.tapeDeEmph.reset();
            l.headBump.reset(); l.hfLoss.reset();
            l.hp1.reset(); l.lp1.reset(); l.hp2.reset(); l.lp2.reset();
            l.split.reset();
        }
        c.flux = c.residualPrev = c.xPrev = 0.0;
        c.envelope.reset();
        c.ctrlEnv = 0.0;
        c.noiseLp.reset();
        c.magnet = c.hPrev = 0.0;
        for (auto& line : c.wowLine)
            std::fill (line.begin(), line.end(), 0.0);
        c.wowWrite.fill (0);
    }
    for (auto& ph : wowPhase)
        ph = 0.0;
    ch[0].noiseState = 0x9E3779B9u;
    ch[1].noiseState = 0x7F4A7C15u;
}

void SaturatorModule::beginBlock (const double* const* io, int numChannels, int n, int stride, const ModuleControl& ctl) noexcept
{
    if (wowOn)
    {
        // Two slow (wow) and two fast (flutter) partials, deterministic, advanced per base sample:
        // the delay is the same for both channels (one tape) and for the linear paths.
        static constexpr double rates[4] = { 0.55, 0.37, 7.3, 11.9 };
        const double wow = 0.85 * clamp01 (params.wow), flutter = 0.06 * clamp01 (params.flutter);
        for (int i = 0; i < n; ++i)
        {
            for (int k = 0; k < 4; ++k)
            {
                wowPhase[k] += rates[k] / fs;
                wowPhase[k] -= std::floor (wowPhase[k]);
            }
            const double slow = 0.7 * std::sin (kTwoPi * wowPhase[0]) + 0.3 * std::sin (kTwoPi * wowPhase[1]);
            const double fast = 0.75 * std::sin (kTwoPi * wowPhase[2]) + 0.25 * std::sin (kTwoPi * wowPhase[3]);
            wowSamples[(std::size_t) i] = (double) wowDelay * (1.0 + std::clamp (wow * slow + flutter * fast, -0.9, 0.9));
        }
    }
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
            s.envelope.process (std::abs (x[i * stride] * inLane[(std::size_t) i]));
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
                case SaturatorType::TapeHysteresis:
                case SaturatorType::TransformerHysteresis:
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

void SaturatorModule::pre (int, double*, int, int) noexcept {}

namespace
{
    double hermite (const std::vector<double>& line, int write, double d) noexcept
    {
        const int size = (int) line.size();
        const int k = (int) d;
        const double f = d - k;
        auto at = [&] (int back) {
            int idx = write - back;
            idx += idx < 0 ? size : 0;
            idx += idx < 0 ? size : 0;
            return line[(std::size_t) idx];
        };
        const double y0 = at (k - 1), y1 = at (k), y2 = at (k + 1), y3 = at (k + 2);
        const double c1 = 0.5 * (y2 - y0), c2 = y0 - 2.5 * y1 + 2.0 * y2 - 0.5 * y3, c3 = 0.5 * (y3 - y0) + 1.5 * (y1 - y2);
        return ((c3 * f + c2) * f + c1) * f + y1;
    }
} // namespace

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
            y = std::pow (g, -compensation) * (g * (zeroDelay ? in : s.xPrev) + back);
            s.xPrev = in;
            break;
        }
        case SaturatorType::TapeHysteresis:
        {
            const double m = tapeOutput (s, g * in * hScale);
            y = m * outScale * std::pow (g, -compensation);
            break;
        }
        case SaturatorType::TransformerHysteresis:
        {
            // The core's flux (leaky integral of the driven signal, unity at 100 Hz) magnetises a
            // hysteretic core; the deviation from linear magnetisation returns through the inverse
            // of the integrator: low frequencies saturate first, with the loop's phase memory.
            const double u = g * in;
            s.flux = fluxPole * s.flux + fluxCoeff * u;
            const double m = tapeOutput (s, s.flux * hScale) * outScale; // small signal: m = flux
            const double r = m - s.flux;
            const double back = (r - fluxPole * s.residualPrev) / fluxCoeff;
            s.residualPrev = r;
            y = std::pow (g, -compensation) * (u + back);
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

double SaturatorModule::coreLinearSample (int c, double x, int i, int path) noexcept
{
    auto& s = ch[(std::size_t) c];
    auto& l = s.lin[(std::size_t) path];
    switch (params.type)
    {
        case SaturatorType::MultiStage:
        {
            const double g1 = s.gain[(std::size_t) i];
            double v = x * g1;
            if (stagesUsed >= 2)
                v = l.lp1.process (l.hp1.process (v)) * g1;
            if (stagesUsed >= 3)
                v = l.lp2.process (l.hp2.process (v)) * g1;
            return v;
        }
        case SaturatorType::FrequencyDependent:
        {
            double lo, hi;
            l.split.process (x, lo, hi);
            return s.gainLow[(std::size_t) i] * lo + s.gainHigh[(std::size_t) i] * hi;
        }
        case SaturatorType::Transformer:
        case SaturatorType::TapeHysteresis:
        case SaturatorType::TransformerHysteresis:
            return x * s.gain[(std::size_t) i];
        default:
        {
            double v = x;
            if (params.tilt != 0.0)
                v = l.emphasis.process (v);
            if (params.type == SaturatorType::Tape)
                v = l.tapeEmph.process (v);
            v *= s.gain[(std::size_t) i];
            if (params.type == SaturatorType::Tape)
                v = l.tapeDeEmph.process (v);
            if (params.tilt != 0.0)
                v = l.deEmphasis.process (v);
            return v;
        }
    }
}

void SaturatorModule::post (int c, double* x, int nRate, int path) noexcept
{
    auto& s = ch[(std::size_t) c];
    auto& bump = path == kMainPath ? s.headBump : s.lin[(std::size_t) path].headBump;
    auto& loss = path == kMainPath ? s.hfLoss : s.lin[(std::size_t) path].hfLoss;
    for (int j = 0; j < nRate; ++j)
        x[j] = loss.process (bump.process (x[j]));
    if (wowOn)
    {
        // Wow and flutter: the same modulated delay (centre wowDelay) on every path.
        auto& line = s.wowLine[(std::size_t) (path + 1)];
        int& w = s.wowWrite[(std::size_t) (path + 1)];
        const int size = (int) line.size();
        for (int j = 0; j < nRate; ++j)
        {
            w = (w + 1 == size) ? 0 : w + 1;
            line[(std::size_t) w] = x[j];
            x[j] = hermite (line, w, wowSamples[(std::size_t) (j >> stages)]);
        }
    }
    if (path == kMainPath && noiseLin > 0.0)
    {
        // Deterministic noise floor (xorshift32, fixed seed per channel): renders are reproducible.
        for (int j = 0; j < nRate; ++j)
        {
            s.noiseState ^= s.noiseState << 13;
            s.noiseState ^= s.noiseState >> 17;
            s.noiseState ^= s.noiseState << 5;
            const double r = ((double) s.noiseState / 4294967296.0) * 2.0 - 1.0;
            x[j] += noiseLin * noiseRateScale * 1.7320508 * s.noiseLp.process (r);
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
