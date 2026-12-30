// ADAPT, LISTEN and Clean Chords in the plug-in: capture, preset adaptation, audition without
// touching parameters, one undo step, taste file.
#include "DSP/Engine/ParamTable.h"
#include "Plugin/ParameterLayout.h"
#include "Plugin/PluginProcessor.h"
#include "UI/ListenPanel.h"

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <memory>

using zygote::distort::InputCapture;
using zygote::distort::ZygoteDistortProcessor;
namespace dsp = zygote::distort::dsp;
namespace presets = zygote::distort::presets;

namespace
{
constexpr double kFs = 48000.0;

/** Points the preset manager (user presets, taste.json) to a folder of its own. */
struct TemporaryRoot
{
    TemporaryRoot() : folder (juce::File::createTempFile ("zdist_assist"))
    {
        folder.createDirectory();
        presets::PresetManager::setRootDirectoryOverride (folder);
    }
    ~TemporaryRoot()
    {
        presets::PresetManager::setRootDirectoryOverride ({});
        folder.deleteRecursively();
    }
    juce::File folder;
};

void play (ZygoteDistortProcessor& p, double seconds, double amp, juce::AudioBuffer<float>* last = nullptr)
{
    static double t = 0.0;
    juce::AudioBuffer<float> b (2, 480);
    juce::MidiBuffer midi;
    for (int k = 0; k < (int) (seconds * 100.0); ++k)
    {
        for (int i = 0; i < 480; ++i, t += 1.0 / kFs)
        {
            double v = 0.0;
            for (int h = 1; h <= 12; ++h)
                v += std::sin (2.0 * juce::MathConstants<double>::pi * 146.83 * h * t) / h;
            const auto s = (float) (amp * v * (0.7 + 0.3 * std::sin (2.0 * juce::MathConstants<double>::pi * 2.5 * t)));
            b.setSample (0, i, s);
            b.setSample (1, i, s);
        }
        p.processBlock (b, midi);
    }
    if (last != nullptr)
        *last = b;
}

float value (ZygoteDistortProcessor& p, const char* id) { return p.getValueTreeState().getRawParameterValue (id)->load(); }

/** Waits for the end of a measurement: its thread has a low priority, on a busy machine it takes a while. */
ZygoteDistortProcessor::AdaptState measured (ZygoteDistortProcessor& p)
{
    for (int k = 0; k < 4000 && p.getAdaptState() == ZygoteDistortProcessor::AdaptState::Measuring; ++k)
    {
        juce::Thread::sleep (50);
        p.serviceNow();
    }
    return p.getAdaptState();
}

int presetNamed (presets::PresetManager& pm, const juce::String& name)
{
    for (int k = 0; k < (int) pm.getPresets().size(); ++k)
        if (pm.getPresets()[(std::size_t) k].name == name)
            return k;
    return -1;
}
} // namespace

TEST_CASE ("The capture keeps the signal and skips the silence", "[plugin][assist]")
{
    InputCapture c;
    c.prepare (kFs);
    std::vector<float> loud (4800), quiet (4800, 0.0f);
    for (std::size_t i = 0; i < loud.size(); ++i)
        loud[i] = 0.2f * std::sin (0.05f * (float) i);
    const float* l[1] = { loud.data() };
    const float* q[1] = { quiet.data() };
    for (int k = 0; k < 10; ++k)
        c.push (l, 1, 4800);
    REQUIRE (c.isHearing());
    REQUIRE (std::abs (c.seconds() - 1.0) < 0.01);
    for (int k = 0; k < 50; ++k)
        c.push (q, 1, 4800);
    REQUIRE (! c.isHearing());
    REQUIRE (std::abs (c.seconds() - 1.25) < 0.01); // a quarter of a second of tail, then nothing
    c.restart();
    REQUIRE (c.seconds() == 0.0);
    for (int k = 0; k < 150; ++k)
        c.push (l, 1, 4800);
    REQUIRE (c.seconds() == InputCapture::kSeconds);
    const auto x = c.copy (2.0);
    REQUIRE (x.channels == 1);
    REQUIRE (x.size() == (int) (2.0 * kFs));
    REQUIRE (x.data[0].back() == loud.back());
    REQUIRE (x.data[0][x.data[0].size() - 4800] == loud.front());
}

