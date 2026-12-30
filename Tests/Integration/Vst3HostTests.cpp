// Loads the BUILT ZYGOTE DISTORT.vst3 through JUCE's VST3 hosting code (Steinberg interfaces), as
// a host would: identity, latency, parameters, bypass, processing at several rates, state.
#include <juce_audio_processors/juce_audio_processors.h>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#ifndef ZYGOTE_VST3_PATH
 #error "ZYGOTE_VST3_PATH must point to the built .vst3 bundle"
#endif

namespace
{
std::unique_ptr<juce::AudioPluginInstance> loadPlugin (double fs, int block)
{
    juce::VST3PluginFormat format;
    juce::OwnedArray<juce::PluginDescription> types;
    format.findAllTypesForFile (types, ZYGOTE_VST3_PATH);
    REQUIRE (types.size() == 1);
    juce::String error;
    auto instance = format.createInstanceFromDescription (*types[0], fs, block, error);
    INFO ("error: " << error);
    REQUIRE (instance != nullptr);
    return instance;
}
} // namespace

TEST_CASE ("The built VST3 is discovered with the right identity", "[vst3]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    juce::VST3PluginFormat format;
    juce::OwnedArray<juce::PluginDescription> types;
    format.findAllTypesForFile (types, ZYGOTE_VST3_PATH);
    REQUIRE (types.size() == 1);
    CHECK (types[0]->name == "ZYGOTE DISTORT");
    CHECK (types[0]->manufacturerName == "ZygoteCode");
    CHECK (types[0]->category.containsIgnoreCase ("Distortion"));
    CHECK_FALSE (types[0]->isInstrument);
}

TEST_CASE ("The built VST3 processes audio in a VST3 host", "[vst3]")
{
    const double fs = GENERATE (44100.0, 48000.0, 96000.0, 192000.0);
    juce::ScopedJuceInitialiser_GUI juce;
    auto plugin = loadPlugin (fs, 512);
    plugin->enableAllBuses();
    plugin->setPlayConfigDetails (2, 2, fs, 512);
    plugin->prepareToPlay (fs, 512);

    CHECK (plugin->getLatencySamples() > 0);
    CHECK (plugin->getParameters().size() >= 200);
    // Only the plug-in's own parameters: JUCE's wrapper can add 2080 "MIDI CC" ones that do nothing here.
    int fake = 0;
    for (auto* q : plugin->getParameters())
        fake += q->getName (64).startsWith ("MIDI CC") ? 1 : 0;
    CHECK (fake == 0);
    CHECK (plugin->getParameters().size() < 500);
    CHECK (plugin->getBypassParameter() != nullptr);

    juce::AudioBuffer<float> buffer (2, 512);
    juce::MidiBuffer midi;
    juce::Random rng (3);
    bool changed = false;
    for (int b = 0; b < (int) (fs / 512.0); ++b)
    {
        juce::AudioBuffer<float> input (2, 512);
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < 512; ++i)
                input.setSample (c, i, 0.5f * (rng.nextFloat() * 2.0f - 1.0f));
        buffer.makeCopyOf (input);
        plugin->processBlock (buffer, midi);
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < 512; ++i)
            {
                REQUIRE (std::isfinite (buffer.getSample (c, i)));
                changed = changed || buffer.getSample (c, i) != input.getSample (c, i);
            }
    }
    CHECK (changed); // the default saturator drives loud noise
    plugin->releaseResources();
}

TEST_CASE ("Plugin state survives a host save / load cycle", "[vst3]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    auto a = loadPlugin (48000.0, 256);
    auto b = loadPlugin (48000.0, 256);
    juce::AudioProcessorParameter* drive = nullptr;
    for (auto* p : a->getParameters())
        if (p->getName (64) == "Saturator Drive")
            drive = p;
    REQUIRE (drive != nullptr);
    drive->setValueNotifyingHost (0.25f);

    juce::MemoryBlock state;
    a->getStateInformation (state);
    b->setStateInformation (state.getData(), (int) state.getSize());
    bool checked = false;
    for (auto* p : b->getParameters())
        if (p->getName (64) == "Saturator Drive")
        {
            CHECK (std::abs (p->getValue() - 0.25f) < 1.0e-3f);
            checked = true;
        }
    CHECK (checked);
}
