// zdist_render: offline renderer of the ZHIA engine, driven by the Python measurement harness and
// by the preset authoring script (level calibration).
//
//   zdist_render --in in.wav --out out.wav [--block N] [--set id=value ...] [--order 1,0,3,2]
//                [--lanes 0,0,1,1] [--report report.json]
//
// Parameters start from the documented defaults (DSP/Engine/ParamTable) and are overridden by
// --set; choice parameters accept the index or the choice name (case-insensitive).
#include "DSP/Core/DspInfo.h"
#include "DSP/Engine/ParamTable.h"
#include "DSP/Engine/ZhiaEngine.h"
#include "WavFile.h"

#include <algorithm>
#include <cctype>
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

int usage()
{
    std::fprintf (stderr, "usage: zdist_render --in in.wav --out out.wav [--block N] [--set id=value ...] "
                          "[--order a,b,c,d] [--lanes a,b,c,d] [--report report.json]\n");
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
    engine->setParameters (params);
    engine->prepare (audio.sampleRate, block, channels);
    const int total = audio.numSamples();
    for (int off = 0; off < total; off += block)
    {
        const int n = std::min (block, total - off);
        float* ptr[2] = { audio.channels[0].data() + off, channels > 1 ? audio.channels[1].data() + off : nullptr };
        engine->process (ptr, channels, n);
    }
    if (! tools::writeWavFloat32 (outPath, audio, error))
    {
        std::fprintf (stderr, "%s\n", error.c_str());
        return 1;
    }
    if (! reportPath.empty())
    {
        const auto& m = engine->getMeters();
        std::ofstream f (reportPath);
        f << "{\n  \"latency\": " << engine->getLatencySamples() << ",\n  \"outLufsShort\": " << m.outLufsS
          << ",\n  \"inLufsShort\": " << m.inLufsS << ",\n  \"harmonicRatioDb\": " << m.harmonicRatioDb
          << ",\n  \"budgetReductionDb\": " << m.budgetReductionDb << ",\n  \"autoGainDb\": " << m.autoGainDb << "\n}\n";
    }
    std::printf ("latency %d\n", engine->getLatencySamples());
    return 0;
}