TEST_CASE ("ADAPT sets every loaded preset to its own amount of distortion", "[plugin][assist][adapt]")
{
    TemporaryRoot root;
    ZygoteDistortProcessor p;
    p.setPlayConfigDetails (2, 2, kFs, 480);
    p.prepareToPlay (kFs, 480);
    auto& pm = p.getPresetManager();
    pm.refresh();
    REQUIRE (p.getAdaptState() == ZygoteDistortProcessor::AdaptState::Off);

    // Nothing has been played: it waits. Without a target there is nothing to do.
    p.setAdaptEnabled (true);
    REQUIRE (p.getAdaptState() == ZygoteDistortProcessor::AdaptState::NoTarget);
    const int index = presetNamed (pm, "Vocal Tape Glue");
    REQUIRE (index >= 0);
    REQUIRE (std::isfinite (pm.getPresets()[(std::size_t) index].generatedDb));
    REQUIRE (pm.load (index));
    REQUIRE (p.getAdaptState() == ZygoteDistortProcessor::AdaptState::Hearing);

    play (p, 3.0, 0.035); // a quiet recording
    p.serviceNow();
    REQUIRE (measured (p) == ZygoteDistortProcessor::AdaptState::Done);
    REQUIRE (value (p, "adapt") > 6.0f);
    const auto name = pm.getCurrentName();
    play (p, 4.0, 0.035);
    const double reached = p.getMeters().generatedLongDb.load(), target = pm.getPresets()[(std::size_t) index].generatedDb;
    INFO ("target " << target << " dB, reached " << reached << " dB with " << value (p, "adapt") << " dB");
    REQUIRE (std::abs (reached - target) < 2.0);
    REQUIRE (pm.getCurrentName() == name);

    p.setAdaptEnabled (false);
    REQUIRE (value (p, "adapt") == 0.0f);
    REQUIRE (value (p, "adaptTrim") == 0.0f);

    // The state of a session: the switch and the values come back, and nothing is measured again.
    p.setAdaptEnabled (true);
    REQUIRE (measured (p) == ZygoteDistortProcessor::AdaptState::Done);
    juce::MemoryBlock state;
    p.getStateInformation (state);
    ZygoteDistortProcessor q;
    q.setStateInformation (state.getData(), (int) state.getSize());
    REQUIRE (q.isAdaptEnabled());
    REQUIRE (q.getAdaptState() == ZygoteDistortProcessor::AdaptState::Done);
    REQUIRE (std::abs (value (q, "adapt") - value (p, "adapt")) < 1.0e-3f);
}

TEST_CASE ("Presets saved by the user remember their amount of distortion", "[plugin][assist][presets]")
{
    TemporaryRoot root;
    ZygoteDistortProcessor p;
    p.setPlayConfigDetails (2, 2, kFs, 480);
    p.prepareToPlay (kFs, 480);
    auto& pm = p.getPresetManager();
    REQUIRE (pm.saveUser ("Before Any Sound", "User", {}).wasOk());
    play (p, 2.0, 0.2);
    REQUIRE (pm.saveUser ("After Playing", "User", {}).wasOk());
    REQUIRE (std::isnan (pm.getPresets()[(std::size_t) presetNamed (pm, "Before Any Sound")].generatedDb));
    const double level = pm.getPresets()[(std::size_t) presetNamed (pm, "After Playing")].generatedDb;
    REQUIRE (std::abs (level - p.getMeters().generatedLongDb.load()) < 0.1);
}

