#include "DSP/Modules/DistortionModule.h"

namespace zygote::distort::dsp
{
namespace
{
    constexpr double kFmMaxDelayS = 0.002;

    double evenGainFor (double e) noexcept { return std::min (1.0, 1.0 + e) * (1.0 + std::max (e, 0.0)); }
    double oddGainFor (double e) noexcept { return std::min (1.0, 1.0 - e) * (1.0 + std::max (-e, 0.0)); }
} // namespace

int DistortionModule::autoStagesAt48k (DistortionType t) noexcept
{
    switch (t)
    {
        case DistortionType::BitReduction:
        case DistortionType::SampleRateReduction:
            return 0; // the aliasing is the effect
        case DistortionType::FftSpectral:
            return 0; // bins are processed directly: nothing to oversample
        case DistortionType::DiodeClipper:
            return 2; // exponential junctions, gently filtered by the RC: 4x 48 kHz
        case DistortionType::OpAmpClipper:
        case DistortionType::TransistorFuzz:
            return 4; // hard junction clipping with gain and no antiderivative: 16x 48 kHz (the
                      // solvers' warm starts make it cheaper than 8x was before them)
        case DistortionType::HardClip:
        case DistortionType::Foldback:
        case DistortionType::Wavefold:
        case DistortionType::Rectifier:
        case DistortionType::FullWave:
        case DistortionType::HalfWave:
        case DistortionType::SineShaper:
        case DistortionType::RingModulation:
        case DistortionType::FrequencyModulation:
        case DistortionType::Feedback:
            return 2;
        default:
            return 1;
    }
}

int DistortionModule::autoStagesFor (DistortionType t, double baseRate) noexcept
{
    // The same oversampled rate at any base rate: one stage less per doubling of fs.
    const int at48 = autoStagesAt48k (t);
    if (at48 == 0)
        return 0;
    const int down = baseRate >= 150000.0 ? 2 : (baseRate >= 75000.0 ? 1 : 0);
    return std::max (0, at48 - down);
}

int DistortionModule::autoStages (double baseRate) const noexcept { return autoStagesFor (params.type, baseRate); }

bool DistortionModule::isShaperType() const noexcept
{
    switch (params.type)
    {
        case DistortionType::Feedback:
        case DistortionType::MultiStage:
        case DistortionType::RingModulation:
        case DistortionType::SampleRateReduction:
        case DistortionType::FrequencyModulation:
        case DistortionType::FftSpectral:
        case DistortionType::DiodeClipper:
        case DistortionType::OpAmpClipper:
        case DistortionType::TransistorFuzz:
            return false;
        default:
            return true;
    }
}

int DistortionModule::coreDelayUsed() const noexcept
{
    if (zeroDelay)
        return spectralActive() ? kSpectralFrame : 0; // shapers and ceiling without delay
    // Every path ends with the ceiling shaper (one sample).
    if (spectralActive())
        return kSpectralFrame + 1;
    if (isCircuitType())
        return 1; // the circuit solves within the sample; the output ceiling adds one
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
        case DistortionType::FftSpectral:         curve = ShapeType::KneeClip; sp.knee = 0.5; break; // fallback while not configured
        case DistortionType::DiodeClipper:
        case DistortionType::OpAmpClipper:
        case DistortionType::TransistorFuzz:      curve = ShapeType::Tanh; break; // the circuit is the curve
        default:                                  curve = ShapeType::Tanh; break;
    }
    const double sym = std::clamp (p.symmetry, -1.0, 1.0);
    sp.asym = std::clamp (a0 - 0.4 * std::abs (sym), 0.1, 1.0);
    mirror = sym < 0.0 && a0 < 1.0;

    sMain.type = curve;
    sMain.params = sp;
    sMain.antialias = antialias && t != DistortionType::BitReduction;
    sMain.adaaOrder = adaaOrder;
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
    sCeil.adaaOrder = adaaOrder;
    ceilingOn = p.ceilingDb < 5.99;
    ceilingLin = ceilingOn ? dbToAmplitude (std::clamp (p.ceilingDb, -24.0, 6.0)) : 1000.0;

    sStage = sMain;
    sStage.type = ShapeType::Tanh;
    sPre = HarmonicShaper::Settings {};
    sPre.type = ShapeType::Tanh;
    sPre.antialias = antialias;
    sPre.adaaOrder = adaaOrder;
    sPre.compensation = compensation;
    for (auto* st : { &sMain, &sDense, &sCeil, &sStage, &sPre })
        st->version = HarmonicShaper::nextVersion();
    applyZeroDelay();

