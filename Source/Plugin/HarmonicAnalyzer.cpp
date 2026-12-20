#include "Plugin/HarmonicAnalyzer.h"

#include <juce_dsp/juce_dsp.h>

#include <cmath>
#include <vector>

namespace zygote::distort
{
namespace
{
    constexpr int kFftOrder = 14;
    constexpr int kN = 1 << kFftOrder;

    /** Magnitude spectrum (amplitude per bin, coherent sampling, rectangular window). */
    std::vector<double> amplitudeSpectrum (const std::vector<float>& x)
    {
        juce::dsp::FFT fft (kFftOrder);
        std::vector<float> data ((std::size_t) (2 * kN), 0.0f);
        std::copy (x.begin(), x.begin() + kN, data.begin());
        fft.performFrequencyOnlyForwardTransform (data.data(), true);
        std::vector<double> amp ((std::size_t) (kN / 2 + 1));
        for (int b = 0; b <= kN / 2; ++b)
            amp[(std::size_t) b] = (double) data[(std::size_t) b] * (b == 0 ? 1.0 : 2.0) / (double) kN;
        return amp;
    }

    double db (double a) { return 20.0 * std::log10 (std::max (a, 1.0e-9)); }

    /** Odd bin near the wanted frequency, so harmonics and aliases fall on distinct bins. */
    int binNear (double hz, double fs)
    {
        int k = (int) std::lround (hz * kN / fs);
        if (k % 2 == 0)
            ++k;
        return std::clamp (k, 3, kN / 2 - 1);
    }

    std::vector<float> sineTone (int k, double amp, int total)
    {
        std::vector<float> t ((std::size_t) total);
        for (int i = 0; i < total; ++i)
            t[(std::size_t) i] = (float) (amp * std::sin (2.0 * juce::MathConstants<double>::pi * k * (double) i / kN));
        return t;
    }

