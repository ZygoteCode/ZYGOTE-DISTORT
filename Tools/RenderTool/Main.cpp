// zdist_render: offline renderer of the ZHIA engine, driven by the Python measurement harness and
// by the preset authoring script (level calibration).
//
//   zdist_render --in in.wav --out out.wav [--block N] [--set id=value ...] [--setfile file.txt]
//                [--order 1,0,3,2] [--lanes 0,0,1,1] [--report report.json]
//
// Parameters start from the documented defaults (DSP/Engine/ParamTable) and are overridden by
// --set / --setfile (one id=value per line); choice parameters accept the index or the choice name
// (case-insensitive). The report holds the integrated loudness (ITU-R BS.1770-4, gated) and the
// sample peaks of the input and the output, the latency and the engine's ZHIA meters.
#include "DSP/Core/DspInfo.h"
#include "DSP/Engine/ParamTable.h"
#include "DSP/Engine/ZhiaEngine.h"
#include "DSP/ZHIA/Zhia.h"
#include "WavFile.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

using namespace zygote::distort;

namespace
{
std::string lower (std::string s)
{
    std::transform (s.begin(), s.end(), s.begin(), [] (unsigned char c) { return (char) std::tolower (c); });
    return s;
}

bool parseValue (const dsp::ParamSpec& spec, const std::string& text, float& value)
{
    char* end = nullptr;
    const double v = std::strtod (text.c_str(), &end);
    if (end != text.c_str() && *end == '\0')
    {
        value = (float) v;
        return true;
    }
    if (spec.kind == dsp::ParamKind::Bool)
    {
        const auto t = lower (text);
        if (t == "true" || t == "on") { value = 1.0f; return true; }
        if (t == "false" || t == "off") { value = 0.0f; return true; }
    }
    for (std::size_t k = 0; k < spec.choices.size(); ++k)
        if (lower (spec.choices[k]) == lower (text))
        {
            value = (float) k;
            return true;
        }
    return false;
}

/** Integrated loudness, ITU-R BS.1770-4: K-weighting, 400 ms blocks with 75 % overlap,
    absolute gate -70 LUFS, relative gate -10 LU. Returns -120 for silence. */
double integratedLufs (const tools::AudioData& a, int channels)
{
    const int n = a.numSamples();
    const int block = (int) std::lround (0.4 * a.sampleRate), hop = (int) std::lround (0.1 * a.sampleRate);
    if (n < block)
        return -120.0;
    std::vector<double> power ((std::size_t) n, 0.0);
    for (int c = 0; c < channels; ++c)
    {
        dsp::KWeighting k;
        k.prepare (a.sampleRate);
        for (int i = 0; i < n; ++i)
        {
            const double y = k.process ((double) a.channels[(std::size_t) c][(std::size_t) i]);
            power[(std::size_t) i] += y * y; // channel weights 1.0 (L, R)
        }
    }
    std::vector<double> prefix ((std::size_t) n + 1, 0.0);
    for (int i = 0; i < n; ++i)
        prefix[(std::size_t) i + 1] = prefix[(std::size_t) i] + power[(std::size_t) i];
    std::vector<double> z;
    for (int start = 0; start + block <= n; start += hop)
        z.push_back ((prefix[(std::size_t) (start + block)] - prefix[(std::size_t) start]) / block);
    auto lufs = [] (double v) { return -0.691 + 10.0 * std::log10 (std::max (v, 1.0e-30)); };
    double sum = 0.0;
    int count = 0;
    for (double v : z)
        if (lufs (v) > -70.0) { sum += v; ++count; }
    if (count == 0)
        return -120.0;
    const double relative = lufs (sum / count) - 10.0;
    sum = 0.0;
    count = 0;
    for (double v : z)
        if (lufs (v) > -70.0 && lufs (v) > relative) { sum += v; ++count; }
    return count > 0 ? lufs (sum / count) : -120.0;
}

double peakDb (const tools::AudioData& a, int channels)
{
    double peak = 0.0;
    for (int c = 0; c < channels; ++c)
        for (float v : a.channels[(std::size_t) c])
            peak = std::max (peak, (double) std::abs (v));
    return peak > 0.0 ? 20.0 * std::log10 (peak) : -120.0;
}

int usage()
{
    std::fprintf (stderr, "usage: zdist_render --in in.wav --out out.wav [--block N] [--set id=value ...] [--setfile file] "
                          "[--order a,b,c,d] [--lanes a,b,c,d] [--bpm tempo] [--snapshot A|B|C=setfile] [--offline] [--report report.json]\n");
    return 2;
}
} // namespace

