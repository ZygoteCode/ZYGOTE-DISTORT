#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "DSP/Engine/ZhiaEngine.h"
#include "Plugin/HarmonicAnalyzer.h"
#include "Plugin/ParameterLayout.h"
#include "Presets/PresetManager.h"

#include <array>
#include <atomic>
#include <memory>

namespace zygote::distort
{
/** Lock-free meter values published by the audio thread once per block and read by the GUI.
    Peaks are accumulated maxima (raised with compare-exchange, read-and-cleared by the GUI), the
    rest are latest values. */
struct MeterState
{
    std::array<std::atomic<float>, 2> inputPeak {}, outputPeak {};
    std::atomic<float> inLufsS { -120.0f }, outLufsS { -120.0f }, inLufsM { -120.0f }, outLufsM { -120.0f };
    std::atomic<float> crestIn {}, crestOut {}, correlation { 1.0f }, dcOut {};
    std::atomic<float> harmonicRatioDb { -120.0f }, generatedDb { -120.0f }, budgetReductionDb {}, budgetTrimDb {}, budgetRatioDb { -120.0f };
    std::array<std::atomic<float>, 4> conflictGainDb {}, conflictExcessDb {};
    std::array<std::atomic<float>, 4> moduleActivityDb {};
    std::atomic<float> transient {}, autoGainDb {}, exciterAdaptive { 1.0f };
    std::atomic<float> centroidHz {}, flatness {}, flux {};
    std::atomic<float> outTruePeak {};              // linear, raised per block, read-and-cleared by the GUI
    std::atomic<float> inLufsI { -120.0f }, outLufsI { -120.0f };
    // ZHIA perception: masking model and recognised source.
    std::atomic<bool> maskingOn { false };
    std::atomic<float> audibleDb { -120.0f }, maskedShare { -1.0f };
    std::array<std::atomic<float>, dsp::BarkBands::kBands> maskThresholdDb {}, maskReferenceDb {}, maskGeneratedDb {};
    std::atomic<int> source { -1 };
    std::atomic<float> sourceConfidence {};
    std::array<std::atomic<float>, dsp::SourceClassifier::kClasses> sourceProbability {};
    // Modulation: source values, morph position, sequencer step.
    std::atomic<bool> modActive { false };
    std::array<std::atomic<float>, (std::size_t) dsp::ModSource::Count> modValue {};
    std::atomic<float> morphPosition {};
    std::atomic<int> seqStep { -1 };
    std::atomic<int> latency { 0 }, numChannels { 2 };
    std::atomic<bool> fading { false };

    static void raise (std::atomic<float>& a, float v) noexcept
    {
        float current = a.load (std::memory_order_relaxed);
        while (v > current && ! a.compare_exchange_weak (current, v, std::memory_order_relaxed)) {}
    }
    static float take (std::atomic<float>& a) noexcept { return a.exchange (0.0f, std::memory_order_relaxed); }
};

/** Single-producer (audio thread) / single-consumer (GUI) ring of the stereo analysis taps:
    streams 0/1 input L/R, 2/3 output L/R, 4/5 generated L/R, 6/7 the analysis view (a band, a
    module's harmonics, or the output: see setAnalysisView). The writer never blocks: when the
    reader is behind, the oldest samples are overwritten. */
class TapRing
{
public:
    static constexpr int kSize = 1 << 15;
    static constexpr int kStreams = 8;

    // On the heap (about 0.8 MB): processors may be created on the stack (tests, some hosts).
    TapRing() : ring ((std::size_t) kStreams, std::vector<float> ((std::size_t) kSize, 0.0f)) {}

    void push (const std::array<const float*, kStreams>& src, int n) noexcept
    {
        int w = write.load (std::memory_order_relaxed);
        for (int i = 0; i < n; ++i)
        {
            for (int s = 0; s < kStreams; ++s)
                ring[(std::size_t) s][(std::size_t) w] = src[(std::size_t) s][i];
            w = (w + 1) & (kSize - 1);
        }
        write.store (w, std::memory_order_release);
    }

    /** Copies the latest n samples of every stream (n <= kSize / 2). */
    void readLatest (const std::array<float*, kStreams>& dst, int n) const noexcept
    {
        const int w = write.load (std::memory_order_acquire);
        for (int s = 0; s < kStreams; ++s)
        {
            int r = (w - n + kSize) & (kSize - 1);
            for (int i = 0; i < n; ++i)
            {
                dst[(std::size_t) s][i] = ring[(std::size_t) s][(std::size_t) r];
                r = (r + 1) & (kSize - 1);
            }
        }
    }

private:
    std::vector<std::vector<float>> ring;
    std::atomic<int> write { 0 };
};

/** ZYGOTE DISTORT audio processor (JUCE side): adapts host callbacks, parameters, state, meters
    and analysis taps to the JUCE-independent ZHIA engine. */
class ZygoteDistortProcessor final : public juce::AudioProcessor, private juce::Timer, private juce::ValueTree::Listener
{
public:
    ZygoteDistortProcessor();
    ~ZygoteDistortProcessor() override;