TEST_CASE ("LISTEN: audition touches no parameter, keep is one undo step", "[plugin][assist][listen]")
{
    TemporaryRoot root;
    ZygoteDistortProcessor p;
    p.setPlayConfigDetails (2, 2, kFs, 480);
    p.prepareToPlay (kFs, 480);
    auto& vts = p.getValueTreeState();
    (void) vts.copyState();
    p.getUndoManager().clearUndoHistory();
    const auto before = p.currentSetting();

    dsp::assist::Proposal heavy;
    heavy.name = "Fuzz";
    heavy.setting = before;
    for (int r = 0; r < dsp::assist::recipeCount(); ++r)
        if (heavy.name == dsp::assist::recipeName (r))
            dsp::assist::applyRecipe (r, heavy.setting);
    heavy.setting.set ("distDrive", 24.0f);

    play (p, 1.2, 0.2); // whole periods of the level's swing (0.4 s): the 200 ms meter reads the same point
    const float plain = p.getMeters().generatedDb.load();
    p.audition (&heavy.setting);
    REQUIRE (p.isAuditioning());
    play (p, 1.2, 0.2);
    REQUIRE (p.getMeters().generatedDb.load() > plain + 6.0f); // it is heard
    REQUIRE (p.currentSetting().values == before.values);       // and nothing has changed
    p.audition (nullptr);
    play (p, 1.2, 0.2);
    REQUIRE (std::abs (p.getMeters().generatedDb.load() - plain) < 1.0f);

    p.keep (heavy);
    (void) vts.copyState(); // parameter changes reach the undo history (a timer does it in a host)
    REQUIRE (value (p, "distOn") == 1.0f);
    REQUIRE (value (p, "satOn") == 0.0f);
    REQUIRE (std::abs (value (p, "distDrive") - 24.0f) < 0.01f);
    REQUIRE (p.getPresetManager().getCurrentName() == "Fuzz (LISTEN)");
    REQUIRE (p.getUndoManager().undo());
    REQUIRE (value (p, "distOn") == 0.0f);
    REQUIRE (value (p, "satOn") == 1.0f);

    // The recorded take in place of the input: sound without any input signal.
    auto take = std::make_shared<dsp::assist::Excerpt> (p.getCapture().copy (1.0));
    REQUIRE (take->size() > 24000);
    p.setLoop (take);
    juce::AudioBuffer<float> out;
    play (p, 1.5, 0.0, &out);
    REQUIRE (out.getMagnitude (0, out.getNumSamples()) > 0.05f);
    p.setLoop (nullptr);
    play (p, 0.5, 0.0, &out);
    REQUIRE (out.getMagnitude (0, out.getNumSamples()) < 1.0e-3f);
}

TEST_CASE ("What the audio thread was given is freed two blocks after it has been replaced", "[plugin][assist]")
{
    zygote::distort::Handover<int> h;
    auto first = std::make_shared<const int> (1);
    std::weak_ptr<const int> alive = first;
    h.set (std::move (first));
    REQUIRE (*h.get() == 1);
    h.blockDone();
    h.blockDone();
    h.tidy();
    REQUIRE (! alive.expired()); // in use, however long
    h.set (std::make_shared<const int> (2));
    REQUIRE (*h.get() == 2);
    h.blockDone();
    h.tidy();
    REQUIRE (! alive.expired()); // the block that ends now may have started with it
    h.blockDone();
    h.tidy();
    REQUIRE (alive.expired());
    alive = std::shared_ptr<const int>();
    h.set (nullptr);
    REQUIRE (h.get() == nullptr);
}

TEST_CASE ("LISTEN panel: playing, answering, keeping, closing the window", "[plugin][assist][listen]")
{
    juce::ScopedJuceInitialiser_GUI gui;
    TemporaryRoot root;
    ZygoteDistortProcessor p;
    p.setPlayConfigDetails (2, 2, kFs, 480);
    p.prepareToPlay (kFs, 480);
    play (p, 0.5, 0.2);
    auto found = [&p] {
        zygote::distort::AssistService::Proposals r;
        for (int k : { 0, 9 })
        {
            dsp::assist::Proposal one;
            one.setting = p.currentSetting();
            dsp::assist::applyRecipe (k, one.setting);
            one.recipe = k;
            one.name = dsp::assist::recipeName (k);
            one.point[0] = (double) k;
            r.list.push_back (std::move (one));
        }
        r.current.ok = true;
        r.current.inLufs = r.current.outLufs = -20.0;
        return r;
    };
    {
        zygote::distort::ui::ListenPanel panel (p);
        panel.setSize (1000, 700);
        panel.open();
        panel.showResults (found());
        REQUIRE (panel.getStage() == zygote::distort::ui::ListenPanel::Stage::Ready);
        REQUIRE (p.isAuditioning());
        panel.play (2);
        panel.answer (1);  // "the second one"
        panel.answer (2);  // asked once per pair
        REQUIRE (p.getTaste().answers().size() == 1);
        REQUIRE (p.getTaste().answers()[0].better[0] == 9.0);
        REQUIRE (value (p, "satOn") == 1.0f); // still the plug-in's own setting
        p.setLoop (std::make_shared<dsp::assist::Excerpt> (p.getCapture().copy (0.4)));
    } // the plug-in window is closed with LISTEN open
    REQUIRE (! p.isAuditioning());
    REQUIRE (! p.isLooping());
}

