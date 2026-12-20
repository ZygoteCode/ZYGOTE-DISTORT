#pragma once

#include "DSP/Engine/EngineParams.h"
#include "Plugin/HarmonicAnalyzer.h"
#include "UI/Theme.h"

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

    static constexpr int kFftOrder = 12;
    static constexpr int kFftSize = 1 << kFftOrder;

private:
    void analyse (const std::array<const float*, 2>& x, std::vector<float>& displayDb);
    float freqToX (float hz, juce::Rectangle<float> r) const;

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
    void setShowWithoutZhia (bool without);
    [[nodiscard]] bool isShowingWithoutZhia() const noexcept { return showWithout; }

private:
    HarmonicResult result;
    bool showWithout = false;
    juce::Rectangle<float> toggleWith, toggleWithout;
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
    void setState (const State& s);
    void paint (juce::Graphics&) override;
    void mouseUp (const juce::MouseEvent&) override;

private:
    juce::Rectangle<float> nodeBounds (int module) const;
    State state;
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
    };
    void setState (const State& s);
    void paint (juce::Graphics&) override;

private:
    State state;
};

/** One line of measured values: loudness in/out, crest factor, correlation, generated-energy
    ratio, budget reduction, auto gain, latency. */
class ReadoutStrip final : public juce::Component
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
    };
    void setState (const State& s);
    void paint (juce::Graphics&) override;

private:
    State state;
};

} // namespace zygote::distort::ui