    thresholdLin = dbToAmplitude (std::clamp (p.thresholdDb, -36.0, 12.0));
    companding = t == DistortionType::Quantization;
    muLaw = 1.0 + 254.0 * clamp01 (p.shape);
    muNorm = 1.0 / std::log1p (muLaw);
    // Spectral: frequency-dependent drive (highs driven harder by default; Shape moves the tilt
    // from -6 dB to +18 dB); Tone adds to it.
    emphasisDb = std::clamp (p.toneTilt, -12.0, 12.0) + (t == DistortionType::Spectral ? 6.0 + (clamp01 (p.shape) - 0.5) * 24.0 : 0.0);
    feedbackNorm = std::clamp (p.feedback, -0.95, 0.95);
    if (isCircuitType()
        && (p.type != circuitType || p.shape != circuitShape || p.symmetry != circuitSymmetry || p.bias != circuitBias || osRate != circuitRate))
    {
        circuitType = p.type;
        circuitShape = p.shape;
        circuitSymmetry = p.symmetry;
        circuitBias = p.bias;
        circuitRate = osRate;
        configureCircuits();
    }
    for (auto& c : ch)
    {
        c.emphasis.setup (1000.0, emphasisDb, osRate);
        c.deEmphasis.setup (1000.0, -emphasisDb, osRate);
        c.feedbackLp.setup (FilterType::LowPass, std::clamp (p.feedbackToneHz, 200.0, 0.45 * osRate), 0.707, 0.0, osRate);
        const double lpHz = std::min (2000.0 * std::pow (2.0, 4.0 * clamp01 (p.shape)), 0.45 * osRate);
        c.interLp1.setup (FilterType::LowPass, lpHz, 0.707, 0.0, osRate);
        c.interLp2.setup (FilterType::LowPass, lpHz, 0.707, 0.0, osRate);
        for (auto& l : c.lin)
        {
            l.emphasis.setup (1000.0, emphasisDb, osRate);
            l.deEmphasis.setup (1000.0, -emphasisDb, osRate);
            l.lp1.setup (FilterType::LowPass, lpHz, 0.707, 0.0, osRate);
            l.lp2.setup (FilterType::LowPass, lpHz, 0.707, 0.0, osRate);
        }
    }
}

void DistortionModule::applyZeroDelay() noexcept
{
    for (auto* st : { &sMain, &sDense, &sCeil, &sStage, &sPre })
        st->zeroDelay = zeroDelay;
}

void DistortionModule::configureCircuits() noexcept
{
    // Diode clipper: Shape sets the corner (1.5 .. 15 kHz); Symmetry > 0 doubles the diodes on one
    // side. Op-amp clipper: Shape is the gain pot. Fuzz: Bias moves the transistors' operating points.
    const bool asym = params.symmetry > 0.05;
    const double toneHz = 1500.0 * std::pow (10.0, clamp01 (params.shape));
    for (auto& c : ch)
    {
        c.diode.configure (osRate, toneHz, asym);
        c.opamp.configure (osRate, clamp01 (params.shape), asym);
        c.fuzz.configure (osRate, 0.5 + 0.5 * std::clamp (params.bias, -1.0, 1.0));
        for (auto& l : c.lin)
        {
            l.diode.configure (osRate, toneHz, asym);
            l.opamp.configure (osRate, clamp01 (params.shape), asym);
            l.fuzz.configure (osRate, 0.5 + 0.5 * std::clamp (params.bias, -1.0, 1.0));
        }
    }
}

void DistortionModule::allocateModule()
{
    // Sized for the highest module rate, so that a rate change never allocates.
    const auto size = (std::size_t) std::ceil (kFmMaxDelayS * fs * kMaxFactor) + 8;
    const auto n = (std::size_t) kSpectralFrame;
    spectralFft.prepare (kSpectralFrame);
    window.resize (n);
    for (std::size_t k = 0; k < n; ++k)
        window[k] = 0.5 - 0.5 * std::cos (kTwoPi * (double) k / (double) n); // periodic Hann
    for (auto& c : ch)
    {
        c.fmLine.assign (size, 0.0);
        for (auto& l : c.lin)
            l.fmLine.assign (size, 0.0);
        auto& st = c.stft;
        st.in.assign (n, 0.0);
        st.acc.assign (n, 0.0);
        st.frame.assign (n, 0.0);
        st.spec.assign (n / 2 + 1, Fft::Complex());
        st.scratch.assign (n / 2, Fft::Complex());
        st.mag.assign (n / 2 + 1, 0.0);
        st.mag2.assign (n / 2 + 1, 0.0);
        st.phase.assign (n / 2 + 1, 0.0);
    }
}