TEST_CASE ("The learned taste is a file every instance shares", "[plugin][assist][taste]")
{
    TemporaryRoot root;
    ZygoteDistortProcessor a, b;
    REQUIRE (a.getTaste().answers().empty());
    a.getTaste().add ({ { 0.5, -1, 0, 0, 0 }, { 0.5, 1, 0, 0, 0 }, 2.0 });
    a.saveTaste();
    REQUIRE (b.getTaste().answers().size() == 1);
    REQUIRE (b.getTaste().liking ({ 0.5, -1, 0, 0, 0 }) > b.getTaste().liking ({ 0.5, 1, 0, 0, 0 }));
    // A damaged file is ignored, not fatal.
    REQUIRE (root.folder.getChildFile ("taste.json").replaceWithText ("{ \"answers\": [ { \"better\": [1, 2] }, 7, null ] "));
    REQUIRE (b.getTaste().answers().empty());
}

TEST_CASE ("A session of an older version: the newer parameters are at their defaults", "[plugin][chords][adapt]")
{
    ZygoteDistortProcessor a, b;
    auto set = [] (ZygoteDistortProcessor& p, const char* id, float v) {
        auto* q = p.getValueTreeState().getParameter (id);
        q->setValueNotifyingHost (q->convertTo0to1 (v));
    };
    set (a, "satDrive", 17.0f);
    juce::MemoryBlock state;
    a.getStateInformation (state);
    auto xml = juce::AudioProcessor::getXmlFromBinary (state.getData(), (int) state.getSize());
    REQUIRE (xml != nullptr);
    int removed = 0;
    for (const char* id : { "chordAmount", "chordMode", "chordFifths", "adapt", "adaptTrim" })
        if (auto* child = xml->getChildByAttribute ("id", id))
        {
            xml->removeChildElement (child, true);
            ++removed;
        }
    REQUIRE (removed == 5);
    juce::AudioProcessor::copyXmlToBinary (*xml, state);
    set (b, "chordAmount", 1.0f);
    set (b, "chordMode", 1.0f);
    set (b, "adapt", 9.0f);
    b.setStateInformation (state.getData(), (int) state.getSize());
    REQUIRE (std::abs (value (b, "satDrive") - 17.0f) < 0.01f);
    REQUIRE (value (b, "chordAmount") == 0.0f);
    REQUIRE (value (b, "chordMode") == 0.0f);
    REQUIRE (value (b, "adapt") == 0.0f);
}

TEST_CASE ("Clean Chords switched on in a running session starts without a re-prepare", "[plugin][chords]")
{
    ZygoteDistortProcessor p;
    p.setPlayConfigDetails (2, 2, kFs, 480);
    p.prepareToPlay (kFs, 480);
    play (p, 0.2, 0.2);
    REQUIRE (! p.getMeters().chordsOn.load());
    const int latency = p.getLatencySamples();
    auto* amount = p.getValueTreeState().getParameter ("chordAmount");
    amount->setValueNotifyingHost (1.0f);
    play (p, 0.05, 0.2);
    p.serviceNow(); // the timer allocates the graph copies
    play (p, 0.5, 0.2);
    REQUIRE (p.getMeters().chordsOn.load());
    REQUIRE (p.getMeters().chordNotes.load() >= 1);
    p.serviceNow();
    REQUIRE (p.getLatencySamples() == latency);
    auto* mode = p.getValueTreeState().getParameter ("chordMode");
    mode->setValueNotifyingHost (1.0f);
    play (p, 0.3, 0.2);
    p.serviceNow();
    REQUIRE (p.getLatencySamples() == latency + dsp::ChordSplitter::studioLookAhead (kFs));
}
