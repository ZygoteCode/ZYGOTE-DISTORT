// Preset system and factory library (docs/MEASUREMENT_PROTOCOL.md, presets section).
#include "Plugin/PluginProcessor.h"
#include "Presets/PresetManager.h"

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <map>
#include <set>

using zygote::distort::ZygoteDistortProcessor;
namespace presets = zygote::distort::presets;
namespace dsp = zygote::distort::dsp;

namespace
{
/** RAII temporary folder for user presets, so tests never touch the real Documents folder. */
struct TempPresetRoot
{
    juce::File dir = juce::File::getSpecialLocation (juce::File::tempDirectory)
                         .getChildFile ("zdist_preset_tests_" + juce::String::toHexString (juce::Random::getSystemRandom().nextInt64()));
    TempPresetRoot()
    {
        dir.createDirectory();
        presets::PresetManager::setRootDirectoryOverride (dir);
    }
    ~TempPresetRoot()
    {
        presets::PresetManager::setRootDirectoryOverride ({});
        dir.deleteRecursively();
    }
};

/** 2 s of mixed material: bass tone, drum-like hits and a high partial. */
juce::AudioBuffer<float> material (double fs)
{
    const int n = (int) (2.0 * fs);
    juce::AudioBuffer<float> b (2, n);
    juce::Random rng (5);
    for (int i = 0; i < n; ++i)
    {
        const double t = i / fs;
        double v = 0.2 * std::sin (2.0 * juce::MathConstants<double>::pi * 82.4 * t) + 0.05 * std::sin (2.0 * juce::MathConstants<double>::pi * 2400.0 * t);
        const double beat = std::fmod (t, 0.5);
        v += 0.4 * std::exp (-beat * 30.0) * std::sin (2.0 * juce::MathConstants<double>::pi * 60.0 * beat);
        if (std::fmod (t + 0.25, 1.0) < 0.1)
            v += 0.1 * (rng.nextFloat() * 2.0f - 1.0f);
        b.setSample (0, i, (float) v);
        b.setSample (1, i, (float) (0.9 * v));
    }
    return b;
}

double rmsDb (const juce::AudioBuffer<float>& b, int start)
{
    double s = 0.0;
    for (int c = 0; c < b.getNumChannels(); ++c)
        for (int i = start; i < b.getNumSamples(); ++i)
            s += (double) b.getSample (c, i) * b.getSample (c, i);
    return 10.0 * std::log10 (std::max (s / (b.getNumChannels() * (b.getNumSamples() - start)), 1e-20));
}
} // namespace

TEST_CASE ("User preset save and load restores parameters and routing", "[presets]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    TempPresetRoot root;
    ZygoteDistortProcessor p;
    auto& vts = p.getValueTreeState();
    auto set = [&] (const char* id, float v) { vts.getParameter (id)->setValueNotifyingHost (vts.getParameter (id)->convertTo0to1 (v)); };
    set ("distOn", 1.0f);
    set ("distDrive", 21.0f);
    set ("excAmount", 0.7f);
    const std::array<dsp::ModuleId, dsp::kNumModules> order { dsp::ModuleId::Exciter, dsp::ModuleId::Saturator, dsp::ModuleId::Distortion,
                                                              dsp::ModuleId::Driver };
    p.setRouting (order, { 1, 1, 0, 0 });
    auto& pm = p.getPresetManager();
    REQUIRE (pm.saveUser ("Test Preset", "User", "Integration test preset").wasOk());

    set ("distDrive", 0.0f);
    set ("excAmount", 0.1f);
    p.setRouting ({ dsp::ModuleId::Driver, dsp::ModuleId::Distortion, dsp::ModuleId::Saturator, dsp::ModuleId::Exciter }, { 0, 0, 1, 1 });
    pm.refresh();
    int found = -1;
    for (int k = 0; k < (int) pm.getPresets().size(); ++k)
        if (pm.getPresets()[(std::size_t) k].name == "Test Preset")
            found = k;
    REQUIRE (found >= 0);
    REQUIRE (pm.load (found));
    CHECK (std::abs (vts.getParameter ("distDrive")->convertFrom0to1 (vts.getParameter ("distDrive")->getValue()) - 21.0f) < 0.05f);
    CHECK (std::abs (vts.getParameter ("excAmount")->convertFrom0to1 (vts.getParameter ("excAmount")->getValue()) - 0.7f) < 0.01f);
    CHECK (p.getOrder() == order);
    CHECK (p.getLanes() == std::array<int, dsp::kNumModules> { 1, 1, 0, 0 });
}

TEST_CASE ("Every factory preset loads, has metadata and renders a sane level", "[presets]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    TempPresetRoot root;
    ZygoteDistortProcessor p;
    auto& pm = p.getPresetManager();
    pm.refresh();
    const auto& list = pm.getPresets();
    std::set<juce::String> names;
    std::map<juce::String, int> perCategory;
    int factory = 0;
    const double fs = 48000.0;
    const auto in = material (fs);
    const double inDb = rmsDb (in, (int) fs);
    for (int k = 0; k < (int) list.size(); ++k)
    {
        const auto& info = list[(std::size_t) k];
        if (! info.factory)
            continue;
        ++factory;
        INFO (info.name);
        CHECK (names.insert (info.category + "/" + info.name).second);
        CHECK (info.description.isNotEmpty());
        CHECK (info.intendedSource.isNotEmpty());
        CHECK (info.intendedResult.isNotEmpty());
        ++perCategory[info.category];
        REQUIRE (pm.load (k));
        // Render a short excerpt: finite, not silent, not unreasonably louder than the input.
        p.setPlayConfigDetails (2, 2, fs, 512);
        p.prepareToPlay (fs, 512);
        auto out = in;
        juce::MidiBuffer midi;
        for (int off = 0; off < out.getNumSamples(); off += 512)
        {
            juce::AudioBuffer<float> view (out.getArrayOfWritePointers(), 2, off, juce::jmin (512, out.getNumSamples() - off));
            p.processBlock (view, midi);
        }
        bool finite = true;
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < out.getNumSamples(); ++i)
                finite = finite && std::isfinite (out.getSample (c, i));
        REQUIRE (finite);
        const double outDb = rmsDb (out, (int) fs);
        CHECK (outDb > inDb - 30.0);
        CHECK (outDb < inDb + 12.0);
    }
    WARN ("factory presets: " << factory);
    // The factory library ships with the plugin (embedded): at least 250 presets in 10 categories.
    CHECK (factory >= 250);
    CHECK (perCategory.size() >= 10);
    for (const auto& [category, count] : perCategory)
        WARN (category << ": " << count);
}