    void prepareToPlay (double sampleRate, int maximumExpectedSamplesPerBlock) override;
    void setNonRealtime (bool isNonRealtime) noexcept override;
    void releaseResources() override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;
    using AudioProcessor::processBlockBypassed;

    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "ZYGOTE DISTORT"; }
    bool acceptsMidi() const override { return true; } // modulation: gate, velocity, note, retrigger
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;
    juce::AudioProcessorParameter* getBypassParameter() const override;

    juce::AudioProcessorValueTreeState& getValueTreeState() noexcept { return state; }
    juce::UndoManager& getUndoManager() noexcept { return undoManager; }
    const MeterState& getMeters() const noexcept { return meters; }
    MeterState& getMetersForReading() noexcept { return meters; }
    const TapRing& getTaps() const noexcept { return taps; }
    double getCurrentSampleRate() const noexcept { return currentRate.load (std::memory_order_relaxed); }

    /** Routing order (four distinct modules) and Split lanes; message thread. Stored in the plugin
        state (undoable unless undoable = false) and in presets. */
    void setRouting (const std::array<dsp::ModuleId, dsp::kNumModules>& order, const std::array<int, dsp::kNumModules>& lanes,
                     bool undoable = true);
    std::array<dsp::ModuleId, dsp::kNumModules> getOrder() const noexcept;
    std::array<int, dsp::kNumModules> getLanes() const noexcept;

    /** A/B/C comparison slots (message thread). Switching is one undo step and keeps the undo
        history; an empty slot starts as a copy of the current settings. The slots are also the
        snapshots of the A/B/C morph (the active slot is the live settings) and are saved with the
        session. */
    static constexpr int kNumSlots = 3;
    void selectAB (int slot);
    void copyABTo (int slot);
    int getActiveAB() const noexcept { return abActive; }
    bool hasABSlot (int slot) const noexcept;

    /** Analysis view of the spectrum (streams 6/7 of the taps): the output, a band's signal or
        generated part, or one module's own harmonics; never changes what is heard. */
    void setAnalysisView (dsp::ZhiaEngine::AnalysisKind kind, int band, int module) noexcept
    {
        engine->setAnalysisTarget (kind, band, module);
    }
    /** Starts new integrated loudness measurements. */
    void resetIntegratedLoudness() noexcept { engine->resetIntegratedLoudness(); }

    /** Current engine parameters as the audio thread sees them (message thread snapshot). */
    dsp::EngineParams snapshotParameters() const;

    presets::PresetManager& getPresetManager();
    HarmonicAnalyzer& getAnalyzer();

    /** User cabinet impulse response (message thread): reads the file (first channels mixed),
        resamples it to the current rate (windowed sinc), normalises it to 0 dB at 800 Hz and hands
        it to the engine; the path is stored in the plugin state. Returns false if unreadable. */
    bool loadCabinetIr (const juce::File& file);
    juce::String getCabinetIrName() const;

protected:
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;

private:
    juce::AudioProcessorEditor* createEditor() override;
    void runEngine (juce::AudioBuffer<float>& buffer, const juce::MidiBuffer& midi, bool forceBypass) noexcept;
    void publishMorphSnapshots();
    void publishMeters() noexcept;
    void timerCallback() override;
    void routingFromState();
    void applySnapshot (const juce::ValueTree& snapshot);
    juce::ValueTree captureSnapshot();
    void valueTreePropertyChanged (juce::ValueTree& tree, const juce::Identifier& property) override;
    void valueTreeRedirected (juce::ValueTree& tree) override;
    void submitCabinetIr();

    juce::UndoManager undoManager;
    juce::AudioProcessorValueTreeState state;
    params::ParameterReader reader;     // audio thread only
    params::ParameterReader guiReader;  // message thread only (snapshots)
    std::unique_ptr<dsp::ZhiaEngine> engine;
    dsp::EngineParams engineParams;
    MeterState meters;
    TapRing taps;
    std::array<std::vector<float>, TapRing::kStreams> tapBuf;
    std::atomic<std::uint32_t> orderCode { 0x1032 }, laneCode { 0x0C };
    std::atomic<double> currentRate { 48000.0 };
    juce::AudioParameterBool* bypassParameter = nullptr;
    std::unique_ptr<presets::PresetManager> presetManager;
    std::unique_ptr<HarmonicAnalyzer> analyzer;
    std::array<juce::ValueTree, kNumSlots> abSlots;
    int abActive = 0;
    std::vector<float> irSource;          // the loaded file, mono, at irSourceRate
    double irSourceRate = 0.0;
    std::vector<float> irAtRate;          // resampled to the engine rate (message thread)

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ZygoteDistortProcessor)
};

} // namespace zygote::distort
