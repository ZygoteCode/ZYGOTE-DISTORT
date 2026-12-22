#include "DSP/Modules/ExciterModule.h"

namespace zygote::distort::dsp
{
namespace
{
    double evenGainFor (double e) noexcept { return std::min (1.0, 1.0 + e) * (1.0 + std::max (e, 0.0)); }
    double oddGainFor (double e) noexcept { return std::min (1.0, 1.0 - e) * (1.0 + std::max (-e, 0.0)); }
} // namespace

ExciterModule::ModeBand ExciterModule::bandFor (ExciterMode m) noexcept
{
    // Each mode is a different placement of the generation: the band whose content drives the
    // generator, the focus bell inside it, and a harmonic character (even / odd, order) offset.
    //        lo       hi       focus    evenBias orderBias
    switch (m)
    {
        case ExciterMode::Air:             return { 6000.0, 20000.0, 11000.0,  0.3, -0.2 };
        case ExciterMode::Presence:        return { 1500.0,  6000.0,  3000.0,  0.0,  0.0 };
        case ExciterMode::Body:            return {  120.0,   700.0,   300.0,  0.3, -0.1 };
        case ExciterMode::Detail:          return { 3000.0, 12000.0,  6000.0, -0.2,  0.3 };
        case ExciterMode::VocalClarity:    return { 1000.0,  5000.0,  2500.0,  0.0,  0.0 };
        case ExciterMode::Transient:       return { 2000.0, 12000.0,  5000.0,  0.0,  0.2 };
        case ExciterMode::LowEndHarmonics: return {   20.0,   120.0,    60.0,  0.0,  0.0 };
        case ExciterMode::Mastering:       return { 2000.0, 16000.0,  7000.0,  0.2, -0.2 };
        case ExciterMode::Count:           break;
    }
    return bandFor (ExciterMode::Presence);
}

void ExciterModule::setParameters (const ExciterParams& p) noexcept
{
    params = p;
    const auto band = bandFor (p.mode);
    const double e = std::clamp (p.evenOdd + band.evenBias, -1.0, 1.0);
    sLow = HarmonicShaper::Settings {};
    sLow.type = ShapeType::AsymSoft;
    sLow.params.asym = 0.7;
    sLow.antialias = antialias;
    sLow.adaaOrder = adaaOrder;
    sLow.compensation = 1.0;
    sLow.evenGain = evenGainFor (e);
    sLow.oddGain = oddGainFor (e);
    sHigh = sLow;
    sHigh.type = ShapeType::KneeClip;
    sHigh.params.knee = 0.05 + 0.6 * clamp01 (p.softness);
    sRect = sLow;
    sRect.type = ShapeType::HalfRectifier;
    sOdd = sLow;
    sOdd.type = ShapeType::Tanh;
    for (auto* st : { &sLow, &sHigh, &sRect, &sOdd })
        st->version = HarmonicShaper::nextVersion();
    applyZeroDelay();
    orderMix = clamp01 (p.order + band.orderBias);
    configureFilters();
}

void ExciterModule::configureFilters() noexcept
{
    const double nyq = 0.45 * osRate;
    const auto m = params.mode;
    // The mode's band, shifted (octaves) and widened around its geometric centre.
    const auto b = bandFor (m);
    const double shift = std::pow (2.0, std::clamp (params.focusShift, -2.0, 2.0));
    const double half = std::pow (std::sqrt (b.hi / b.lo), std::clamp (params.width, 0.5, 2.0));
    const double centre = std::sqrt (b.lo * b.hi) * shift;
    const double lo = std::clamp (centre / half, 20.0, nyq / 1.1);
    const double hi = std::clamp (centre * half, lo * 1.1, nyq);
    const double focus = std::clamp (b.focus * shift, lo, hi);
    for (auto& c : ch)
    {
        if (m == ExciterMode::LowEndHarmonics)
        {
            c.bandHp.setup (FilterType::HighPass, 20.0, 0.707, 0.0, osRate);
            c.bandLp.setup (FilterType::LowPass, hi, 0.707, 0.0, osRate);
            c.focus.setup (FilterType::Off, focus, 1.0, 0.0, osRate);
            c.placeA.setup (FilterType::HighPass, hi, 0.707, 0.0, osRate);
            c.placeB.setup (FilterType::LowPass, std::min (4.0 * hi, nyq), 0.707, 0.0, osRate);
        }
        else
        {
            c.bandHp.setup (FilterType::HighPass, lo, 0.707, 0.0, osRate);
            c.bandLp.setup (FilterType::LowPass, hi, 0.707, 0.0, osRate);
            c.focus.setup (FilterType::Bell, focus, 1.0, 6.0, osRate);
            if (m == ExciterMode::Body)
            {
                c.placeA.setup (FilterType::HighPass, lo, 0.707, 0.0, osRate);
                c.placeB.setup (FilterType::LowPass, std::min (3.0 * hi, nyq), 0.707, 0.0, osRate);
            }
            else
            {
                c.placeA.setup (FilterType::HighPass, lo, 0.707, 0.0, osRate);
                c.placeB.setup (FilterType::HighPass, lo, 0.707, 0.0, osRate);
            }
        }
    }
}

void ExciterModule::prepareModule() noexcept
{
    for (auto& c : ch)
    {
        c.sibBand.setup (FilterType::BandPass, std::min (7000.0, 0.45 * fs), 1.5, 0.0, fs);
        c.bodyBand.setup (FilterType::BandPass, 1000.0, 0.7, 0.0, fs);
        c.hiBand.setup (FilterType::HighPass, std::min (3000.0, 0.45 * fs), 0.707, 0.0, fs);
        c.sibEnv.setTimeConstant (0.010, fs);
        c.bodyEnv.setTimeConstant (0.010, fs);
        c.hiFast.setTimeConstant (0.005, fs);
        c.hiSlow.setTimeConstant (0.100, fs);
        c.inEnv.setTimeConstant (0.050, fs);
        c.genEnv.setTimeConstant (0.050, osRate);
    }
    corrA = 1.0 - onePoleCoefficient (0.005, osRate);
    setParameters (params);
}

void ExciterModule::resetModule() noexcept
{
    for (auto& c : ch)
    {
        c.bandHp.reset(); c.bandLp.reset(); c.focus.reset(); c.placeA.reset(); c.placeB.reset();
        c.lowOrder.reset(); c.highOrder.reset(); c.rectifier.reset(); c.odd.reset();
        c.xPrev = c.xPrev2 = 0.0;
        c.sibBand.reset(); c.bodyBand.reset(); c.hiBand.reset();
        c.sibEnv.reset(); c.bodyEnv.reset(); c.hiFast.reset(); c.hiSlow.reset(); c.inEnv.reset(); c.genEnv.reset();
        c.corrSR = c.corrSS = 0.0;
        c.sPrev = c.sPrev2 = 0.0;
    }
    lastAdaptive = 1.0;
    genDbSnapshot = { -120.0, -120.0 };
}

void ExciterModule::beginBlock (const double* const* io, int numChannels, int n, int stride, const ModuleControl& ctl) noexcept
{
    const auto m = params.mode;
    const double sens = clamp01 (params.dynamicSensitivity);
    double ts = clamp01 (params.transientSensitivity);
    if (m == ExciterMode::Transient)
        ts = std::max (ts, 0.7);
    const double selfTargetDb = (m == ExciterMode::Mastering ? -24.0 : -18.0) + 10.0 * clamp01 (params.amount);
    const double sibWeight = m == ExciterMode::VocalClarity ? 0.8 : 0.5;
    double gainSum = 0.0;
    for (int c = 0; c < kMaxChannels; ++c)
    {
        auto& s = ch[(std::size_t) c];
        const double* x = io[std::min (c, numChannels - 1)];
        // Snapshot on 32-sample boundaries only, so the result does not depend on the host block size.
        if (ctl.controlTick)
            genDbSnapshot[(std::size_t) c] = powerToDb (s.genEnv.value());
        const double genDb = genDbSnapshot[(std::size_t) c];
        for (int i = 0; i < n; ++i)
        {
            const double xin = x[i * stride] * inLane[(std::size_t) i];
            const double sb = s.sibBand.process (xin), bb = s.bodyBand.process (xin), hb = s.hiBand.process (xin);
            const double sibOverBodyDb = 10.0 * std::log10 (std::max (s.sibEnv.process (sb * sb), kMinPower)
                                                            / std::max (s.bodyEnv.process (bb * bb), kMinPower));
            const double fluxDb = 10.0 * std::log10 (std::max (s.hiFast.process (hb * hb), kMinPower)
                                                     / std::max (s.hiSlow.process (hb * hb), kMinPower));
            const double inDb = powerToDb (s.inEnv.process (xin * xin));
            const double sib = smoothstep (sibOverBodyDb, -12.0, 0.0);
            const double flux = smoothstep (fluxDb, 3.0, 12.0);
            const double loud = smoothstep (inDb, -18.0, -6.0);
            const double self = smoothstep (genDb - inDb, selfTargetDb, selfTargetDb + 6.0);
            double gain = 1.0 - sens * (sibWeight * sib + (m == ExciterMode::Transient ? 0.0 : 0.3) * flux + 0.2 * loud) - 0.8 * self;
            gain = std::clamp (gain, 0.05, 1.0);
            gainSum += gain; // the meter shows the adaptive part only (the budget is shown apart)
            gain *= (1.0 - ts) + ts * 2.0 * ctl.transient[(std::size_t) c][(std::size_t) i];
            gain *= std::clamp (ctl.excitation, 0.0, 2.0);
            s.gain[(std::size_t) i] = gain;
        }
    }
    lastAdaptive = gainSum / (double) std::max (1, n * kMaxChannels);
}

double ExciterModule::core (int c, double x, int i) noexcept
{
    auto& s = ch[(std::size_t) c];
    const double band = s.focus.process (s.bandLp.process (s.bandHp.process (x)));
    const double g = std::clamp (driveLin[(std::size_t) c][(std::size_t) i] * dbToAmplitude (30.0 * clamp01 (params.saturation)), 1.0e-3, 3000.0);
    double res, sDelayed, xDelayed;
    if (params.mode == ExciterMode::LowEndHarmonics)
    {
        // Published virtual-bass chain shape: half-wave rectifier, then an odd curve (in series).
        sRect.drive = g;
        sOdd.drive = 1.0;
        const double r1 = s.rectifier.process (band, sRect);
        s.odd.process (r1, sOdd);
        res = s.rectifier.lastResidual() + s.odd.lastResidual();
        sDelayed = zeroDelay ? band : s.sPrev2;
        xDelayed = zeroDelay ? x : s.xPrev2;
    }
    else
    {
        sLow.drive = g;
        sHigh.drive = g * dbToAmplitude (12.0 * clamp01 (params.density));
        s.lowOrder.process (band, sLow);
        s.highOrder.process (band, sHigh);
        res = (1.0 - orderMix) * s.lowOrder.lastResidual() + orderMix * s.highOrder.lastResidual();
        sDelayed = zeroDelay ? band : s.sPrev;
        xDelayed = zeroDelay ? x : s.xPrev;
    }
    // Remove the component of the residual that is proportional to the band signal itself (the
    // gain change of the fundamental): what remains are harmonics and intermodulation products.
    s.corrSR += corrA * (res * sDelayed - s.corrSR);
    s.corrSS += corrA * (sDelayed * sDelayed - s.corrSS);
    const double lambda = s.corrSS > 1.0e-18 ? std::clamp (s.corrSR / s.corrSS, -4.0, 4.0) : 0.0;
    double gen = res - lambda * sDelayed;
    gen = s.placeB.process (s.placeA.process (gen));
    gen *= clamp01 (params.amount) * 2.0 * s.gain[(std::size_t) i];
    s.genEnv.process (gen * gen);
    s.sPrev2 = s.sPrev;
    s.sPrev = band;
    s.xPrev2 = s.xPrev;
    s.xPrev = x;
    return xDelayed + gen;
}

void ExciterModule::coreBlock (int channel, double* buf, int n) noexcept
{
    for (int i = 0, j = 0; i < n; ++i)
        for (int k = 0; k < factor; ++k, ++j)
            buf[j] = ExciterModule::core (channel, buf[j], i);
}

} // namespace zygote::distort::dsp
