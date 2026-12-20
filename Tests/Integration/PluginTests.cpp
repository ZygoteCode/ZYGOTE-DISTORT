// Plugin integration tests (JUCE side): layouts, parameters, state, routing, bypass, latency,
// block-size and sample-rate behaviour of the complete processor.
#include "DSP/Engine/ParamTable.h"
#include "Plugin/ParameterLayout.h"
#include "Plugin/PluginProcessor.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <cmath>
#include <set>

using zygote::distort::ZygoteDistortProcessor;
namespace dsp = zygote::distort::dsp;

namespace
{
juce::AudioBuffer<float> makeMaterial (int channels, int samples, double fs, juce::uint32 seed)
{
    juce::AudioBuffer<float> b (channels, samples);
    juce::Random r ((juce::int64) seed);
    for (int i = 0; i < samples; ++i)
    {
        const double t = i / fs;
        double v = 0.3 * std::sin (2.0 * juce::MathConstants<double>::pi * 110.0 * t)
                   + 0.1 * std::sin (2.0 * juce::MathConstants<double>::pi * 1730.0 * t);
        v *= 0.6 + 0.4 * std::sin (2.0 * juce::MathConstants<double>::pi * 2.0 * t);
        for (int ch = 0; ch < channels; ++ch)
            b.setSample (ch, i, (float) (v + 0.02 * (r.nextFloat() * 2.0f - 1.0f)));
    }
    return b;
}

void setParam (ZygoteDistortProcessor& p, const char* id, float value)
{
    auto* param = p.getValueTreeState().getParameter (id);
    REQUIRE (param != nullptr);
    param->setValueNotifyingHost (param->convertTo0to1 (value));
}

juce::AudioBuffer<float> processInBlocks (ZygoteDistortProcessor& p, const juce::AudioBuffer<float>& in, int block)
{
    auto out = in;
    juce::MidiBuffer midi;
    for (int offset = 0; offset < in.getNumSamples(); offset += block)
    {
        const int n = juce::jmin (block, in.getNumSamples() - offset);
        juce::AudioBuffer<float> view (out.getArrayOfWritePointers(), out.getNumChannels(), offset, n);
        p.processBlock (view, midi);
    }
    return out;
}
} // namespace

TEST_CASE ("Processor supports mono and stereo, rejects mismatched layouts", "[plugin]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    ZygoteDistortProcessor p;
    // Main input, then the optional side-chain input bus.
    auto layout = [] (juce::AudioChannelSet in, juce::AudioChannelSet out, juce::AudioChannelSet sc) {
        juce::AudioProcessor::BusesLayout l;
        l.inputBuses.add (in);
        l.inputBuses.add (sc);
        l.outputBuses.add (out);
        return l;
    };
    using S = juce::AudioChannelSet;
    REQUIRE (p.checkBusesLayoutSupported (layout (S::stereo(), S::stereo(), S::disabled())));
    REQUIRE (p.checkBusesLayoutSupported (layout (S::mono(), S::mono(), S::disabled())));
    REQUIRE (p.checkBusesLayoutSupported (layout (S::stereo(), S::stereo(), S::stereo())));
    REQUIRE (p.checkBusesLayoutSupported (layout (S::stereo(), S::stereo(), S::mono())));
    REQUIRE_FALSE (p.checkBusesLayoutSupported (layout (S::mono(), S::stereo(), S::disabled())));
    REQUIRE_FALSE (p.checkBusesLayoutSupported (layout (S::stereo(), S::stereo(), S::create5point1())));
}

TEST_CASE ("Every table parameter is a host parameter with the right default", "[plugin]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    ZygoteDistortProcessor p;
    const auto& table = dsp::paramTable();
    REQUIRE ((int) p.getParameters().size() == (int) table.size());
    std::set<juce::String> names;
    for (const auto& spec : table)
    {
        auto* param = p.getValueTreeState().getParameter (spec.id);
        INFO (spec.id);
        REQUIRE (param != nullptr);
        CHECK (param->getName (64).isNotEmpty());
        CHECK (param->getName (64) == juce::String (spec.name));
        CHECK (names.insert (param->getName (64)).second); // unique names (hosts show names)
        const float def = param->convertFrom0to1 (param->getDefaultValue());
        CHECK (std::abs (def - spec.def) <= 1.0e-3f * std::max (1.0f, std::abs (spec.max - spec.min)));
        CHECK (param->isAutomatable());
    }
}

