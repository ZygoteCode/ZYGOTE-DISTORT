// zdist_ui_snapshot - renders the plugin editor off-screen to a PNG after processing synthetic
// material (bass tone, drum-like hits, a little noise), so the interface can be reviewed without
// a host.
//
//   zdist_ui_snapshot <out.png> [width height [page [subpage [preset name]]]]
//   page: distortion | driver | exciter | saturator | zhia | bands | eq | modcab | matrix | output | simple | guide

#include "DSP/Engine/ParamTable.h"
#include "Plugin/PluginEditor.h"
#include "Plugin/PluginProcessor.h"

#include <cmath>
#include <cstdio>
#include <string>

int main (int argc, char** argv)
{
    using zygote::distort::ZygoteDistortEditor;
    if (argc < 2)
    {
        std::printf ("usage: zdist_ui_snapshot <out.png> [width height [page [subpage [preset name]]]]\n");
        return 2;
    }
    const juce::File out (juce::File::getCurrentWorkingDirectory().getChildFile (argv[1]));
    const int width = argc >= 4 ? std::atoi (argv[2]) : 1200;
    const int height = argc >= 4 ? std::atoi (argv[3]) : 820;
    const juce::String pageName = argc >= 5 ? juce::String (argv[4]).toLowerCase() : juce::String ("saturator");
    const int subPage = argc >= 6 ? std::atoi (argv[5]) : 0;
    const juce::String presetName = argc >= 7 ? juce::String (argv[6]) : juce::String();

    juce::ScopedJuceInitialiser_GUI juceInit;
    zygote::distort::ZygoteDistortProcessor processor;
    auto set = [&processor] (const char* pid, float v) {
        if (auto* p = processor.getValueTreeState().getParameter (pid))
            p->setValueNotifyingHost (p->convertTo0to1 (v));
    };
    // A typical drum-bus style setting: driver into saturator, a little excitation, ZHIA adaptive.
    set ("drvOn", 1.0f);
    set ("drvDrive", 9.0f);
    set ("satOn", 1.0f);
    set ("satDrive", 10.0f);
    set ("excOn", 1.0f);
    set ("excAmount", 0.35f);
    set ("intelligence", 2.0f);
    set ("budgetOn", 1.0f);
    set ("budget", -24.0f);
    set ("conflictMode", 2.0f);
    set ("transientMode", 2.0f);
    set ("autoGain", 1.0f);
    if (presetName.isNotEmpty())
    {
        auto& pm = processor.getPresetManager();
        pm.refresh();
        bool found = false;
        for (int k = 0; k < (int) pm.getPresets().size() && ! found; ++k)
            if (pm.getPresets()[(std::size_t) k].name == presetName)
                found = pm.load (k);
        if (! found)
        {
            std::printf ("preset '%s' not found\n", presetName.toRawUTF8());
            return 1;
        }
    }
    const double fs = 48000.0;
    const int block = 480; // 10 ms
    processor.setPlayConfigDetails (2, 2, fs, block);
    processor.prepareToPlay (fs, block);

    std::unique_ptr<juce::AudioProcessorEditor> editorBase (processor.createEditorAndMakeActive());
    auto* editor = dynamic_cast<ZygoteDistortEditor*> (editorBase.get());
    if (editor == nullptr)
        return 1;
    editor->setSize (width, height);
    static const char* const names[] = { "distortion", "driver", "exciter", "saturator", "zhia", "bands", "eq", "modcab", "matrix", "output" };
    static_assert (sizeof (names) / sizeof (names[0]) == (std::size_t) ZygoteDistortEditor::Page::Count);
    for (int k = 0; k < (int) ZygoteDistortEditor::Page::Count; ++k)
        if (pageName == names[k])
            editor->showPage ((ZygoteDistortEditor::Page) k);
    editor->showSubPage (subPage);
    if (pageName == "simple")
        editor->setSimpleMode (true);
    if (pageName == "scope" || pageName == "transfer")
        editor->setPanelMode (pageName == "scope" ? 1 : 2);
    if (pageName == "matrix")
    {
        // Something moving: LFO 1 on the saturator drive, the sequencer on the exciter amount.
        auto choice = [&set] (const char* pid, const char* name) {
            const auto& spec = zygote::distort::dsp::paramTable()[(std::size_t) zygote::distort::dsp::findParam (pid)];
            for (std::size_t k = 0; k < spec.choices.size(); ++k)
                if (spec.choices[k] == name)
                    set (pid, (float) k);
        };
        choice ("mod1Source", "LFO 1");
        choice ("mod1Dest", "satDrive");
        set ("mod1Amount", 0.3f);
        choice ("mod2Source", "Sequencer");
        choice ("mod2Dest", "excAmount");
        set ("mod2Amount", 0.4f);
        set ("lfoRate", 2.0f);
        for (int k = 1; k <= 16; ++k)
            set (("seq" + std::to_string (k)).c_str(), (float) std::sin (k * 0.9));
        set ("seqSteps", 12.0f);
    }

    juce::AudioBuffer<float> buffer (2, block);
    juce::MidiBuffer midi;
    juce::Random rng (42);
    double phase = 0.0;
    const int totalBlocks = 500;
    for (int b = 0; b < totalBlocks; ++b)
    {
        for (int i = 0; i < block; ++i)
        {
            const double t = (b * block + i) / fs;
            phase += 2.0 * juce::MathConstants<double>::pi * 55.0 / fs;
            double v = 0.0;
            for (int k = 1; k < 12; ++k)
                v += std::sin (k * phase) / (k * k);
            v *= 0.25;
            const double beat = std::fmod (t, 0.5);
            v += 0.6 * std::exp (-beat * 30.0) * std::sin (2.0 * juce::MathConstants<double>::pi * 60.0 * beat); // kick-like
            const double snare = std::fmod (t + 0.25, 1.0);
            if (snare < 0.12)
                v += 0.3 * std::exp (-snare * 25.0) * (rng.nextFloat() * 2.0f - 1.0f);
            v += 0.0005 * (rng.nextFloat() * 2.0f - 1.0f);
            buffer.setSample (0, i, (float) v);
            buffer.setSample (1, i, (float) (v * 0.95));
        }
        processor.processBlock (buffer, midi);
        if (b % 2 == 0)
            editor->refreshFromProcessor();
    }
    // Wait for the background harmonic measurement of these settings.
    for (int k = 0; k < 16; ++k)
        editor->refreshFromProcessor();
    zygote::distort::HarmonicResult result;
    for (int k = 0; k < 600 && ! processor.getAnalyzer().getResult (result); ++k) // up to 30 s (16x circuits on a busy machine)
        juce::Thread::sleep (50);
    editor->refreshFromProcessor();

    if (pageName == "guide")
        editor->openGuide();
    const auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f);
    out.deleteFile();
    juce::FileOutputStream stream (out);
    juce::PNGImageFormat png;
    if (! stream.openedOk() || ! png.writeImageToStream (image, stream))
        return 1;
    std::printf ("wrote %s (%dx%d)\n", out.getFullPathName().toRawUTF8(), image.getWidth(), image.getHeight());
    editorBase.reset();
    return 0;
}
