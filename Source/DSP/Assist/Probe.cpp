#include "DSP/Assist/Probe.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace zygote::distort::dsp::assist
{
float Setting::get (const char* id) const
{
    const int k = findParam (id);
    return k >= 0 && k < (int) values.size() ? values[(std::size_t) k] : 0.0f;
}

void Setting::set (const char* id, float value)
{
    const int k = findParam (id);
    if (k < 0)
        return;
    if (values.size() != paramTable().size())
        values = defaultValues();
    const auto& p = paramTable()[(std::size_t) k];
    values[(std::size_t) k] = std::clamp (value, p.min, p.max);
}

void Setting::setChoice (const char* id, const char* name)
{
    const int k = findParam (id);
    if (k < 0)
        return;
    const auto& choices = paramTable()[(std::size_t) k].choices;
    for (std::size_t c = 0; c < choices.size(); ++c)
        if (choices[c] == name)
            set (id, (float) c);
}

EngineParams Setting::engineParams() const
{
    auto p = paramsFromValues (values);
    p.order = order;
    p.lane = lanes;
    p.bypass = false;
    p.monitor = MonitorMode::Normal;
    p.multithreading = false;
    p.offlineMaxQuality = false;
    p.autoGain = false; // the measurement itself matches the loudness
    return p;
}

double integratedLufs (const float* const* x, int channels, int n, double sampleRate)
{
    LoudnessMeter m;
    m.prepare (sampleRate);
    double block[2][64];
    const double* p[2] = { block[0], block[1] };
    for (int off = 0; off < n; off += 64)
    {
        const int len = std::min (64, n - off);
        for (int c = 0; c < channels; ++c)
            for (int i = 0; i < len; ++i)
                block[c][i] = (double) x[c][off + i];
        m.process (p, channels, len);
    }
    return m.integratedLufs();
}

double spectralRoughness (const std::vector<double>& magnitude, double binHz)
{
    // The 24 strongest local maxima, 40 Hz - 8 kHz; every pair adds
    //   (A1 A2)^0.1 / 2 (2 min / (A1 + A2))^3.11 (e^(-3.5 s d) - e^(-5.75 s d)),  s = 0.24 / (0.0207 f1 + 18.96)
    struct Line
    {
        double hz, amp;
    };
    std::array<Line, 24> line {};
    int n = 0;
    const int lo = std::max (1, (int) (40.0 / binHz)), hi = std::min ((int) magnitude.size() - 2, (int) (8000.0 / binHz));
    double top = 0.0;
    for (int k = lo; k <= hi; ++k)
        top = std::max (top, magnitude[(std::size_t) k]);
    if (top <= 0.0)
        return 0.0;
    for (int k = lo; k <= hi; ++k)
    {
        const double v = magnitude[(std::size_t) k];
        if (v < 0.003 * top || v < magnitude[(std::size_t) k - 1] || v <= magnitude[(std::size_t) k + 1])
            continue;
        if (n < (int) line.size())
            line[(std::size_t) n++] = { k * binHz, v / top };
        else if (auto it = std::min_element (line.begin(), line.end(), [] (const Line& a, const Line& b) { return a.amp < b.amp; }); it->amp < v / top)
            *it = { k * binHz, v / top };
    }
    double sum = 0.0;
    for (int a = 0; a < n; ++a)
        for (int b = a + 1; b < n; ++b)
        {
            const auto &p = line[(std::size_t) a], &q = line[(std::size_t) b];
            const double f1 = std::min (p.hz, q.hz), d = std::abs (p.hz - q.hz), s = 0.24 / (0.0207 * f1 + 18.96);
            const double z = std::exp (-3.5 * s * d) - std::exp (-5.75 * s * d);
            sum += std::pow (p.amp * q.amp, 0.1) * 0.5 * std::pow (2.0 * std::min (p.amp, q.amp) / (p.amp + q.amp), 3.11) * z;
        }
    return sum;
}

namespace
{
    /** Spectra of two signals (summed over the channels in power), frame by frame. */
    class SpectrumPair
    {
    public:
        explicit SpectrumPair (double sampleRate)
        {
            size = sampleRate > 100000.0 ? 16384 : (sampleRate > 50000.0 ? 8192 : 4096);
            binHz = sampleRate / size;
            fft.prepare (size);
            window.resize ((std::size_t) size);
            for (int i = 0; i < size; ++i)
                window[(std::size_t) i] = 0.5 - 0.5 * std::cos (kTwoPi * (i + 0.5) / size);
            frame.resize ((std::size_t) size);
            spectrum.resize ((std::size_t) size / 2 + 1);
            scratch.resize ((std::size_t) size / 2);
        }
        void magnitudes (const std::array<std::vector<double>, 2>& x, int channels, int start, std::vector<double>& out)
        {
            out.assign ((std::size_t) size / 2 + 1, 0.0);
            for (int c = 0; c < channels; ++c)
            {
                for (int i = 0; i < size; ++i)
                    frame[(std::size_t) i] = x[(std::size_t) c][(std::size_t) (start + i)] * window[(std::size_t) i];
                fft.forwardReal (frame.data(), spectrum.data(), scratch.data());
                for (std::size_t k = 0; k < out.size(); ++k)
                    out[k] += std::norm (spectrum[k]);
            }
            for (auto& v : out)
                v = std::sqrt (v);
        }
        int size = 4096;
        double binHz = 0.0;

    private:
        Fft fft;
        std::vector<double> window, frame;
        std::vector<Fft::Complex> spectrum, scratch;
    };
} // namespace

Measure Probe::run (const Setting& setting, const Excerpt& x, int start, int length, bool details, const std::atomic<bool>* cancel)
{
    Measure r;
    const int C = std::clamp (x.channels, 1, 2);
    start = std::clamp (start, 0, std::max (0, x.size()));
    length = std::min (length, x.size() - start);
    if (length < (int) (0.3 * x.sampleRate))
        return r;
    auto p = setting.engineParams();
    // The perceptual figures describe the setting itself: linear path + generated part.
    if (engine == nullptr)
        engine = std::make_unique<ZhiaEngine>();
    engine->setParameters (p);
    engine->prepare (x.sampleRate, 512, C);
    {
        // The module gains glide to a new setting: let them arrive on silence, then start clean, so
        // that a measurement never depends on what this engine measured before.
        std::array<std::vector<float>, 2> silence { std::vector<float> (512), std::vector<float> (512) };
        for (int off = 0; off < (int) (0.15 * x.sampleRate); off += 512)
        {
            float* ptr[2] = { silence[0].data(), silence[1].data() };
            engine->process (ptr, C, 512);
            for (auto& s : silence)
                std::fill (s.begin(), s.end(), 0.0f);
        }
        engine->reset();
    }
    const int latency = engine->getLatencySamples(), settle = (int) (0.05 * x.sampleRate);
    const int total = length + latency;

    LoudnessMeter loudIn, loudOut;
    loudIn.prepare (x.sampleRate);
    loudOut.prepare (x.sampleRate);
    std::array<std::vector<double>, 2> reference, output;
    std::array<std::vector<float>, 2> genTap;
    MaskingModel masking;
    double audible = 0.0, refEnergy = 0.0, lowAudible = 0.0, highAudible = 0.0;
    if (details)
    {
        masking.prepare (x.sampleRate);
        for (int c = 0; c < C; ++c)
        {
            reference[(std::size_t) c].reserve ((std::size_t) length);
            output[(std::size_t) c].reserve ((std::size_t) length);
        }
    }
    for (auto& g : genTap)
        g.assign (512, 0.0f);
    std::array<std::vector<float>, 2> io { std::vector<float> (512), std::vector<float> (512) };
    double genSq = 0.0, refSq = 0.0, peak = 0.0;
    const double outGain = dbToAmplitude (p.outputDb + p.adaptTrimDb);
    std::uint64_t frames = masking.frameCount();
    for (int off = 0; off < total; off += 512)
    {
        if (cancel != nullptr && cancel->load (std::memory_order_relaxed))
            return r;
        const int n = std::min (512, total - off);
        for (int c = 0; c < C; ++c)
            for (int i = 0; i < n; ++i)
                io[(std::size_t) c][(std::size_t) i] = off + i < length ? x.data[(std::size_t) c][(std::size_t) (start + off + i)] : 0.0f;
        double block[2][512];
        const double* pb[2] = { block[0], block[1] };
        for (int c = 0; c < C; ++c)
            for (int i = 0; i < n; ++i)
                block[c][i] = io[(std::size_t) c][(std::size_t) i];
        loudIn.process (pb, C, n);
        float* ptr[2] = { io[0].data(), io[1].data() };
        ZhiaEngine::Tap tap;
        tap.generated = { genTap[0].data(), genTap[1].data() };
        engine->process (ptr, C, n, &tap);
        for (int c = 0; c < C; ++c)
            for (int i = 0; i < n; ++i)
            {
                block[c][i] = io[(std::size_t) c][(std::size_t) i];
                peak = std::max (peak, std::abs (block[c][i]));
            }
        loudOut.process (pb, C, n);
        if (off >= settle + latency)
        {
            genSq += engine->getMeters().generatedEnergy;
            refSq += engine->getMeters().referenceEnergy;
        }
        if (details)
            for (int i = 0; i < n; ++i)
            {
                double ref[2] {}, gen[2] {};
                for (int c = 0; c < C; ++c)
                {
                    gen[c] = genTap[(std::size_t) c][(std::size_t) i];
                    ref[c] = block[c][i] / outGain - gen[c];
                    if (off + i >= latency)
                    {
                        reference[(std::size_t) c].push_back (ref[c]);
                        output[(std::size_t) c].push_back (block[c][i]);
                    }
                }
                masking.push (ref, gen, gen, C);
                if (masking.frameCount() != frames)
                {
                    frames = masking.frameCount();
                    if (off + i < settle + latency)
                        continue;
                    for (int b = 0; b < BarkBands::kBands; ++b)
                    {
                        const auto bb = (std::size_t) b;
                        const double e = std::max (0.0, dbToPower (masking.generatedDb[bb]) - dbToPower (masking.thresholdDb[bb]));
                        audible += e;
                        refEnergy += dbToPower (masking.referenceDb[bb]);
                        if (BarkBands::centreHz (b) < 500.0)
                            lowAudible += e;
                        if (BarkBands::centreHz (b) > 2500.0)
                            highAudible += e;
                    }
                }
            }
    }
    r.inLufs = loudIn.integratedLufs();
    r.outLufs = loudOut.integratedLufs();
    r.outPeakDb = amplitudeToDb (peak);
    r.generatedDb = genSq <= 1.0e-20 ? -120.0 : std::min (60.0, 10.0 * std::log10 (genSq / std::max (refSq, genSq * 1.0e-6)));
    r.ok = true;
    if (! details)
        return r;

    r.audibleDb = audible <= 1.0e-14 * refEnergy ? -120.0 : 10.0 * std::log10 (audible / std::max (refEnergy, 1.0e-30));
    if (audible > 0.0)
    {
        r.lowDb = std::max (-30.0, 10.0 * std::log10 (std::max (lowAudible / audible, 1.0e-3)));
        r.highDb = std::max (-30.0, 10.0 * std::log10 (std::max (highAudible / audible, 1.0e-3)));
    }
    // Crest factors in 400 ms blocks (medians, weighted to the loud ones), roughness and
    // long-term spectrum of the output against the linear reference.
    auto crest = [&] (const std::array<std::vector<double>, 2>& s) {
        const int hop = (int) (0.4 * x.sampleRate);
        double sum = 0.0, weight = 0.0;
        for (int a = 0; a + hop <= (int) s[0].size(); a += hop)
            for (int c = 0; c < C; ++c)
            {
                double pk = 0.0, sq = 0.0;
                for (int i = a; i < a + hop; ++i)
                {
                    const double v = s[(std::size_t) c][(std::size_t) i];
                    pk = std::max (pk, std::abs (v));
                    sq += v * v;
                }
                if (sq > 1.0e-9 * hop)
                {
                    sum += std::sqrt (sq) * (amplitudeToDb (pk) - 10.0 * std::log10 (sq / hop));
                    weight += std::sqrt (sq);
                }
            }
        return weight > 0.0 ? sum / weight : 0.0;
    };
    r.outCrestDb = crest (output);
    r.crestDb = crest (reference) - r.outCrestDb;
    SpectrumPair sp (x.sampleRate);
    std::vector<double> mo, mr;
    std::array<double, BarkBands::kBands> bands {};
    double roughOut = 0.0, roughRef = 0.0;
    int count = 0;
    for (int a = 0; a + sp.size <= (int) output[0].size(); a += sp.size / 2)
    {
        if (cancel != nullptr && cancel->load (std::memory_order_relaxed))
        {
            r.ok = false;
            return r;
        }
        sp.magnitudes (output, C, a, mo);
        sp.magnitudes (reference, C, a, mr);
        double e = 0.0;
        for (double v : mo)
            e += v * v;
        if (e < 1.0e-9)
            continue;
        roughOut += spectralRoughness (mo, sp.binHz);
        roughRef += spectralRoughness (mr, sp.binHz);
        ++count;
        for (int b = 0; b < BarkBands::kBands; ++b)
            for (int k = std::max (1, (int) std::ceil (BarkBands::kEdgesHz[(std::size_t) b] / sp.binHz));
                 k < (int) mo.size() && k * sp.binHz < BarkBands::kEdgesHz[(std::size_t) b + 1]; ++k)
                bands[(std::size_t) b] += mo[(std::size_t) k] * mo[(std::size_t) k];
    }
    if (count > 0)
    {
        r.outRoughness = roughOut / count;
        r.roughness = (roughOut - roughRef) / count;
    }
    double mean = 0.0;
    for (std::size_t b = 0; b < bands.size(); ++b)
        mean += r.spectrumDb[b] = 10.0 * std::log10 (bands[b] + 1.0e-12);
    for (auto& v : r.spectrumDb)
        v -= mean / BarkBands::kBands;
    return r;
}

} // namespace zygote::distort::dsp::assist