TEST_CASE ("State round trip keeps every parameter and the routing", "[plugin]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    ZygoteDistortProcessor a;
    setParam (a, "distOn", 1.0f);
    setParam (a, "distType", 7.0f);
    setParam (a, "distDrive", 17.5f);
    setParam (a, "bands", 3.0f);
    setParam (a, "xover1", 250.0f);
    setParam (a, "intelligence", 4.0f);
    setParam (a, "topology", 2.0f);
    const std::array<dsp::ModuleId, dsp::kNumModules> order { dsp::ModuleId::Saturator, dsp::ModuleId::Exciter, dsp::ModuleId::Driver,
                                                              dsp::ModuleId::Distortion };
    const std::array<int, dsp::kNumModules> lanes { 1, 0, 1, 0 };
    a.setRouting (order, lanes);

    juce::MemoryBlock state;
    a.getStateInformation (state);
    ZygoteDistortProcessor b;
    b.setStateInformation (state.getData(), (int) state.getSize());
    for (const auto& spec : dsp::paramTable())
    {
        INFO (spec.id);
        CHECK (a.getValueTreeState().getParameter (spec.id)->getValue() == b.getValueTreeState().getParameter (spec.id)->getValue());
    }
    CHECK (b.getOrder() == order);
    CHECK (b.getLanes() == lanes);
    const auto snap = b.snapshotParameters();
    CHECK (snap.distortion.common.enabled);
    CHECK (snap.bands == 3);
    CHECK (snap.topology == dsp::Topology::Split);
    CHECK (snap.order == order);
}

TEST_CASE ("Processing is finite, changes the signal and reports the engine latency", "[plugin]")
{
    const double fs = GENERATE (44100.0, 48000.0, 96000.0);
    juce::ScopedJuceInitialiser_GUI juce;
    ZygoteDistortProcessor p;
    setParam (p, "satDrive", 18.0f);
    p.setPlayConfigDetails (2, 2, fs, 512);
    p.prepareToPlay (fs, 512);
    const auto in = makeMaterial (2, (int) fs, fs, 1);
    const auto out = processInBlocks (p, in, 512);
    bool changed = false;
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < out.getNumSamples(); ++i)
        {
            REQUIRE (std::isfinite (out.getSample (c, i)));
            changed = changed || std::abs (out.getSample (c, i) - in.getSample (c, i)) > 1.0e-4f;
        }
    CHECK (changed);
    CHECK (p.getLatencySamples() == p.getMeters().latency.load());
    CHECK (p.getLatencySamples() >= 1);
}

TEST_CASE ("Output does not depend on the host block size", "[plugin]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    const double fs = 48000.0;
    const auto in = makeMaterial (2, 24000, fs, 7);
    std::vector<juce::AudioBuffer<float>> outs;
    for (int block : { 512, 64, 333 })
    {
        ZygoteDistortProcessor p;
        setParam (p, "drvOn", 1.0f);
        setParam (p, "excOn", 1.0f);
        setParam (p, "intelligence", 2.0f);
        setParam (p, "budgetOn", 1.0f);
        p.setPlayConfigDetails (2, 2, fs, 512);
        p.prepareToPlay (fs, 512);
        outs.push_back (processInBlocks (p, in, block));
    }
    for (std::size_t k = 1; k < outs.size(); ++k)
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < in.getNumSamples(); ++i)
                REQUIRE (outs[k].getSample (c, i) == outs[0].getSample (c, i));
}

TEST_CASE ("Bypass outputs the input delayed by the reported latency", "[plugin]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    const double fs = 48000.0;
    ZygoteDistortProcessor p;
    setParam (p, "satDrive", 24.0f);
    setParam (p, "bypass", 1.0f);
    p.setPlayConfigDetails (2, 2, fs, 256);
    p.prepareToPlay (fs, 256);
    const auto in = makeMaterial (2, 48000, fs, 3);
    const auto out = processInBlocks (p, in, 256);
    const int latency = p.getLatencySamples();
    REQUIRE (latency > 0);
    double err = 0.0;
    for (int c = 0; c < 2; ++c)
        for (int i = 24000; i < in.getNumSamples(); ++i)
            err = std::max (err, (double) std::abs (out.getSample (c, i) - in.getSample (c, i - latency)));
    CHECK (err < 1.0e-6);
}

