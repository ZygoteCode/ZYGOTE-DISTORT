#pragma once

#include "DSP/Engine/EngineParams.h"
#include "Plugin/HarmonicAnalyzer.h"
#include "UI/Theme.h"

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>

#include <array>
#include <functional>
#include <vector>

namespace zygote::distort::ui
{
/** Real-time spectra of the input, the output and the generated components (output minus the
    linear reference), from the audio thread's analysis taps. Hann window, 4096 points, log
    frequency axis, peak-decay ballistics. Only measured data is drawn. */
class SpectrumView final : public juce::Component
{
public:
    SpectrumView();
    /** Left/right of input, output and generated components: the latest kFftSize samples of each
        tap. Each curve is the mean power of the two channels, so components that exist only in
        the side signal (L = -R) are shown too. */
    void push (const std::array<const float*, 2>& in, const std::array<const float*, 2>& out,
               const std::array<const float*, 2>& gen, double sampleRate);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    bool keyPressed (const juce::KeyPress&) override;

    /** Parameter access for the draggable crossover lines and post-EQ handles. */
    void attach (juce::AudioProcessorValueTreeState& state) { vts = &state; }
    /** Shown in the corner: what the output curve carries (e.g. a module-harmonics monitor). */
    void setMonitorLabel (const juce::String& text) { monitorLabel = text; }
    void toggleFreeze();
    void togglePeakHold();
    void cycleZoom();

    static constexpr int kFftOrder = 12;
    static constexpr int kFftSize = 1 << kFftOrder;

private:
    void analyse (const std::array<const float*, 2>& x, std::vector<float>& displayDb);
    float freqToX (float hz, juce::Rectangle<float> r) const;
    float xToFreq (float x, juce::Rectangle<float> r) const;
    juce::Rectangle<float> plotArea() const;
    float plain (const char* id) const;
    void setPlain (const juce::String& id, float v);
    int handleAt (juce::Point<float> p) const; // 0..6 crossover, 10 / 11 post-EQ bell 1 / 2
    juce::Point<float> handlePos (int handle) const;

    juce::AudioProcessorValueTreeState* vts = nullptr;
    bool frozen = false, peakHold = false, showBands = true;
    int zoom = 0, dragHandle = -1;
    float fLo = 20.0f, fHi = 20000.0f;
    std::vector<float> inPk, outPk, genPk;
    std::array<juce::Rectangle<float>, 4> buttons {};
    juce::String monitorLabel;

    juce::dsp::FFT fft { kFftOrder };
    std::vector<float> window, work, power;
    std::vector<float> inDb, outDb, genDb;
    double rate = 48000.0;
};

/** Harmonic measurement of the current settings (HVE, background thread): bars for H2..H10
    relative to the fundamental of a -12 dBFS test tone, and THD, inharmonic energy, SMPTE-style IMD
    and the alias-dominated inharmonic energy of a 5 kHz tone. Two switchable views: with the
    settings as they are, or without ZHIA's automatic and dynamic actions. */
class HarmonicPanel final : public juce::Component
{
public:
    HarmonicPanel();
    void setResult (const HarmonicResult& r);
    void paint (juce::Graphics&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void setShowWithoutZhia (bool without);
    [[nodiscard]] bool isShowingWithoutZhia() const noexcept { return showWithout; }

private:
    void paintMap (juce::Graphics& g, juce::Rectangle<float> r);
    HarmonicResult result;
    bool showWithout = false, showMap = false;
    int mapLevel = 4, hoverRow = -1, hoverCol = -1;
    juce::Rectangle<float> toggleWith, toggleWithout, toggleMap, mapGrid;
};

/** Interactive view of the module graph: order, topology (serial / parallel / two lanes),
    enable and bypass state and measured activity of each module. Click a module to select it;
    the editor's arrow buttons move it and the lane button switches its lane. */
class RoutingGraph final : public juce::Component
{
public:
    struct State
    {
        dsp::Topology topology = dsp::Topology::Serial;
        std::array<dsp::ModuleId, dsp::kNumModules> order {};
        std::array<int, dsp::kNumModules> lanes {};
        std::array<bool, dsp::kNumModules> enabled {}, bypassed {};
        std::array<float, dsp::kNumModules> activityDb {};
        int bands = 1;
        int selected = 0;
    };

    std::function<void (int module)> onSelect;
    /** Drag and drop: module moved to position `index` of the order, in `lane` (0 A, 1 B). */
    std::function<void (int module, int index, int lane)> onMove;
    void setState (const State& s);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    bool keyPressed (const juce::KeyPress&) override;

private:
    juce::Rectangle<float> nodeBounds (int module) const;
    int dropIndex (float x, int module) const;
    State state;
    int dragModule = -1;
    bool dragging = false;
    juce::Point<float> dragPos;
    std::array<juce::Rectangle<float>, dsp::kNumModules> nodes {};
};

/** Explains what the automatic parts of ZHIA are doing right now, and shows the per-region
    build-up of generated components (excess over the threshold and the applied attenuation). */
class ZhiaStatusView final : public juce::Component
{
public:
    struct State
    {
        dsp::IntelligenceMode mode = dsp::IntelligenceMode::Assisted;
        bool budgetOn = false;
        float budgetDb = -20.0f, budgetRatioDb = -120.0f, budgetReductionDb = 0.0f, budgetTrimDb = 0.0f;
        dsp::ConflictMode conflict = dsp::ConflictMode::Monitor;
        float conflictThresholdDb = -12.0f;
        std::array<float, 4> excessDb {}, gainDb {};
        dsp::TransientMode transient = dsp::TransientMode::Off;
        float exciterAdaptive = 1.0f;          // adaptive part only (the budget is shown on its own line)
        dsp::BudgetProfile budgetProfile = dsp::BudgetProfile::Flat;
        bool exciterOn = false;
        float harmonicRatioDb = -120.0f;
        int source = -1;                       // recognised source (SourceClassifier), -1 none yet
        float sourceConfidence = 0.0f;
        bool maskingOn = false;
        float maskedShare = -1.0f, audibleDb = -120.0f;
        // Clean Chords: the notes heard now with the stream they are distorted in.
        struct ChordNote
        {
            float hz;
            int stream;
        };
        bool chordsOn = false;
        float chordTrust = 0.0f;
        std::vector<ChordNote> chord;
    };
    void setState (const State& s);
    void paint (juce::Graphics&) override;

private:
    State state;
};

/** One line of measured values: loudness in/out, crest factor, correlation, generated-energy
    ratio, budget reduction, auto gain, latency. */
class ReadoutStrip final : public juce::Component, public juce::SettableTooltipClient
{
public:
    struct State
    {
        float inLufs = -120.0f, outLufs = -120.0f, crestIn = 0.0f, crestOut = 0.0f, correlation = 1.0f;
        float harmonicRatioDb = -120.0f, budgetReductionDb = 0.0f, autoGainDb = 0.0f;
        bool autoGainOn = false;
        int latency = 0;
        double sampleRate = 48000.0;
        float centroidHz = 0.0f;
        float outTruePeakDb = -120.0f, inLufsI = -120.0f, outLufsI = -120.0f;
    };
    void setState (const State& s);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override
    {
        if (onResetIntegrated)
            onResetIntegrated();
    }
    /** Click on the readouts: restart the integrated loudness measurements. */
    std::function<void()> onResetIntegrated;

private:
    State state;
};

} // namespace zygote::distort::ui