void DistortionModule::prepareModule() noexcept
{
    configuredDepth = depthFor (params.type, zeroDelay);
    circuitRate = 0.0; // the circuits are reconfigured for the new rate
    chebAttack = std::exp (-1.0 / (0.0005 * osRate));
    chebRelease = std::exp (-1.0 / (0.150 * osRate));
    for (auto& c : ch)
    {
        c.interHp1.setup (FilterType::HighPass, 40.0, 0.707, 0.0, osRate);
        c.interHp2.setup (FilterType::HighPass, 40.0, 0.707, 0.0, osRate);
        for (auto& l : c.lin)
        {
            l.hp1.setup (FilterType::HighPass, 40.0, 0.707, 0.0, osRate);
            l.hp2.setup (FilterType::HighPass, 40.0, 0.707, 0.0, osRate);
        }
        c.envelope.setTimes (0.005, 0.080, fs);
    }
    setParameters (params);
}

void DistortionModule::resetModule() noexcept
{
    for (auto& c : ch)
    {
        c.main.reset(); c.dense.reset(); c.ceiling.reset(); c.stage2.reset(); c.stage3.reset(); c.pre.reset();
        c.emphasis.reset(); c.deEmphasis.reset();
        c.interHp1.reset(); c.interLp1.reset(); c.interHp2.reset(); c.interLp2.reset();
        c.feedbackLp.reset();
        c.feedbackState = 0.0;
        std::fill (c.fmLine.begin(), c.fmLine.end(), 0.0);
        c.fmWrite = 0;
        for (auto& l : c.lin)
        {
            l.emphasis.reset(); l.deEmphasis.reset();
            l.hp1.reset(); l.lp1.reset(); l.hp2.reset(); l.lp2.reset();
            std::fill (l.fmLine.begin(), l.fmLine.end(), 0.0);
            l.fmWrite = 0;
        }
        c.ringPhase = c.srPhase = c.srHeld = c.srPrevHeld = 0.0;
        c.envelope.reset();
        c.ctrlEnv = 0.0;
        c.chebEnv = 0.0;
        c.diode.reset();
        c.opamp.reset();
        c.fuzz.reset();
        for (auto& l : c.lin)
        {
            l.diode.reset();
            l.opamp.reset();
            l.fuzz.reset();
        }
        auto& st = c.stft;
        std::fill (st.in.begin(), st.in.end(), 0.0);
        std::fill (st.acc.begin(), st.acc.end(), 0.0);
        st.write = st.hopCount = 0;
        st.noise = 0x2545F491u;
    }
}

double DistortionModule::spectralSample (Channel& s, double x, double g) noexcept
{
    auto& st = s.stft;
    const int n = kSpectralFrame;
    st.in[(std::size_t) st.write] = x;
    const double y = st.acc[(std::size_t) st.write];
    st.acc[(std::size_t) st.write] = 0.0;
    st.write = (st.write + 1 == n) ? 0 : st.write + 1;
    if (++st.hopCount == n / 4)
    {
        st.hopCount = 0;
        processSpectralFrame (st, g);
    }
    return y;
}