TEST_CASE ("Mono processing works", "[plugin]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    ZygoteDistortProcessor p;
    juce::AudioProcessor::BusesLayout mono;
    mono.inputBuses.add (juce::AudioChannelSet::mono());
    mono.inputBuses.add (juce::AudioChannelSet::disabled()); // side-chain
    mono.outputBuses.add (juce::AudioChannelSet::mono());
    REQUIRE (p.setBusesLayout (mono));
    p.setPlayConfigDetails (1, 1, 48000.0, 128);
    p.prepareToPlay (48000.0, 128);
    const auto in = makeMaterial (1, 9600, 48000.0, 5);
    const auto out = processInBlocks (p, in, 128);
    for (int i = 0; i < out.getNumSamples(); ++i)
        REQUIRE (std::isfinite (out.getSample (0, i)));
}

TEST_CASE ("Structural changes update the latency reported to the host", "[plugin]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    const double fs = 48000.0;
    ZygoteDistortProcessor p;
    p.setPlayConfigDetails (2, 2, fs, 256);
    p.prepareToPlay (fs, 256);
    const auto in = makeMaterial (2, 4800, fs, 9);
    processInBlocks (p, in, 256);
    const int before = p.getMeters().latency.load();
    setParam (p, "satOs", 6.0f); // 32x
    processInBlocks (p, in, 256);
    const int after = p.getMeters().latency.load();
    CHECK (after != before);
}

TEST_CASE ("Routing changes are undoable", "[plugin]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    ZygoteDistortProcessor p;
    const auto original = p.getOrder();
    const std::array<dsp::ModuleId, dsp::kNumModules> swapped { dsp::ModuleId::Exciter, dsp::ModuleId::Saturator, dsp::ModuleId::Driver,
                                                                dsp::ModuleId::Distortion };
    p.getUndoManager().beginNewTransaction();
    p.setRouting (swapped, { 1, 0, 1, 0 });
    REQUIRE (p.getOrder() == swapped);
    REQUIRE (p.getUndoManager().canUndo());
    p.getUndoManager().undo();
    CHECK (p.getOrder() == original);
    p.getUndoManager().redo();
    CHECK (p.getOrder() == swapped);
    CHECK (p.getLanes() == std::array<int, dsp::kNumModules> { 1, 0, 1, 0 });
}

TEST_CASE ("A/B/C slots switch every setting and keep the undo history", "[plugin]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    ZygoteDistortProcessor p;
    auto value = [&] (const char* id) {
        auto* prm = p.getValueTreeState().getParameter (id);
        return prm->convertFrom0to1 (prm->getValue());
    };
    setParam (p, "satDrive", 3.0f);
    p.getUndoManager().beginNewTransaction();
    p.selectAB (1); // empty slot: starts as a copy
    CHECK (std::abs (value ("satDrive") - 3.0f) < 0.01f);
    setParam (p, "satDrive", 20.0f);
    p.setRouting ({ dsp::ModuleId::Saturator, dsp::ModuleId::Driver, dsp::ModuleId::Distortion, dsp::ModuleId::Exciter }, { 0, 0, 0, 0 });
    p.selectAB (0);
    CHECK (std::abs (value ("satDrive") - 3.0f) < 0.01f);
    CHECK (p.getOrder()[0] == dsp::ModuleId::Driver);
    p.selectAB (1);
    CHECK (std::abs (value ("satDrive") - 20.0f) < 0.01f);
    CHECK (p.getOrder()[0] == dsp::ModuleId::Saturator);
    p.selectAB (2);
    CHECK (std::abs (value ("satDrive") - 20.0f) < 0.01f); // C starts from B
    CHECK (p.getActiveAB() == 2);
    CHECK (p.getUndoManager().canUndo()); // switching never clears the history
    p.copyABTo (0);
    p.selectAB (0);
    CHECK (std::abs (value ("satDrive") - 20.0f) < 0.01f);
}

TEST_CASE ("Analyzer variants: ZHIA actions are removed only where they can act", "[plugin]")
{
    dsp::EngineParams e;
    e.zhia.intelligence = dsp::IntelligenceMode::Assisted;
    CHECK_FALSE (zygote::distort::HarmonicAnalyzer::zhiaCanAct (e));
    e.zhia.intelligence = dsp::IntelligenceMode::Adaptive;
    e.zhia.budgetEnabled = true;
    CHECK (zygote::distort::HarmonicAnalyzer::zhiaCanAct (e));
    const auto plain = zygote::distort::HarmonicAnalyzer::withoutZhia (e);
    CHECK (plain.zhia.intelligence == dsp::IntelligenceMode::Manual);
    CHECK (plain.zhia.conflict == dsp::ConflictMode::Off);
    CHECK_FALSE (zygote::distort::HarmonicAnalyzer::zhiaCanAct (plain));
}