    /** Harmonic analysis of a tone on bin k: fills the levels relative to the fundamental. */
    void harmonics (const std::vector<double>& a, int k, double fs, HarmonicMeasurement& r)
    {
        const double fund = a[(std::size_t) k];
        r.fundamentalDb = (float) db (fund);
        std::vector<bool> used (a.size(), false);
        used[0] = used[(std::size_t) k] = true;
        for (int m = 2; m <= 10; ++m)
            r.harmonicDb[(std::size_t) m] = m * k < kN / 2 ? (float) (db (a[(std::size_t) (m * k)]) - db (fund)) : -120.0f;
        double hp = 0.0;
        for (int m = 2; m * k < kN / 2; ++m)
        {
            used[(std::size_t) (m * k)] = true;
            hp += a[(std::size_t) (m * k)] * a[(std::size_t) (m * k)];
        }
        // Inharmonic energy in the audible band (< 20 kHz): products between 20 kHz and Nyquist come
        // mostly from the half-band filters' transition band and are reported apart in MEASUREMENTS.md.
        const auto audible = (std::size_t) std::min ((double) (a.size() - 1), 20000.0 * kN / fs);
        double ip = 0.0;
        for (std::size_t b = 1; b < audible; ++b)
            if (! used[b])
                ip += a[b] * a[b];
        r.thdDb = (float) (10.0 * std::log10 (std::max (hp, 1.0e-18) / std::max (fund * fund, 1.0e-18)));
        r.inharmonicDb = (float) (10.0 * std::log10 (std::max (ip, 1.0e-18) / std::max (fund * fund, 1.0e-18)));
    }
} // namespace

HarmonicAnalyzer::HarmonicAnalyzer() : juce::Thread ("ZYGOTE DISTORT harmonic analyzer")
{
    startThread (juce::Thread::Priority::low);
}

HarmonicAnalyzer::~HarmonicAnalyzer()
{
    signalThreadShouldExit();
    wake.signal();
    stopThread (4000);
}

dsp::EngineParams HarmonicAnalyzer::withoutZhia (dsp::EngineParams p)
{
    p.zhia.intelligence = dsp::IntelligenceMode::Manual;
    p.zhia.conflict = dsp::ConflictMode::Off;
    p.zhia.dynamicsAmount = 0.0;
    p.zhia.transientMode = dsp::TransientMode::Off;
    return p;
}

bool HarmonicAnalyzer::zhiaCanAct (const dsp::EngineParams& p)
{
    const auto& z = p.zhia;
    const bool acts = z.intelligence == dsp::IntelligenceMode::Adaptive || z.intelligence == dsp::IntelligenceMode::Conservative
                      || z.intelligence == dsp::IntelligenceMode::Creative;
    return (acts && (z.budgetEnabled || z.conflict == dsp::ConflictMode::Guard || z.conflict == dsp::ConflictMode::Strict))
           || z.dynamicsAmount > 0.0 || z.transientMode != dsp::TransientMode::Off;
}

void HarmonicAnalyzer::request (const dsp::EngineParams& params, double sampleRate)
{
    {
        const juce::ScopedLock sl (lock);
        pendingParams = params;
        pendingRate = sampleRate > 0.0 ? sampleRate : 48000.0;
        hasPending = true;
    }
    wake.signal();
}

bool HarmonicAnalyzer::getResult (HarmonicResult& out) const
{
    const juce::ScopedLock sl (lock);
    out = result;
    return result.valid;
}

void HarmonicAnalyzer::run()
{
    while (! threadShouldExit())
    {
        wake.wait (500);
        dsp::EngineParams params;
        double fs = 48000.0;
        {
            const juce::ScopedLock sl (lock);
            if (! hasPending)
                continue;
            params = pendingParams;
            fs = pendingRate;
            hasPending = false;
        }
        // Wait for the settings to settle (a knob being dragged sends many requests).
        if (wait (150) && threadShouldExit())
            return;
        {
            const juce::ScopedLock sl (lock);
            if (hasPending)
                continue; // a newer request arrived: measure that one instead
        }
        auto r = analyse (params, fs);
        const juce::ScopedLock sl (lock);
        r.version = ++counter;
        result = r;
    }
}

std::vector<float> HarmonicAnalyzer::render (const dsp::EngineParams& input, double fs, const std::vector<float>& tone, int& latency)
{
    auto p = input;
    p.bypass = false;
    p.monitor = dsp::MonitorMode::Normal;
    p.autoGain = false;
    // A fresh preparation per render: settings applied at once (no structural transition), states
    // cleared, latency exact. This thread may allocate.
    if (engine == nullptr)
        engine = std::make_unique<dsp::ZhiaEngine>();
    engine->setParameters (p);
    engine->prepare (fs, 512, 2);
    latency = engine->getLatencySamples();
    std::vector<float> l (tone), r (tone);
    const int total = (int) tone.size();
    for (int off = 0; off < total; off += 512)
    {
        if (threadShouldExit())
            break;
        const int n = std::min (512, total - off);
        float* ptr[2] = { l.data() + off, r.data() + off };
        engine->process (ptr, 2, n);
    }
    std::vector<float> out ((std::size_t) kN);
    for (int i = 0; i < kN; ++i)
        out[(std::size_t) i] = 0.5f * (l[(std::size_t) (total - kN + i)] + r[(std::size_t) (total - kN + i)]);
    return out;
}

HarmonicMeasurement HarmonicAnalyzer::measure (const dsp::EngineParams& p, double fs, int& latency)
{
    HarmonicMeasurement r;
    const int total = (int) (0.4 * fs) + kN;
    const double amp = std::pow (10.0, -12.0 / 20.0);

    const int k = binNear (1000.0, fs);
    r.toneHz = (float) (k * fs / kN);
    harmonics (amplitudeSpectrum (render (p, fs, sineTone (k, amp, total), latency)), k, fs, r);

    // SMPTE-style intermodulation: 60 Hz + 7 kHz at 4:1, sidebands 7 kHz +- j 60 Hz.
    {
        const int k1 = binNear (60.0, fs), k2 = binNear (7000.0, fs);
        std::vector<float> tone ((std::size_t) total);
        for (int i = 0; i < total; ++i)
        {
            const double t = (double) i / kN;
            tone[(std::size_t) i] = (float) (amp * (0.8 * std::sin (2.0 * juce::MathConstants<double>::pi * k1 * t)
                                                    + 0.2 * std::sin (2.0 * juce::MathConstants<double>::pi * k2 * t)));
        }
        const auto a = amplitudeSpectrum (render (p, fs, tone, latency));
        double side = 0.0;
        for (int j = 1; j <= 4; ++j)
            for (int s : { k2 - j * k1, k2 + j * k1 })
                if (s > 0 && s < kN / 2)
                    side += a[(std::size_t) s] * a[(std::size_t) s];
        r.imdDb = (float) (10.0 * std::log10 (std::max (side, 1.0e-18) / std::max (a[(std::size_t) k2] * a[(std::size_t) k2], 1.0e-18)));
    }

    // High tone: everything below 20 kHz that is not a harmonic is mostly aliasing.
    {
        const int kh = binNear (5000.0, fs);
        HarmonicMeasurement h;
        harmonics (amplitudeSpectrum (render (p, fs, sineTone (kh, amp, total), latency)), kh, fs, h);
        r.aliasDb = h.inharmonicDb;
    }
    return r;
}

HarmonicResult HarmonicAnalyzer::analyse (const dsp::EngineParams& params, double fs)
{
    HarmonicResult r;
    r.sampleRate = fs;
    r.withZhia = measure (params, fs, r.latency);
    r.zhiaMatters = zhiaCanAct (params);
    if (r.zhiaMatters)
    {
        int unused = 0;
        r.withoutZhia = measure (withoutZhia (params), fs, unused);
    }
    else
    {
        r.withoutZhia = r.withZhia;
    }

    // Harmonic map: the 1 kHz-region tone at several levels.
    const int total = (int) (0.4 * fs) + kN;
    const int k = binNear (1000.0, fs);
    for (int l = 0; l < HarmonicMap::kLevels; ++l)
    {
        if (threadShouldExit())
            break;
        int unused = 0;
        HarmonicMeasurement h;
        harmonics (amplitudeSpectrum (render (params, fs, sineTone (k, std::pow (10.0, HarmonicMap::levelsDb[(std::size_t) l] / 20.0), total), unused)),
                   k, fs, h);
        r.map.harmonicDb[(std::size_t) l] = h.harmonicDb;
        r.map.thdDb[(std::size_t) l] = h.thdDb;
    }
    r.valid = true;
    return r;
}

} // namespace zygote::distort