int main (int argc, char** argv)
{
    std::string inPath, outPath, reportPath;
    int block = 512;
    std::vector<float> values = dsp::defaultValues();
    std::array<dsp::ModuleId, dsp::kNumModules> order { dsp::ModuleId::Driver, dsp::ModuleId::Distortion, dsp::ModuleId::Saturator,
                                                        dsp::ModuleId::Exciter };
    std::array<int, dsp::kNumModules> lanes { 0, 0, 1, 1 };
    double bpm = 0.0; // 0: transport stopped (the synchronised sources run at 120 bpm)
    bool offline = false; // render as a host's offline bounce (Max Quality Offline applies)
    std::array<std::vector<float>, 3> snapshots;
    auto readSetFile = [] (const std::string& path, std::vector<float>& values) -> bool {
        std::ifstream file (path);
        if (! file)
            return false;
        std::string line;
        while (std::getline (file, line))
        {
            while (! line.empty() && (line.back() == '\r' || line.back() == ' '))
                line.pop_back();
            if (line.empty() || line[0] == '#')
                continue;
            const auto eq = line.find ('=');
            if (eq == std::string::npos)
                return false;
            const int k = dsp::findParam (line.substr (0, eq));
            float v = 0.0f;
            if (k < 0 || ! parseValue (dsp::paramTable()[(std::size_t) k], line.substr (eq + 1), v))
                return false;
            values[(std::size_t) k] = v;
        }
        return true;
    };
    for (int i = 1; i < argc; ++i)
    {
        const std::string a = argv[i];
        auto next = [&] () -> std::string { return i + 1 < argc ? std::string (argv[++i]) : std::string(); };
        if (a == "--in") inPath = next();
        else if (a == "--out") outPath = next();
        else if (a == "--report") reportPath = next();
        else if (a == "--block") block = std::max (1, std::atoi (next().c_str()));
        else if (a == "--order")
        {
            if (! dsp::decodeOrder (next(), order)) { std::fprintf (stderr, "invalid --order\n"); return 2; }
        }
        else if (a == "--lanes")
        {
            if (! dsp::decodeLanes (next(), lanes)) { std::fprintf (stderr, "invalid --lanes\n"); return 2; }
        }
        else if (a == "--set")
        {
            const std::string kv = next();
            const auto eq = kv.find ('=');
            if (eq == std::string::npos) return usage();
            const std::string id = kv.substr (0, eq), val = kv.substr (eq + 1);
            const int k = dsp::findParam (id);
            if (k < 0) { std::fprintf (stderr, "unknown parameter '%s'\n", id.c_str()); return 2; }
            float v = 0.0f;
            if (! parseValue (dsp::paramTable()[(std::size_t) k], val, v)) { std::fprintf (stderr, "invalid value for '%s'\n", id.c_str()); return 2; }
            values[(std::size_t) k] = v;
        }
        else if (a == "--setfile")
        {
            std::ifstream file (next());
            if (! file) { std::fprintf (stderr, "cannot read --setfile\n"); return 2; }
            std::string line;
            while (std::getline (file, line))
            {
                while (! line.empty() && (line.back() == '\r' || line.back() == ' '))
                    line.pop_back();
                if (line.empty() || line[0] == '#')
                    continue;
                const auto eq = line.find ('=');
                if (eq == std::string::npos) { std::fprintf (stderr, "invalid line '%s'\n", line.c_str()); return 2; }
                const std::string id = line.substr (0, eq), val = line.substr (eq + 1);
                const int k = dsp::findParam (id);
                if (k < 0) { std::fprintf (stderr, "unknown parameter '%s'\n", id.c_str()); return 2; }
                float v = 0.0f;
                if (! parseValue (dsp::paramTable()[(std::size_t) k], val, v)) { std::fprintf (stderr, "invalid value for '%s'\n", id.c_str()); return 2; }
                values[(std::size_t) k] = v;
            }
        }
        else if (a == "--offline")
            offline = true;
        else if (a == "--bpm")
            bpm = std::clamp (std::atof (next().c_str()), 0.0, 999.0);
        else if (a == "--snapshot")
        {
            const std::string kv = next();
            const int slot = kv.size() > 2 && kv[1] == '=' ? (kv[0] == 'A' ? 0 : kv[0] == 'B' ? 1 : kv[0] == 'C' ? 2 : -1) : -1;
            if (slot < 0)
                return usage();
            snapshots[(std::size_t) slot] = dsp::defaultValues();
            if (! readSetFile (kv.substr (2), snapshots[(std::size_t) slot]))
            {
                std::fprintf (stderr, "cannot read snapshot '%s'\n", kv.c_str());
                return 2;
            }
        }
        else if (a == "--choices")
        {
            // Prints the choices of a parameter, one per line (for the measurement scripts).
            const int k = dsp::findParam (next());
            if (k < 0)
                return 2;
            for (const auto& c : dsp::paramTable()[(std::size_t) k].choices)
                std::printf ("%s\n", c.c_str());
            return 0;
        }
        else if (a == "--version")
        {
            std::printf ("zdist_render %s (%s)\n", dsp::dspVersion(), dsp::architectureName());
            return 0;
        }
        else
            return usage();
    }
    if (inPath.empty() || outPath.empty())
        return usage();

    tools::AudioData audio;
    std::string error;
    if (! tools::readWav (inPath, audio, error))
    {
        std::fprintf (stderr, "%s\n", error.c_str());
        return 1;
    }
    auto params = dsp::paramsFromValues (values);
    params.order = order;
    params.lane = lanes;

    auto engine = std::make_unique<dsp::ZhiaEngine>();
    const int channels = std::clamp (audio.numChannels(), 1, 2);
    const double inLufs = integratedLufs (audio, channels), inPeak = peakDb (audio, channels);
    engine->setParameterValues (values.data(), (int) values.size());
    engine->setParameters (params);
    engine->setNonRealtime (offline);
    engine->prepare (audio.sampleRate, block, channels);
    for (int k = 0; k < 3; ++k)
        if (! snapshots[(std::size_t) k].empty())
            engine->setSnapshot (k, snapshots[(std::size_t) k].data(), (int) snapshots[(std::size_t) k].size());
    const int total = audio.numSamples();
    // Generated components relative to the linear reference over the whole file (the engine's
    // meter only covers the last call); all channels, the first 0.5 s (settling) excluded.
    double genSq = 0.0, refSq = 0.0;
    const int skip = (int) (0.5 * audio.sampleRate);
    for (int off = 0; off < total; off += block)
    {
        const int n = std::min (block, total - off);
        float* ptr[2] = { audio.channels[0].data() + off, channels > 1 ? audio.channels[1].data() + off : nullptr };
        engine->setTransport (bpm > 0.0, bpm > 0.0 ? bpm : 120.0, bpm > 0.0 ? (double) off * bpm / 60.0 / audio.sampleRate : 0.0);
        engine->process (ptr, channels, n);
        if (off >= skip)
        {
            genSq += engine->getMeters().generatedEnergy;
            refSq += engine->getMeters().referenceEnergy;
        }
    }
    // No generated energy: -200 dB; no linear reference (rectifier, full-depth ring modulation): +60 dB.
    const double generatedIntegrated = genSq <= 1.0e-20 ? -200.0
                                                        : std::min (60.0, 10.0 * std::log10 (genSq / std::max (refSq, genSq * 1.0e-6)));
    if (! tools::writeWavFloat32 (outPath, audio, error))
    {
        std::fprintf (stderr, "%s\n", error.c_str());
        return 1;
    }
    if (! reportPath.empty())
    {
        const auto& m = engine->getMeters();
        std::ofstream f (reportPath);
        bool finite = true;
        for (int c = 0; c < channels; ++c)
            for (float v : audio.channels[(std::size_t) c])
                finite = finite && std::isfinite (v);
        f << "{\n  \"latency\": " << engine->getLatencySamples() << ",\n  \"inLufsIntegrated\": " << inLufs
          << ",\n  \"outLufsIntegrated\": " << integratedLufs (audio, channels) << ",\n  \"inPeakDb\": " << inPeak
          << ",\n  \"outPeakDb\": " << peakDb (audio, channels) << ",\n  \"finite\": " << (finite ? "true" : "false")
          << ",\n  \"outLufsShort\": " << m.outLufsS << ",\n  \"inLufsShort\": " << m.inLufsS
          << ",\n  \"generatedDbIntegrated\": " << std::max (-200.0, generatedIntegrated)
          << ",\n  \"harmonicRatioDb\": " << m.harmonicRatioDb << ",\n  \"budgetReductionDb\": " << m.budgetReductionDb
          << ",\n  \"autoGainDb\": " << m.autoGainDb << ",\n  \"source\": \"" << dsp::SourceClassifier::name (m.source)
          << "\",\n  \"sourceConfidence\": " << m.sourceConfidence << ",\n  \"maskedShare\": " << m.maskedShare
          << ",\n  \"audibleDb\": " << m.audibleDb << ",\n  \"oversampling\": { \"distortion\": "
          << engine->oversamplingFactor (dsp::ModuleId::Distortion) << ", \"driver\": " << engine->oversamplingFactor (dsp::ModuleId::Driver)
          << ", \"exciter\": " << engine->oversamplingFactor (dsp::ModuleId::Exciter) << ", \"saturator\": "
          << engine->oversamplingFactor (dsp::ModuleId::Saturator) << " }\n}\n";
    }
    std::printf ("latency %d\n", engine->getLatencySamples());
    return 0;
}