void DistortionModule::processSpectralFrame (Stft& st, double g) noexcept
{
    // Frame of the last n inputs (oldest first), Hann-windowed. The frame covering inputs
    // [t-n+1, t] overlap-adds into the outputs of [t+1, t+n]: every sample comes out n late.
    const int n = kSpectralFrame, bins = n / 2 + 1;
    for (int k = 0; k < n; ++k)
        st.frame[(std::size_t) k] = st.in[(std::size_t) ((st.write + k) % n)] * window[(std::size_t) k];
    spectralFft.forwardReal (st.frame.data(), st.spec.data(), st.scratch.data());
    double energy = 0.0, peak = 0.0;
    for (int k = 0; k < bins; ++k)
    {
        const double m = std::abs (st.spec[(std::size_t) k]);
        st.mag[(std::size_t) k] = m;
        st.phase[(std::size_t) k] = std::arg (st.spec[(std::size_t) k]);
        energy += m * m;
        peak = std::max (peak, m);
    }
    if (peak > 1.0e-12)
    {
        // 1. Spectral clipping: no bin above peak / drive (0 dB drive: nothing changes).
        const double threshold = peak / std::max (1.0, g);
        for (int k = 0; k < bins; ++k)
            st.mag[(std::size_t) k] = std::min (st.mag[(std::size_t) k], threshold);
        // 2. Magnitude crush (Density): magnitudes quantised in dB steps.
        const double stepDb = 12.0 * clamp01 (params.density);
        if (stepDb > 0.05)
            for (int k = 0; k < bins; ++k)
            {
                const double m = st.mag[(std::size_t) k];
                if (m > 1.0e-12)
                    st.mag[(std::size_t) k] = dbToAmplitude (stepDb * std::round (amplitudeToDb (m) / stepDb));
            }
        // 3. Smear (Shape): moving average over +-r bins.
        const int r = (int) std::lround (12.0 * clamp01 (params.shape));
        if (r > 0)
        {
            double run = 0.0;
            int lo = 0, hi = -1;
            for (int k = 0; k < bins; ++k)
            {
                while (hi < std::min (bins - 1, k + r))
                    run += st.mag[(std::size_t) ++hi];
                while (lo < k - r)
                    run -= st.mag[(std::size_t) lo++];
                st.mag2[(std::size_t) k] = run / (double) (hi - lo + 1);
            }
            std::swap (st.mag, st.mag2);
        }
        // 4. Bin shift (Bias): the whole spectrum moved by up to +-24 bins (inharmonic).
        const int shift = (int) std::lround (24.0 * std::clamp (params.bias, -1.0, 1.0));
        if (shift != 0)
        {
            for (int k = 0; k < bins; ++k)
            {
                const int src = k - shift;
                st.mag2[(std::size_t) k] = (src >= 1 && src < bins - 1) ? st.mag[(std::size_t) src] : 0.0;
            }
            std::swap (st.mag, st.mag2);
            for (int k = 0; k < bins; ++k)
            {
                const int src = std::clamp (k - shift, 0, bins - 1);
                st.mag2[(std::size_t) k] = st.phase[(std::size_t) src];
            }
            std::swap (st.phase, st.mag2);
        }
        // 5. Phase scramble (Symmetry amount), deterministic noise.
        const double scramble = std::abs (std::clamp (params.symmetry, -1.0, 1.0)) * kPi;
        // Energy kept: the effect reshapes the spectrum, it does not change the frame level.
        double outEnergy = 0.0;
        for (int k = 0; k < bins; ++k)
            outEnergy += st.mag[(std::size_t) k] * st.mag[(std::size_t) k];
        const double norm = outEnergy > 1.0e-24 ? std::sqrt (energy / outEnergy) : 0.0;
        for (int k = 0; k < bins; ++k)
        {
            double ph = st.phase[(std::size_t) k];
            if (scramble > 0.0 && k > 0 && k < bins - 1)
            {
                st.noise ^= st.noise << 13;
                st.noise ^= st.noise >> 17;
                st.noise ^= st.noise << 5;
                ph += scramble * (((double) st.noise / 4294967296.0) * 2.0 - 1.0);
            }
            const double m = st.mag[(std::size_t) k] * norm;
            st.spec[(std::size_t) k] = (k == 0 || k == bins - 1) ? Fft::Complex (st.spec[(std::size_t) k].real() >= 0.0 ? m : -m, 0.0)
                                                                 : std::polar (m, ph);
        }
    }
    spectralFft.inverseReal (st.spec.data(), st.frame.data(), st.scratch.data());
    // Hann analysis x Hann synthesis at 75 % overlap sums to 1.5.
    constexpr double kOla = 1.0 / 1.5;
    for (int k = 0; k < n; ++k)
        st.acc[(std::size_t) ((st.write + k) % n)] += st.frame[(std::size_t) k] * window[(std::size_t) k] * kOla;
}

void DistortionModule::beginBlock (const double* const* io, int numChannels, int n, int stride, const ModuleControl& ctl) noexcept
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
            s.envelope.process (std::abs (x[i * stride] * inLane[(std::size_t) i]));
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
                case DistortionType::DiodeClipper:
                case DistortionType::OpAmpClipper:
                case DistortionType::TransistorFuzz:
                    gain = std::pow (g, 1.0 - compensation); // circuit models are normalised to unity
                    break;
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

