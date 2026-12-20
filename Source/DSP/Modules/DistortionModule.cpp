#include "DSP/Modules/DistortionModule.h"

namespace zygote::distort::dsp
{
namespace
{
    constexpr double kFmMaxDelayS = 0.002;

    double evenGainFor (double e) noexcept { return std::min (1.0, 1.0 + e) * (1.0 + std::max (e, 0.0)); }
    double oddGainFor (double e) noexcept { return std::min (1.0, 1.0 - e) * (1.0 + std::max (-e, 0.0)); }
} // namespace

bool DistortionModule::isShaperType() const noexcept
{
    switch (params.type)
    {
        case DistortionType::Feedback:
        case DistortionType::MultiStage:
        case DistortionType::RingModulation:
        case DistortionType::SampleRateReduction:
        case DistortionType::FrequencyModulation:
            return false;
        default:
            return true;
    }
}

int DistortionModule::coreDelayUsed() const noexcept
{
    // Every path ends with the ceiling shaper (one sample).
    switch (params.type)
    {
        case DistortionType::MultiStage:
            return 4;
        case DistortionType::RingModulation:
        case DistortionType::SampleRateReduction:
        case DistortionType::FrequencyModulation:
            return 2; // drive pre-shaper + ceiling
        default:
            return 2; // curve (+ parallel density curve) + ceiling
    }
}

void DistortionModule::setParameters (const DistortionParams& p) noexcept
{
    params = p;
    const auto t = p.type;
    ShapeParams sp;
    sp.knee = 0.5;
    sp.asym = 1.0;
    ShapeType curve = ShapeType::Tanh;
    double a0 = 1.0; // type default negative-side ceiling (asymmetric curves)
    switch (t)
    {
        case DistortionType::SoftClip:            curve = ShapeType::KneeClip; sp.knee = 0.05 + 0.95 * clamp01 (p.knee); break;
        case DistortionType::HardClip:            curve = ShapeType::HardClip; break;
        case DistortionType::SymmetricClip:       curve = ShapeType::Cubic; break;
        case DistortionType::AsymmetricClip:      curve = ShapeType::AsymKnee; sp.knee = 0.02 + 0.6 * clamp01 (p.knee); a0 = 0.5; break;
        case DistortionType::TubeInspired:        curve = ShapeType::AsymSoft; a0 = 0.6; break;
        case DistortionType::DiodeInspired:       curve = ShapeType::DiodeAsym; a0 = 0.3 + 0.6 * clamp01 (p.shape); break;
        case DistortionType::TransistorInspired:  curve = ShapeType::AsymKnee; sp.knee = 0.02 + 0.3 * clamp01 (p.knee); a0 = 0.6; break;
        case DistortionType::Foldback:            curve = ShapeType::TriangleFold; break;
        case DistortionType::Wavefold:            curve = ShapeType::SineFold; break;
        case DistortionType::Rectifier:           curve = ShapeType::HalfRectifier; break;
        case DistortionType::FullWave:            curve = ShapeType::FullRectifier; break;
        case DistortionType::HalfWave:            curve = ShapeType::HalfRectifier; break;
        case DistortionType::Polynomial:
            curve = ShapeType::Chebyshev;
            // y = x + a2 x^2 + a3 x^3 with x^2 = (1 + T2)/2, x^3 = (3 T1 + T3)/4.
            sp.cheb[2] = 0.5 * 0.4 * clamp01 (p.shape);
            sp.cheb[3] = 0.25 * -0.3 * (1.0 - clamp01 (p.shape));
            break;
        case DistortionType::Chebyshev:
            curve = ShapeType::Chebyshev;
            for (int k = 2; k <= 6; ++k)
                sp.cheb[(std::size_t) k] = std::clamp (p.harmonics[(std::size_t) k], -1.0, 1.0);
            break;
        case DistortionType::SineShaper:          curve = ShapeType::SineShaper; break;
        case DistortionType::Quantization:
        case DistortionType::BitReduction:
            curve = ShapeType::Quantizer;
            sp.step = std::pow (2.0, 1.0 - std::clamp (p.bits, 1.0, 24.0));
            break;
        case DistortionType::Dynamic:             curve = ShapeType::KneeClip; sp.knee = 0.05 + 0.95 * clamp01 (p.knee); break;
        case DistortionType::Spectral:            curve = ShapeType::KneeClip; sp.knee = 0.05 + 0.95 * clamp01 (p.knee); break;
        default:                                  curve = ShapeType::Tanh; break;
    }
    const double sym = std::clamp (p.symmetry, -1.0, 1.0);
    sp.asym = std::clamp (a0 - 0.4 * std::abs (sym), 0.1, 1.0);
    mirror = sym < 0.0 && a0 < 1.0;

    sMain.type = curve;
    sMain.params = sp;
    sMain.antialias = antialias && t != DistortionType::BitReduction;
    sMain.compensation = compensation;
    const double e = std::clamp (p.evenOdd, -1.0, 1.0);
    sMain.evenGain = evenGainFor (e);
    sMain.oddGain = oddGainFor (e);
    // Rectifier: adjustable rectification (Shape 0: mostly linear with a little octave, 0.5: more
    // octave than the ideal half-wave rectifier, 1: towards full-wave). Half-Wave is the ideal one.
    if (t == DistortionType::Rectifier)
        sMain.evenGain *= 0.5 + 1.5 * clamp01 (p.shape);

    sDense = sMain;
    sDense.type = ShapeType::KneeClip;
    sDense.params.knee = 0.05;
    densityMix = isShaperType() ? 0.5 * clamp01 (p.density) : 0.0;

    sCeil = HarmonicShaper::Settings {};
    sCeil.type = ShapeType::KneeClip;
    sCeil.params.knee = 0.3;
    sCeil.compensation = 1.0;
    sCeil.antialias = antialias;
    ceilingOn = p.ceilingDb < 5.99;
    ceilingLin = ceilingOn ? dbToAmplitude (std::clamp (p.ceilingDb, -24.0, 6.0)) : 1000.0;

    sStage = sMain;
    sStage.type = ShapeType::Tanh;
    sPre = HarmonicShaper::Settings {};
    sPre.type = ShapeType::Tanh;
    sPre.antialias = antialias;
    sPre.compensation = compensation;
    for (auto* st : { &sMain, &sDense, &sCeil, &sStage, &sPre })
        st->version = HarmonicShaper::nextVersion();

    thresholdLin = dbToAmplitude (std::clamp (p.thresholdDb, -36.0, 12.0));
    companding = t == DistortionType::Quantization;
    muLaw = 1.0 + 254.0 * clamp01 (p.shape);
    muNorm = 1.0 / std::log1p (muLaw);
    // Spectral: frequency-dependent drive (highs driven harder by default; Shape moves the tilt
    // from -6 dB to +18 dB); Tone adds to it.
    emphasisDb = std::clamp (p.toneTilt, -12.0, 12.0) + (t == DistortionType::Spectral ? 6.0 + (clamp01 (p.shape) - 0.5) * 24.0 : 0.0);
    feedbackNorm = std::clamp (p.feedback, -0.95, 0.95);
    for (auto& c : ch)
    {
        c.emphasis.setup (1000.0, emphasisDb, osRate);
        c.deEmphasis.setup (1000.0, -emphasisDb, osRate);
        c.twinEmphasis.setup (1000.0, emphasisDb, osRate);
        c.twinDeEmphasis.setup (1000.0, -emphasisDb, osRate);
        c.feedbackLp.setup (FilterType::LowPass, std::clamp (p.feedbackToneHz, 200.0, 0.45 * osRate), 0.707, 0.0, osRate);
        const double lpHz = std::min (2000.0 * std::pow (2.0, 4.0 * clamp01 (p.shape)), 0.45 * osRate);
        c.interLp1.setup (FilterType::LowPass, lpHz, 0.707, 0.0, osRate);
        c.interLp2.setup (FilterType::LowPass, lpHz, 0.707, 0.0, osRate);
        c.twinLp1.setup (FilterType::LowPass, lpHz, 0.707, 0.0, osRate);
        c.twinLp2.setup (FilterType::LowPass, lpHz, 0.707, 0.0, osRate);
    }
}

void DistortionModule::prepareModule()
{
    for (auto& c : ch)
    {
        c.fmLine.assign ((std::size_t) std::ceil (kFmMaxDelayS * fs * 32.0) + 8, 0.0);
        c.twinFmLine.assign ((std::size_t) std::ceil (kFmMaxDelayS * fs) + 8, 0.0);
        c.interHp1.setup (FilterType::HighPass, 40.0, 0.707, 0.0, osRate);
        c.interHp2.setup (FilterType::HighPass, 40.0, 0.707, 0.0, osRate);
        c.twinHp1.setup (FilterType::HighPass, 40.0, 0.707, 0.0, osRate);
        c.twinHp2.setup (FilterType::HighPass, 40.0, 0.707, 0.0, osRate);
        c.envelope.setTimes (0.005, 0.080, fs);
    }
    setParameters (params);
}

void DistortionModule::resetModule() noexcept
{
    for (auto& c : ch)
    {
        c.main.reset(); c.dense.reset(); c.ceiling.reset(); c.stage2.reset(); c.stage3.reset(); c.pre.reset();
        c.emphasis.reset(); c.deEmphasis.reset(); c.twinEmphasis.reset(); c.twinDeEmphasis.reset();
        c.interHp1.reset(); c.interLp1.reset(); c.interHp2.reset(); c.interLp2.reset();
        c.twinHp1.reset(); c.twinLp1.reset(); c.twinHp2.reset(); c.twinLp2.reset();
        c.feedbackLp.reset();
        c.feedbackState = 0.0;
        std::fill (c.fmLine.begin(), c.fmLine.end(), 0.0);
        std::fill (c.twinFmLine.begin(), c.twinFmLine.end(), 0.0);
        c.fmWrite = c.twinFmWrite = 0;
        c.ringPhase = c.srPhase = c.srHeld = c.srPrevHeld = 0.0;
        c.envelope.reset();
        c.ctrlEnv = 0.0;
    }
}

void DistortionModule::beginBlock (double* const* io, int numChannels, int n, const ModuleControl& ctl) noexcept
{
    const auto t = params.type;
    const bool symmetricCurve = ! (sMain.type == ShapeType::DiodeAsym || sMain.type == ShapeType::AsymSoft
                                   || sMain.type == ShapeType::AsymKnee);
    double dyn = std::clamp (params.dynamics, -1.0, 1.0);
    // Dynamic: the drive follows the envelope by design (Shape 0.5: louder passages are driven
    // harder; Shape 0: quieter ones are); Dynamics adds to it.
    if (t == DistortionType::Dynamic)
        dyn = std::clamp (dyn + 2.0 * clamp01 (params.shape) - 0.5, -1.0, 1.0);
    const double beta0 = 0.5 * std::clamp (params.bias, -1.0, 1.0)
                         + (symmetricCurve ? 0.4 * std::clamp (params.symmetry, -1.0, 1.0) + 0.25 * std::max (params.evenOdd, 0.0) : 0.0);
    const double preGain = (t == DistortionType::Foldback || t == DistortionType::Wavefold || t == DistortionType::SineShaper)
                               ? 1.0 + 3.0 * clamp01 (params.shape)
                               : 1.0;
    for (int c = 0; c < kMaxChannels; ++c)
    {
        auto& s = ch[(std::size_t) c];
        const double* x = io[std::min (c, numChannels - 1)];
        // Envelope-dependent drive and bias at control rate (once per sub-block); the transient
        // drive reduction stays per sample.
        // Control value taken at the start of each 32-sample segment (host-block independent).
        if (ctl.controlTick)
            s.ctrlEnv = s.envelope.value();
        for (int i = 0; i < n; ++i)
            s.envelope.process (std::abs (x[i] * inLane[(std::size_t) i]));
        const double env = s.ctrlEnv;
        const double dynDb = dyn != 0.0 ? dyn * 0.5 * std::clamp (amplitudeToDb (env) + 18.0, -24.0, 24.0) : 0.0;
        const double staticGain = dbToAmplitude (chDriveDb[(std::size_t) c] + dynDb) * preGain;
        const double tp = 12.0 * clamp01 (params.transientPreserve);
        double lastOff = 0.0, lastOffLin = 1.0;
        for (int i = 0; i < n; ++i)
        {
            const double offDb = -tp * ctl.transient[(std::size_t) c][(std::size_t) i];
            if (offDb != lastOff)
            {
                lastOff = offDb;
                lastOffLin = dbToAmplitude (offDb);
            }
            const double g = std::clamp (driveLin[(std::size_t) c][(std::size_t) i] * staticGain * lastOffLin, 1.0e-3, 3000.0);
            double beta = beta0 + chBias[(std::size_t) c];
            if (t == DistortionType::TubeInspired)
                beta -= 0.3 * clamp01 (params.shape) * std::min (env * g, 1.0); // bias follows the level
            const double b = std::clamp (g * beta, -1.5, 1.5);
            s.g[(std::size_t) i] = g;
            s.b[(std::size_t) i] = b;
            if (i > 0 && g == s.g[(std::size_t) i - 1] && b == s.b[(std::size_t) i - 1])
            {
                s.gain[(std::size_t) i] = s.gain[(std::size_t) i - 1];
                continue;
            }

            // Small-signal gain of the core at this sample (twin).
            double gain;
            switch (t)
            {
                case DistortionType::MultiStage:
                {
                    HarmonicShaper::Settings st = sStage;
                    st.drive = std::cbrt (g);
                    st.bias = 0.0;
                    gain = HarmonicShaper::smallSignalGain (st); // per stage; applied three times in the twin
                    break;
                }
                case DistortionType::RingModulation:
                case DistortionType::SampleRateReduction:
                case DistortionType::FrequencyModulation:
                {
                    HarmonicShaper::Settings st = sPre;
                    st.drive = g;
                    gain = HarmonicShaper::smallSignalGain (st);
                    if (t == DistortionType::RingModulation)
                        gain *= 1.0 - clamp01 (params.shape);
                    break;
                }
                case DistortionType::Feedback:
                default:
                {
                    HarmonicShaper::Settings st = sMain;
                    st.drive = g;
                    st.bias = b;
                    gain = HarmonicShaper::smallSignalGain (st);
                    break;
                }
            }
            s.gain[(std::size_t) i] = gain;
        }
    }
}

void DistortionModule::pre (int, double*, int, bool) noexcept {}
void DistortionModule::post (int, double*, int, bool) noexcept {}

double DistortionModule::fractionalRead (const std::vector<double>& line, int write, double d) const noexcept
{
    // Cubic Hermite interpolation of the sample written d samples ago (d >= 1).
    const int size = (int) line.size();
    const int k = (int) std::floor (d);
    const double f = d - k;
    auto at = [&] (int back) { return line[(std::size_t) (((write - back) % size + size) % size)]; };
    const double y0 = at (k - 1), y1 = at (k), y2 = at (k + 1), y3 = at (k + 2);
    const double c0 = y1, c1 = 0.5 * (y2 - y0), c2 = y0 - 2.5 * y1 + 2.0 * y2 - 0.5 * y3, c3 = 0.5 * (y3 - y0) + 1.5 * (y1 - y2);
    return ((c3 * f + c2) * f + c1) * f + c0;
}

double DistortionModule::core (int c, double x, int i) noexcept
{
    auto& s = ch[(std::size_t) c];
    const double g = s.g[(std::size_t) i], b = s.b[(std::size_t) i];
    double y;
    switch (params.type)
    {
        case DistortionType::Feedback:
        {
            sMain.drive = g;
            sMain.bias = b;
            // Normalised by the small-signal gain: the loop gain is |feedback| * slope < 1, so the
            // loop is stable for small signals and bounded for large ones (the curve is bounded).
            const double gss = std::max (s.gain[(std::size_t) i], 1.0e-3);
            const double fb = s.feedbackLp.process (s.feedbackState) / gss;
            y = s.main.process (x + feedbackNorm * fb, sMain);
            s.feedbackState = std::isfinite (y) ? y : 0.0;
            break;
        }
        case DistortionType::MultiStage:
        {
            sStage.drive = std::cbrt (g);
            sStage.bias = 0.0;
            double v = s.main.process (x, sStage);
            v = s.interLp1.process (s.interHp1.process (v));
            v = s.stage2.process (v, sStage);
            v = s.interLp2.process (s.interHp2.process (v));
            y = s.stage3.process (v, sStage);
            break;
        }
        case DistortionType::RingModulation:
        {
            sPre.drive = g;
            const double v = s.pre.process (x, sPre);
            s.ringPhase += std::clamp (params.ringHz, 1.0, 0.45 * fs) / osRate;
            s.ringPhase -= std::floor (s.ringPhase);
            const double depth = clamp01 (params.shape);
            y = v * ((1.0 - depth) + depth * std::sin (kTwoPi * s.ringPhase));
            break;
        }
        case DistortionType::SampleRateReduction:
        {
            sPre.drive = g;
            const double v = s.pre.process (x, sPre);
            s.srPhase += std::clamp (params.rateHz, 50.0, fs) / osRate;
            if (s.srPhase >= 1.0)
            {
                s.srPhase -= std::floor (s.srPhase);
                s.srPrevHeld = s.srHeld;
                s.srHeld = v;
            }
            const double smooth = clamp01 (params.shape);
            y = (1.0 - smooth) * s.srHeld + smooth * (s.srPrevHeld + s.srPhase * (s.srHeld - s.srPrevHeld));
            break;
        }
        case DistortionType::FrequencyModulation:
        {
            sPre.drive = g;
            const double v = s.pre.process (x, sPre);
            const int size = (int) s.fmLine.size();
            s.fmWrite = (s.fmWrite + 1) % size;
            s.fmLine[(std::size_t) s.fmWrite] = v;
            const double depth = 0.9 * clamp01 (params.shape);
            const double d = fmBaseDelayS * osRate * (1.0 + depth * std::tanh (2.0 * v));
            y = fractionalRead (s.fmLine, s.fmWrite, std::clamp (d, 1.0, (double) size - 4.0));
            break;
        }
        default:
        {
            sMain.drive = g;
            sMain.bias = b;
            double in = x / thresholdLin;
            if (emphasisDb != 0.0)
                in = s.emphasis.process (in);
            if (mirror)
                in = -in;
            // Quantization is mu-law companded (fine steps near zero, coarse ones at high level);
            // Bit Reduction is the plain uniform bitcrusher.
            if (companding)
                in = compand (in);
            double v = s.main.process (in, sMain);
            if (companding)
                v = expand (v);
            if (densityMix > 0.0)
            {
                sDense.drive = g;
                sDense.bias = b;
                v += densityMix * (s.dense.process (in, sDense) - v);
            }
            if (mirror)
                v = -v;
            if (emphasisDb != 0.0)
                v = s.deEmphasis.process (v);
            y = v * thresholdLin;
            break;
        }
    }
    // Output ceiling: c f(y / c) with a soft knee (compensation 1: unity small-signal gain).
    sCeil.drive = 1.0 / ceilingLin;
    return s.ceiling.process (y, sCeil);
}

bool DistortionModule::twinOversampled() const noexcept
{
    return params.type == DistortionType::MultiStage || (isShaperType() && emphasisDb != 0.0);
}

double DistortionModule::coreLinearSample (int c, double x, int i) noexcept
{
    auto& s = ch[(std::size_t) c];
    const double g1 = s.gain[(std::size_t) i];
    if (params.type == DistortionType::MultiStage)
    {
        double v = x * g1;
        v = s.twinLp1.process (s.twinHp1.process (v)) * g1;
        v = s.twinLp2.process (s.twinHp2.process (v)) * g1;
        return v;
    }
    // Pre/de-emphasis around the curve: the small-signal path is the emphasis pair with the gain.
    return s.twinDeEmphasis.process (s.twinEmphasis.process (x) * g1);
}

void DistortionModule::coreLinear (int c, double* x, int n) noexcept
{
    auto& s = ch[(std::size_t) c];
    switch (params.type)
    {
        case DistortionType::FrequencyModulation:
        {
            const int size = (int) s.twinFmLine.size();
            for (int i = 0; i < n; ++i)
            {
                s.twinFmWrite = (s.twinFmWrite + 1) % size;
                s.twinFmLine[(std::size_t) s.twinFmWrite] = x[i] * s.gain[(std::size_t) i];
                x[i] = fractionalRead (s.twinFmLine, s.twinFmWrite, std::clamp (fmBaseDelayS * fs, 1.0, (double) size - 4.0));
            }
            break;
        }
        default:
            for (int i = 0; i < n; ++i)
                x[i] *= s.gain[(std::size_t) i];
            break;
    }
}

void DistortionModule::coreBlock (int channel, double* buf, int n) noexcept
{
    for (int i = 0, j = 0; i < n; ++i)
        for (int k = 0; k < factor; ++k, ++j)
            buf[j] = DistortionModule::core (channel, buf[j], i);
}

} // namespace zygote::distort::dsp
