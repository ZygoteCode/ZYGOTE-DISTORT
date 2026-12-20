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

    /** Renders a stereo test signal through the engine and returns the last kN mono output samples. */
    std::vector<float> render (dsp::ZhiaEngine& e, const std::vector<float>& tone)
    {
        std::vector<float> l (tone), r (tone);
        const int total = (int) tone.size();
        for (int off = 0; off < total; off += 512)
        {
            const int n = std::min (512, total - off);
            float* p[2] = { l.data() + off, r.data() + off };
            e.process (p, 2, n);
        }
        std::vector<float> out ((std::size_t) kN);
        for (int i = 0; i < kN; ++i)
            out[(std::size_t) i] = 0.5f * (l[(std::size_t) (total - kN + i)] + r[(std::size_t) (total - kN + i)]);
        return out;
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

HarmonicResult HarmonicAnalyzer::analyse (const dsp::EngineParams& input, double fs)
{
    auto p = input;
    p.bypass = false;
    p.monitor = dsp::MonitorMode::Normal;
    p.autoGain = false;
    if (engine == nullptr || engineRate != fs)
    {
        engine = std::make_unique<dsp::ZhiaEngine>();
        engine->setParameters (p);
        engine->prepare (fs, 512, 2);
        engineRate = fs;
    }
    const int warmup = (int) (0.4 * fs);
    const int total = warmup + kN;
    auto run = [&] (const std::vector<float>& tone) {
        engine->setParameters (p);
        engine->reset();
        return render (*engine, tone);
    };

    HarmonicResult r;
    r.sampleRate = fs;
    r.latency = engine->getLatencySamples();

    // 1. Harmonic analysis.
    const int k = binNear (1000.0, fs);
    r.toneHz = (float) (k * fs / kN);
    const double amp = std::pow (10.0, -12.0 / 20.0);
    std::vector<float> tone ((std::size_t) total);
    for (int i = 0; i < total; ++i)
        tone[(std::size_t) i] = (float) (amp * std::sin (2.0 * juce::MathConstants<double>::pi * k * (double) i / kN));
    {
        const auto a = amplitudeSpectrum (run (tone));
        const double fund = a[(std::size_t) k];
        r.fundamentalDb = (float) db (fund);
        std::vector<bool> used (a.size(), false);
        used[0] = used[(std::size_t) k] = true;
        double hp = 0.0;
        for (int m = 2; m <= 10; ++m)
        {
            const int b = m * k;
            if (b >= kN / 2)
            {
                r.harmonicDb[(std::size_t) m] = -120.0f;
                continue;
            }
            used[(std::size_t) b] = true;
            r.harmonicDb[(std::size_t) m] = (float) (db (a[(std::size_t) b]) - db (fund));
        }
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

    // 2. SMPTE-style intermodulation: 60 Hz + 7 kHz at 4:1, sidebands 7 kHz +- j 60 Hz.
    {
        const int k1 = binNear (60.0, fs), k2 = binNear (7000.0, fs);
        for (int i = 0; i < total; ++i)
        {
            const double t = (double) i / kN;
            tone[(std::size_t) i] = (float) (amp * (0.8 * std::sin (2.0 * juce::MathConstants<double>::pi * k1 * t)
                                                    + 0.2 * std::sin (2.0 * juce::MathConstants<double>::pi * k2 * t)));
        }
        const auto a = amplitudeSpectrum (run (tone));
        double side = 0.0;
        for (int j = 1; j <= 4; ++j)
            for (int s : { k2 - j * k1, k2 + j * k1 })
                if (s > 0 && s < kN / 2)
                    side += a[(std::size_t) s] * a[(std::size_t) s];
        r.imdDb = (float) (10.0 * std::log10 (std::max (side, 1.0e-18) / std::max (a[(std::size_t) k2] * a[(std::size_t) k2], 1.0e-18)));
    }

    // 3. High tone: everything that is not a harmonic is mostly aliasing.
    {
        const int kh = binNear (5000.0, fs);
        for (int i = 0; i < total; ++i)
            tone[(std::size_t) i] = (float) (amp * std::sin (2.0 * juce::MathConstants<double>::pi * kh * (double) i / kN));
        const auto a = amplitudeSpectrum (run (tone));
        std::vector<bool> used (a.size(), false);
        used[0] = used[(std::size_t) kh] = true;
        for (int m = 2; m * kh < kN / 2; ++m)
            used[(std::size_t) (m * kh)] = true;
        const auto audible = (std::size_t) std::min ((double) (a.size() - 1), 20000.0 * kN / fs);
        double ip = 0.0;
        for (std::size_t b = 1; b < audible; ++b)
            if (! used[b])
                ip += a[b] * a[b];
        r.aliasDb = (float) (10.0 * std::log10 (std::max (ip, 1.0e-18) / std::max (a[(std::size_t) kh] * a[(std::size_t) kh], 1.0e-18)));
    }
    r.valid = true;
    return r;
}

} // namespace zygote::distort
