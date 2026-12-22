#include "DSP/ZHIA/Perception.h"

#include "DSP/Core/MathUtils.h"
#include "DSP/ZHIA/SourceModel.h"

namespace zygote::distort::dsp
{
namespace
{
    /** Terhardt's absolute threshold of hearing (dB SPL). */
    double thresholdInQuiet (double hz) noexcept
    {
        const double k = std::max (hz, 20.0) / 1000.0;
        return 3.64 * std::pow (k, -0.8) - 6.5 * std::exp (-0.6 * (k - 3.3) * (k - 3.3)) + 1.0e-3 * std::pow (k, 4.0);
    }
    /** Schroeder's spreading function (dB) for dz = z(maskee) - z(masker) in Bark. */
    double spreadingDb (double dz) noexcept
    {
        const double t = dz + 0.474;
        return 15.81 + 7.5 * t - 17.5 * std::sqrt (1.0 + t * t);
    }
    constexpr double kFullScaleSpl = 100.0; // a full-scale sine (A = 1, mean square 0.5)
    constexpr double kLog10 = 2.302585092994046;
} // namespace

//==================================================================================================
void MaskingModel::prepare (double sampleRate)
{
    fs = sampleRate;
    n = fs <= 50000.0 ? 1024 : (fs <= 100000.0 ? 2048 : 4096);
    hop = n / 2;
    mask = n - 1;
    fft.prepare (n);
    window.assign ((std::size_t) n, 0.0);
    double w2 = 0.0;
    for (int i = 0; i < n; ++i)
    {
        window[(std::size_t) i] = 0.5 - 0.5 * std::cos (kTwoPi * (double) i / (double) n);
        w2 += window[(std::size_t) i] * window[(std::size_t) i];
    }
    norm = 2.0 / ((double) n * w2);
    frame.assign ((std::size_t) n, 0.0);
    spectrum.assign ((std::size_t) n / 2 + 1, {});
    scratch.assign ((std::size_t) n / 2, {});
    for (auto& s : ring)
        for (auto& c : s)
            c.assign ((std::size_t) n, 0.0);
    for (auto& p : power)
        p.assign ((std::size_t) n / 2 + 1, 0.0);

    const double binHz = fs / (double) n;
    for (int b = 0; b < kBands; ++b)
    {
        const auto bb = (std::size_t) b;
        const double lo = BarkBands::kEdgesHz[bb], hi = std::min (BarkBands::kEdgesHz[bb + 1], 0.5 * fs);
        firstBin[bb] = (int) std::ceil (lo / binHz);
        lastBin[bb] = std::min (n / 2, (int) std::ceil (hi / binHz) - 1);
        bark[bb] = BarkBands::bark (BarkBands::centreHz (b));
        regionOf[bb] = BarkBands::region (b);
        // Absolute threshold: its lowest value inside the band.
        double ath = 200.0;
        for (int k = firstBin[bb]; k <= lastBin[bb]; ++k)
            ath = std::min (ath, thresholdInQuiet (std::max (20.0, (double) k * binHz)));
        athPower[bb] = 0.5 * dbToPower (std::min (ath, 120.0) - kFullScaleSpl);
    }
    for (int b = 0; b < kBands; ++b)
    {
        // Tonality from the bands around (at least five bins).
        const auto bb = (std::size_t) b;
        int lo = firstBin[(std::size_t) std::max (0, b - 1)], hi = lastBin[(std::size_t) std::min (kBands - 1, b + 1)];
        while (hi - lo + 1 < 5 && (lo > 0 || hi < n / 2))
        {
            lo = std::max (0, lo - 1);
            hi = std::min (n / 2, hi + 1);
        }
        tonalFirst[bb] = lo;
        tonalLast[bb] = hi;
        double sum = 0.0;
        for (int j = 0; j < kBands; ++j)
        {
            const double v = dbToPower (spreadingDb (bark[bb] - bark[(std::size_t) j]));
            spread[bb][(std::size_t) j] = v;
            sum += v;
        }
        renorm[bb] = sum;
    }
    const double frameSeconds = (double) hop / fs;
    decay = dbToPower (-25.0 * frameSeconds / 0.100);
    aSmooth = std::exp (-frameSeconds / 0.200);
    weights.fill (1.0);
    reset();
}

void MaskingModel::reset() noexcept
{
    for (auto& s : ring)
        for (auto& c : s)
            std::fill (c.begin(), c.end(), 0.0);
    pos = sinceFrame = 0;
    channels = 1;
    frames = 0;
    previous.fill (0.0);
    sRef = sAudW = sGen = sAud = 0.0;
    sRegAud.fill (0.0);
    sRegRef.fill (0.0);
    thresholdDb.fill (-120.0);
    referenceDb.fill (-120.0);
    generatedDb.fill (-120.0);
}

void MaskingModel::analyse() noexcept
{
    ++frames;
    const int half = n / 2;
    for (int s = 0; s < kStreams; ++s)
    {
        auto& P = power[(std::size_t) s];
        std::fill (P.begin(), P.end(), 0.0);
        for (int c = 0; c < channels; ++c)
        {
            const auto& r = ring[(std::size_t) s][(std::size_t) c];
            for (int i = 0; i < n; ++i)
                frame[(std::size_t) i] = r[(std::size_t) ((pos + i) & mask)] * window[(std::size_t) i];
            fft.forwardReal (frame.data(), spectrum.data(), scratch.data());
            for (int k = 0; k <= half; ++k)
                P[(std::size_t) k] += std::norm (spectrum[(std::size_t) k]);
        }
    }
    std::array<std::array<double, kBands>, kStreams> e {};
    for (int s = 0; s < kStreams; ++s)
        for (int b = 0; b < kBands; ++b)
        {
            double sum = 0.0;
            for (int k = firstBin[(std::size_t) b]; k <= lastBin[(std::size_t) b]; ++k)
                sum += power[(std::size_t) s][(std::size_t) k];
            e[(std::size_t) s][(std::size_t) b] = norm * sum;
        }

    const auto& Pr = power[kReference];
    const auto& er = e[kReference];
    double ref = 0.0, audW = 0.0, gen = 0.0, aud = 0.0;
    std::array<double, kRegions> regAud {}, regRef {};
    for (int b = 0; b < kBands; ++b)
    {
        const auto bb = (std::size_t) b;
        // Tonality of the masker: spectral flatness of the reference around the band.
        double offsetDb = 5.5;
        {
            const int lo = tonalFirst[bb], hi = tonalLast[bb];
            double logSum = 0.0, sum = 0.0;
            for (int k = lo; k <= hi; ++k)
            {
                const double v = Pr[(std::size_t) k] + 1.0e-30;
                logSum += std::log (v);
                sum += v;
            }
            const double count = (double) (hi - lo + 1);
            const double sfmDb = (10.0 / kLog10) * (logSum / count - std::log (sum / count));
            const double alpha = std::clamp (sfmDb / -60.0, 0.0, 1.0);
            offsetDb = alpha * (14.5 + (double) b) + (1.0 - alpha) * 5.5;
        }
        double spreadSum = 0.0;
        for (int j = 0; j < kBands; ++j)
            spreadSum += spread[bb][(std::size_t) j] * er[(std::size_t) j];
        double thr = spreadSum * dbToPower (-offsetDb) / renorm[bb];
        thr = std::max (thr, athPower[bb]);
        thr = std::max (thr, previous[bb] * decay);
        previous[bb] = thr;

        const double g = e[kGenerated][bb], audible = std::max (0.0, g - thr);
        ref += er[bb];
        gen += g;
        aud += audible;
        audW += weights[bb] * audible;
        const auto rg = (std::size_t) regionOf[bb];
        regAud[rg] += std::max (0.0, e[kGeneratedPre][bb] - thr);
        regRef[rg] += er[bb];
        thresholdDb[bb] = powerToDb (thr);
        referenceDb[bb] = powerToDb (er[bb]);
        generatedDb[bb] = powerToDb (g);
    }
    const double a = aSmooth;
    sRef = ref + a * (sRef - ref);
    sAudW = audW + a * (sAudW - audW);
    sGen = gen + a * (sGen - gen);
    sAud = aud + a * (sAud - aud);
    for (int r = 0; r < kRegions; ++r)
    {
        const auto rr = (std::size_t) r;
        sRegAud[rr] = regAud[rr] + a * (sRegAud[rr] - regAud[rr]);
        sRegRef[rr] = regRef[rr] + a * (sRegRef[rr] - regRef[rr]);
    }
}

//==================================================================================================
void SourceClassifier::prepare (double sampleRate)
{
    // Above 64 kHz the input is low-passed and decimated to about 48 kHz: the features are then
    // those the model was trained on, at a quarter (or half) of the cost.
    decimation = std::max (1, (int) std::lround (sampleRate / 48000.0));
    {
        const double w = std::tan (kPi * 20000.0 / sampleRate);
        const double q[2] = { 0.5411961001461970, 1.3065629648763766 }; // fourth-order Butterworth
        for (int k = 0; k < 2; ++k)
        {
            auto& st = aa[(std::size_t) k];
            const double norm = 1.0 / (1.0 + w / q[k] + w * w);
            st.b0 = w * w * norm;
            st.b1 = 2.0 * st.b0;
            st.b2 = st.b0;
            st.a1 = 2.0 * (w * w - 1.0) * norm;
            st.a2 = (1.0 - w / q[k] + w * w) * norm;
        }
    }
    fs = sampleRate / (double) decimation;
    n = 2048;
    nfft = 2 * n;
    hop = n / 2;
    mask = n - 1;
    fft.prepare (nfft);
    ring.assign ((std::size_t) n, 0.0);
    window.assign ((std::size_t) n, 0.0);
    frame.assign ((std::size_t) nfft, 0.0);
    power.assign ((std::size_t) nfft / 2 + 1, 0.0);
    acf.assign ((std::size_t) nfft, 0.0);
    windowAcf.assign ((std::size_t) nfft, 0.0);
    spectrum.assign ((std::size_t) nfft / 2 + 1, {});
    scratch.assign ((std::size_t) nfft / 2, {});
    double w2 = 0.0;
    for (int i = 0; i < n; ++i)
    {
        window[(std::size_t) i] = 0.5 - 0.5 * std::cos (kTwoPi * (double) i / (double) n);
        w2 += window[(std::size_t) i] * window[(std::size_t) i];
    }
    norm = 2.0 / ((double) nfft * w2);
    // Autocorrelation of the window (it biases the frame's autocorrelation towards short lags).
    for (int i = 0; i < nfft; ++i)
        frame[(std::size_t) i] = i < n ? window[(std::size_t) i] : 0.0;
    fft.forwardReal (frame.data(), spectrum.data(), scratch.data());
    for (auto& v : spectrum)
        v = { std::norm (v), 0.0 };
    fft.inverseReal (spectrum.data(), windowAcf.data(), scratch.data());

    const double binHz = fs / (double) nfft;
    binLo = std::max (1, (int) std::ceil (20.0 / binHz));
    binHi = std::min (nfft / 2, (int) std::floor (16000.0 / binHz));
    flatLo = (int) std::ceil (100.0 / binHz);
    flatHi = std::min (nfft / 2, (int) std::floor (8000.0 / binHz));
    lowBin = (int) std::ceil (200.0 / binHz);
    highBin = (int) std::ceil (4000.0 / binHz);
    for (int i = 0; i <= kFluxBands; ++i)
    {
        const double hz = 40.0 * std::pow (400.0, (double) i / (double) kFluxBands); // 40 Hz .. 16 kHz
        int k = (int) std::ceil (hz / binHz);
        if (i > 0)
            k = std::max (k, fluxEdge[(std::size_t) i - 1] + 1);
        fluxEdge[(std::size_t) i] = std::min (k, nfft / 2 + 1);
    }
    band.assign ((std::size_t) kFluxBands, 0.0);
    prevBand.assign ((std::size_t) kFluxBands, 0.0);
    tauMin = (int) std::ceil (fs / 1000.0);
    tauMax = std::min ((int) std::floor (fs / 60.0), n / 2);
    aAvg = std::exp (-((double) hop / fs) / 3.0);
    {
        // RBJ band-pass (0 dB peak) at 4 Hz, Q 0.7, at the frame rate.
        const double fr = fs / (double) hop, w0 = kTwoPi * 4.0 / fr, alpha = std::sin (w0) / (2.0 * 0.7), a0 = 1.0 + alpha;
        modB0 = alpha / a0;
        modA1 = -2.0 * std::cos (w0) / a0;
        modA2 = (1.0 - alpha) / a0;
    }
    reset();
}

void SourceClassifier::reset() noexcept
{
    for (auto& st : aa)
        st.z1 = st.z2 = 0.0;
    decCount = 0;
    std::fill (ring.begin(), ring.end(), 0.0);
    std::fill (prevBand.begin(), prevBand.end(), 0.0);
    pos = sinceFrame = 0;
    prevActive = false;
    wAll = wFlux = wVoiced = 0.0;
    mLevel = mLevel2 = mCent = mCent2 = mRoll = mLow = mHigh = mFlat = 0.0;
    mFlux = mOnset = mPitch = mVoiced = mF0 = mMod = 0.0;
    mOct.fill (0.0);
    modX1 = modX2 = modY1 = modY2 = 0.0;
    feat.fill (0.0);
    prob.fill (1.0 / (double) kClasses);
    current = -1;
}

const char* SourceClassifier::name (int source) noexcept
{
    switch (source)
    {
        case Vocal:      return "Vocal";
        case Drums:      return "Drums";
        case Bass:       return "Bass";
        case Instrument: return "Instrument";
        case Mix:        return "Mix";
        default:         return "-";
    }
}

void SourceClassifier::classify (const std::array<double, kFeatures>& f, std::array<double, kClasses>& p) noexcept
{
    namespace sm = source_model;
    static_assert (sm::kFeatures == kFeatures && sm::kClasses == kClasses);
    std::array<double, kFeatures> z {};
    for (int i = 0; i < kFeatures; ++i)
    {
        const auto ii = (std::size_t) i;
        z[ii] = std::clamp ((f[ii] - sm::kMean[ii]) / sm::kScale[ii], -6.0, 6.0);
    }
    double top = -1.0e300;
    std::array<double, kClasses> logit {};
    for (int c = 0; c < kClasses; ++c)
    {
        const auto cc = (std::size_t) c;
        double v = sm::kBias[cc];
        for (int i = 0; i < kFeatures; ++i)
            v += sm::kWeights[cc][(std::size_t) i] * z[(std::size_t) i];
        logit[cc] = v;
        top = std::max (top, v);
    }
    double sum = 0.0;
    for (int c = 0; c < kClasses; ++c)
    {
        p[(std::size_t) c] = std::exp (logit[(std::size_t) c] - top);
        sum += p[(std::size_t) c];
    }
    for (auto& v : p)
        v /= sum;
}

void SourceClassifier::analyse() noexcept
{
    for (int i = 0; i < n; ++i)
        frame[(std::size_t) i] = ring[(std::size_t) ((pos + i) & mask)] * window[(std::size_t) i];
    std::fill (frame.begin() + n, frame.end(), 0.0);
    fft.forwardReal (frame.data(), spectrum.data(), scratch.data());
    double total = 0.0;
    for (int k = 0; k <= nfft / 2; ++k)
    {
        power[(std::size_t) k] = std::norm (spectrum[(std::size_t) k]);
        total += power[(std::size_t) k];
    }
    const double level = total * norm; // mean square
    if (! (level > 1.0e-6))            // below -60 dBFS: no evidence, the averages hold
    {
        prevActive = false;
        return;
    }
    const double binHz = fs / (double) nfft;
    const double levelDb = 10.0 * std::log10 (level);

    double sum = 0.0, wsum = 0.0, low = 0.0, high = 0.0;
    for (int k = binLo; k <= binHi; ++k)
    {
        const double v = power[(std::size_t) k];
        sum += v;
        wsum += v * (double) k;
        if (k < lowBin)
            low += v;
        if (k >= highBin)
            high += v;
    }
    sum = std::max (sum, 1.0e-300);
    const double centroid = std::max (20.0, wsum / sum * binHz);
    double acc = 0.0;
    int kr = binHi;
    for (int k = binLo; k <= binHi; ++k)
    {
        acc += power[(std::size_t) k];
        if (acc >= 0.85 * sum)
        {
            kr = k;
            break;
        }
    }
    const double rolloff = std::max (20.0, (double) kr * binHz);
    const double lowDb = 10.0 * std::log10 ((low + 1.0e-6 * sum) / sum);
    const double highDb = 10.0 * std::log10 ((high + 1.0e-6 * sum) / sum);
    double flatDb = 0.0;
    {
        const double eps = 1.0e-12 * sum / (double) (binHi - binLo + 1) + 1.0e-300;
        double ls = 0.0, as = 0.0;
        for (int k = flatLo; k <= flatHi; ++k)
        {
            const double v = power[(std::size_t) k] + eps;
            ls += std::log (v);
            as += v;
        }
        const double count = (double) (flatHi - flatLo + 1);
        flatDb = (10.0 / kLog10) * (ls / count - std::log (as / count));
    }
    // Band flux (log-spaced bands: steadier than per-bin flux on noise).
    double flux = 0.0;
    const bool haveFlux = prevActive;
    {
        const double eps = 1.0e-9 * sum / (double) kFluxBands + 1.0e-300;
        for (int i = 0; i < kFluxBands; ++i)
        {
            double v = 0.0;
            for (int k = fluxEdge[(std::size_t) i]; k < fluxEdge[(std::size_t) i + 1]; ++k)
                v += power[(std::size_t) k];
            band[(std::size_t) i] = v + eps;
            if (haveFlux)
                flux += std::max (0.0, 10.0 * std::log10 (band[(std::size_t) i] / prevBand[(std::size_t) i]));
        }
        flux /= (double) kFluxBands;
    }
    std::array<double, kOctaves> octDb {};
    {
        double all = 0.0;
        for (int i = 0; i < kFluxBands; ++i)
            all += band[(std::size_t) i];
        for (int g = 0; g < kOctaves; ++g)
        {
            double v = 0.0;
            for (int i = 5 * g; i < 5 * g + 5; ++i)
                v += band[(std::size_t) i];
            octDb[(std::size_t) g] = 10.0 * std::log10 (std::max (v / all, 1.0e-12));
        }
        std::swap (band, prevBand);
    }
    // Syllabic modulation of the level (only active frames feed the filter).
    const double modY = modB0 * (levelDb - modX2) - modA1 * modY1 - modA2 * modY2;
    modX2 = modX1;
    modX1 = levelDb;
    modY2 = modY1;
    modY1 = modY;
    prevActive = true;

    // Normalised autocorrelation (linear: the frame is zero-padded to 2N).
    for (int k = 0; k <= nfft / 2; ++k)
        spectrum[(std::size_t) k] = { power[(std::size_t) k], 0.0 };
    fft.inverseReal (spectrum.data(), acf.data(), scratch.data());
    double best = 0.0;
    const double r0 = std::max (acf[0], 1.0e-300), w0 = windowAcf[0];
    auto normalised = [&] (int tau) {
        const double rw = windowAcf[(std::size_t) tau] / w0;
        return rw > 0.05 ? std::clamp ((acf[(std::size_t) tau] / r0) / rw, -1.0, 1.0) : 0.0;
    };
    for (int tau = tauMin; tau <= tauMax; ++tau)
        best = std::max (best, normalised (tau));
    double f0 = 200.0;
    if (best > 0.0)
        for (int tau = tauMin + 1; tau < tauMax; ++tau)
        {
            const double v = normalised (tau);
            if (v >= 0.9 * best && v >= normalised (tau - 1) && v >= normalised (tau + 1))
            {
                const double vm = normalised (tau - 1), vp = normalised (tau + 1), den = vm - 2.0 * v + vp;
                const double shift = std::abs (den) > 1.0e-12 ? std::clamp (0.5 * (vm - vp) / den, -0.5, 0.5) : 0.0;
                f0 = fs / ((double) tau + shift);
                break;
            }
        }
    const double pitch = std::clamp (best, 0.0, 1.0);

    // Bias-corrected exponential averages over the active frames.
    const double a = aAvg, b = 1.0 - a;
    wAll = a * wAll + b;
    const double lc = std::log2 (centroid);
    mLevel = a * mLevel + b * levelDb;
    mLevel2 = a * mLevel2 + b * levelDb * levelDb;
    mCent = a * mCent + b * lc;
    mCent2 = a * mCent2 + b * lc * lc;
    mRoll = a * mRoll + b * std::log2 (rolloff);
    mLow = a * mLow + b * lowDb;
    mHigh = a * mHigh + b * highDb;
    mFlat = a * mFlat + b * flatDb;
    mPitch = a * mPitch + b * pitch;
    mVoiced = a * mVoiced + b * (pitch > 0.6 ? 1.0 : 0.0);
    wVoiced = a * wVoiced + b * pitch;
    mF0 = a * mF0 + b * pitch * std::log2 (f0);
    mMod = a * mMod + b * modY * modY;
    for (int g = 0; g < kOctaves; ++g)
        mOct[(std::size_t) g] = a * mOct[(std::size_t) g] + b * octDb[(std::size_t) g];
    if (haveFlux)
    {
        wFlux = a * wFlux + b;
        mFlux = a * mFlux + b * flux;
        mOnset = a * mOnset + b * (flux > source_model::kOnsetDb ? 1.0 : 0.0);
    }

    const double meanLevel = mLevel / wAll, meanCent = mCent / wAll;
    feat[0] = std::sqrt (std::max (0.0, mLevel2 / wAll - meanLevel * meanLevel));
    feat[1] = meanCent;
    feat[2] = std::sqrt (std::max (0.0, mCent2 / wAll - meanCent * meanCent));
    feat[3] = mRoll / wAll;
    feat[4] = mLow / wAll;
    feat[5] = mHigh / wAll;
    feat[6] = mFlat / wAll;
    feat[7] = wFlux > 1.0e-9 ? mFlux / wFlux : 0.0;
    feat[8] = wFlux > 1.0e-9 ? mOnset / wFlux : 0.0;
    feat[9] = mPitch / wAll;
    feat[10] = mVoiced / wAll;
    feat[11] = wVoiced > 1.0e-9 ? mF0 / wVoiced : std::log2 (200.0);
    feat[12] = std::sqrt (mMod / wAll);
    for (int g = 0; g < kOctaves; ++g)
        feat[(std::size_t) (13 + g)] = mOct[(std::size_t) g] / wAll;

    classify (feat, prob);
    if (wAll > 0.4)
    {
        int top = 0;
        for (int c = 1; c < kClasses; ++c)
            if (prob[(std::size_t) c] > prob[(std::size_t) top])
                top = c;
        if (current < 0)
            current = top;
        else if (top != current && prob[(std::size_t) top] > prob[(std::size_t) current] + 0.15)
            current = top;
    }
}

} // namespace zygote::distort::dsp