void DistortionModule::pre (int, double*, int, int) noexcept {}
void DistortionModule::post (int, double*, int, int) noexcept {}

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
        case DistortionType::DiodeClipper:
        case DistortionType::OpAmpClipper:
        case DistortionType::TransistorFuzz:
        {
            // Circuit models: the drive is the input level; g^(-k) is the drive compensation.
            const double in = x / thresholdLin;
            const double comp = s.gain[(std::size_t) i] / g;
            const double v = params.type == DistortionType::DiodeClipper   ? s.diode.process (g * in)
                             : params.type == DistortionType::OpAmpClipper ? s.opamp.process (g * in)
                                                                           : s.fuzz.process (g * in);
            y = v * comp * thresholdLin;
            break;
        }
        case DistortionType::FftSpectral:
            if (spectralActive())
            {
                y = spectralSample (s, x, g);
                break;
            }
            [[fallthrough]]; // configured for another algorithm (outgoing graph of a crossfade)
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
            double v;
            if (params.type == DistortionType::Chebyshev && params.chebyshevLevelLock)
            {
                // Level lock: the driven signal is normalised by its peak envelope, so the
                // Chebyshev polynomials always see a near full-scale signal and the harmonic
                // amounts no longer follow the input level; the envelope restores the level.
                const double d = g * in;
                const double a = std::abs (d);
                s.chebEnv = a + (a > s.chebEnv ? chebAttack : chebRelease) * (s.chebEnv - a);
                const double e = std::max (s.chebEnv, 0.01) / 0.98;
                HarmonicShaper::Settings st = sMain;
                st.drive = 1.0;
                st.bias = std::clamp (b / e, -1.5, 1.5);
                st.compensation = 0.0;
                v = s.main.process (d / e, st) * e * std::pow (g, -compensation); // small signal: f'(b) g^(1-k) in, as unlocked
            }
            else
            {
                v = s.main.process (in, sMain);
            }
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

double DistortionModule::coreLinearSample (int c, double x, int i, int path) noexcept
{
    auto& s = ch[(std::size_t) c];
    auto& l = s.lin[(std::size_t) path];
    const double g1 = s.gain[(std::size_t) i];
    switch (params.type)
    {
        case DistortionType::MultiStage:
        {
            double v = x * g1;
            v = l.lp1.process (l.hp1.process (v)) * g1;
            v = l.lp2.process (l.hp2.process (v)) * g1;
            return v;
        }
        case DistortionType::FrequencyModulation:
        {
            // The modulated delay at rest: the base delay with the drive's small-signal gain.
            const int size = (int) l.fmLine.size();
            l.fmWrite = (l.fmWrite + 1) % size;
            l.fmLine[(std::size_t) l.fmWrite] = x * g1;
            return fractionalRead (l.fmLine, l.fmWrite, std::clamp (fmBaseDelayS * osRate, 1.0, (double) size - 4.0));
        }
        case DistortionType::Feedback:
        case DistortionType::RingModulation:
        case DistortionType::SampleRateReduction:
            return x * g1;
        case DistortionType::DiodeClipper:
        case DistortionType::OpAmpClipper:
        case DistortionType::TransistorFuzz:
        {
            const double g = s.g[(std::size_t) i];
            const double v = params.type == DistortionType::DiodeClipper   ? l.diode.processLinear (g * x)
                             : params.type == DistortionType::OpAmpClipper ? l.opamp.processLinear (g * x)
                                                                           : l.fuzz.processLinear (g * x);
            return v * g1 / g;
        }
        case DistortionType::FftSpectral:
            if (spectralActive())
                return x; // the effect reshapes spectra; its linear part is the delayed input
            [[fallthrough]];
        default:
            // Pre/de-emphasis around the curve: the small-signal path is the emphasis pair with the gain.
            if (emphasisDb == 0.0)
                return x * g1;
            return l.deEmphasis.process (l.emphasis.process (x) * g1);
    }
}

void DistortionModule::coreBlock (int channel, double* buf, int n) noexcept
{
    for (int i = 0, j = 0; i < n; ++i)
        for (int k = 0; k < factor; ++k, ++j)
            buf[j] = DistortionModule::core (channel, buf[j], i);
}

} // namespace zygote::distort::dsp
