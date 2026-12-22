// zdist_host_render: renders a WAV file through any VST3 plugin (JUCE's VST3 hosting), for the
// comparison and blind-test kit (scripts/blind_test_kit.py). Parameters are set by name, as a
// normalised value or as the plugin's own text.
//
//   zdist_host_render --plugin <file.vst3> --list
//   zdist_host_render --plugin <file.vst3> --steps "Parameter name"
//   zdist_host_render --plugin <file.vst3> --in in.wav --out out.wav [--set "Name=0.5"]... [--settext "Name=Text"]...
//                     [--block 512] [--report report.json]

#include <juce_audio_processors/juce_audio_processors.h>

#include "RenderTool/WavFile.h"

#include <cstdio>
#include <fstream>
#include <string>
#include <vector>

using namespace zygote::distort;

namespace
{
juce::AudioProcessorParameter* findParameter (juce::AudioPluginInstance& p, const juce::String& name)
{
    juce::AudioProcessorParameter* partial = nullptr;
    for (auto* prm : p.getParameters())
    {
        const auto n = prm->getName (256);
        if (n.equalsIgnoreCase (name))
            return prm;
        if (partial == nullptr && n.containsIgnoreCase (name))
            partial = prm;
    }
    return partial;
}

juce::String jsonEscape (const juce::String& s)
{
    return s.replace ("\\", "\\\\").replace ("\"", "\\\"");
}
} // namespace

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    juce::String pluginPath, inPath, outPath, reportPath;
    std::vector<std::pair<juce::String, juce::String>> sets, setTexts;
    bool list = false;
    juce::String stepsOf;
    int block = 512;
    for (int i = 1; i < argc; ++i)
    {
        const juce::String a (argv[i]);
        auto next = [&] { return i + 1 < argc ? juce::String (argv[++i]) : juce::String(); };
        if (a == "--plugin") pluginPath = next();
        else if (a == "--list") list = true;
        else if (a == "--steps") { stepsOf = next(); list = true; }
        else if (a == "--in") inPath = next();
        else if (a == "--out") outPath = next();
        else if (a == "--report") reportPath = next();
        else if (a == "--block") block = juce::jmax (16, next().getIntValue());
        else if (a == "--set" || a == "--settext")
        {
            const auto kv = next();
            auto& dst = a == "--set" ? sets : setTexts;
            dst.emplace_back (kv.upToFirstOccurrenceOf ("=", false, false), kv.fromFirstOccurrenceOf ("=", false, false));
        }
        else
        {
            std::fprintf (stderr, "unknown argument %s\n", argv[i]);
            return 2;
        }
    }
    if (pluginPath.isEmpty())
    {
        std::fprintf (stderr, "usage: zdist_host_render --plugin file.vst3 (--list | --in in.wav --out out.wav [--set Name=v] [--settext Name=t])\n");
        return 2;
    }

    tools::AudioData audio;
    double fs = 48000.0;
    if (! list)
    {
        std::string error;
        if (! tools::readWav (inPath.toStdString(), audio, error))
        {
            std::fprintf (stderr, "%s\n", error.c_str());
            return 1;
        }
        fs = audio.sampleRate;
    }
    juce::VST3PluginFormat format;
    juce::OwnedArray<juce::PluginDescription> types;
    format.findAllTypesForFile (types, pluginPath);
    if (types.isEmpty())
    {
        std::fprintf (stderr, "no plugin in %s\n", pluginPath.toRawUTF8());
        return 1;
    }
    juce::String error;
    auto plugin = format.createInstanceFromDescription (*types[0], fs, block, error);
    if (plugin == nullptr)
    {
        std::fprintf (stderr, "cannot load: %s\n", error.toRawUTF8());
        return 1;
    }
    plugin->enableAllBuses();
    // Main bus stereo in and out; side-chains off.
    auto layout = plugin->getBusesLayout();
    for (int b = 1; b < layout.inputBuses.size(); ++b)
        layout.inputBuses.getReference (b) = juce::AudioChannelSet::disabled();
    if (! layout.inputBuses.isEmpty())
        layout.inputBuses.getReference (0) = juce::AudioChannelSet::stereo();
    if (! layout.outputBuses.isEmpty())
        layout.outputBuses.getReference (0) = juce::AudioChannelSet::stereo();
    plugin->setBusesLayout (layout);

    for (const auto& [name, value] : sets)
        if (auto* prm = findParameter (*plugin, name))
            prm->setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, value.getFloatValue()));
        else
            std::fprintf (stderr, "warning: no parameter '%s'\n", name.toRawUTF8());
    for (const auto& [name, text] : setTexts)
        if (auto* prm = findParameter (*plugin, name))
            prm->setValueNotifyingHost (prm->getValueForText (text));
        else
            std::fprintf (stderr, "warning: no parameter '%s'\n", name.toRawUTF8());

    if (stepsOf.isNotEmpty())
    {
        // Every value of a stepped parameter: its normalised value and text.
        if (auto* prm = findParameter (*plugin, stepsOf))
        {
            const int n = juce::jlimit (2, 512, prm->getNumSteps());
            for (int k = 0; k < n; ++k)
            {
                const float v = (float) k / (float) (n - 1);
                prm->setValueNotifyingHost (v);
                std::printf ("%.6f\t%s\n", v, prm->getCurrentValueAsText().toRawUTF8());
            }
            return 0;
        }
        std::fprintf (stderr, "no parameter '%s'\n", stepsOf.toRawUTF8());
        return 1;
    }
    if (list)
    {
        std::printf ("%s by %s: %d parameters, latency %d\n", plugin->getName().toRawUTF8(), types[0]->manufacturerName.toRawUTF8(),
                     plugin->getParameters().size(), plugin->getLatencySamples());
        int k = 0;
        for (auto* prm : plugin->getParameters())
            std::printf ("%4d  %-40s = %-12s (%.4f)%s\n", k++, prm->getName (64).toRawUTF8(), prm->getCurrentValueAsText().toRawUTF8(),
                         prm->getValue(), prm->getNumSteps() < 1000 && prm->getNumSteps() > 1 ? (" steps " + juce::String (prm->getNumSteps())).toRawUTF8() : "");
        return 0;
    }

    plugin->setPlayConfigDetails (2, 2, fs, block);
    plugin->prepareToPlay (fs, block);
    juce::MidiBuffer midi;
    juce::AudioBuffer<float> buf (juce::jmax (2, plugin->getTotalNumInputChannels(), plugin->getTotalNumOutputChannels()), block);
    // A short silence first (plugins that settle or load in the background).
    for (int k = 0; k < (int) (0.2 * fs / block); ++k)
    {
        buf.clear();
        plugin->processBlock (buf, midi);
    }
    const int latency = plugin->getLatencySamples();
    const int total = audio.numSamples(), nc = audio.numChannels();
    const int tail = latency + (int) (0.1 * fs);
    tools::AudioData out;
    out.sampleRate = fs;
    out.channels.assign (2, std::vector<float> ((std::size_t) (total + tail), 0.0f));
    for (int off = 0; off < total + tail; off += block)
    {
        const int n = juce::jmin (block, total + tail - off);
        buf.clear();
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < n; ++i)
            {
                const int s = off + i;
                buf.setSample (c, i, s < total ? audio.channels[(std::size_t) juce::jmin (c, nc - 1)][(std::size_t) s] : 0.0f);
            }
        juce::AudioBuffer<float> view (buf.getArrayOfWritePointers(), buf.getNumChannels(), 0, n);
        plugin->processBlock (view, midi);
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < n; ++i)
                out.channels[(std::size_t) c][(std::size_t) (off + i)] = buf.getSample (c, i);
    }
    plugin->releaseResources();
    // Compensate the reported latency (the comparison script also aligns by cross-correlation).
    for (auto& ch : out.channels)
    {
        ch.erase (ch.begin(), ch.begin() + juce::jmin (latency, (int) ch.size()));
        ch.resize ((std::size_t) total);
    }
    std::string err;
    if (! tools::writeWavFloat32 (outPath.toStdString(), out, err))
    {
        std::fprintf (stderr, "%s\n", err.c_str());
        return 1;
    }
    if (reportPath.isNotEmpty())
    {
        std::ofstream f (reportPath.toStdString());
        f << "{\n  \"plugin\": \"" << jsonEscape (plugin->getName()) << "\",\n  \"latency\": " << latency << ",\n  \"parameters\": {";
        bool first = true;
        for (const auto& [name, value] : sets)
            if (auto* prm = findParameter (*plugin, name))
            {
                f << (first ? "\n" : ",\n") << "    \"" << jsonEscape (prm->getName (64)) << "\": \"" << jsonEscape (prm->getCurrentValueAsText()) << "\"";
                first = false;
            }
        for (const auto& [name, text] : setTexts)
            if (auto* prm = findParameter (*plugin, name))
            {
                f << (first ? "\n" : ",\n") << "    \"" << jsonEscape (prm->getName (64)) << "\": \"" << jsonEscape (prm->getCurrentValueAsText()) << "\"";
                first = false;
            }
        f << "\n  }\n}\n";
    }
    std::printf ("latency %d\n", latency);
    return 0;
}
