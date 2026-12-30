#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "DSP/Engine/ZhiaEngine.h"
#include "Plugin/Handover.h"
#include "Plugin/AssistService.h"
#include "Plugin/HarmonicAnalyzer.h"
#include "Plugin/InputCapture.h"
#include "Plugin/ParameterLayout.h"
#include "Presets/PresetManager.h"

#include <array>
#include <atomic>
#include <limits>
#include <memory>
#include <optional>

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

    // Clean Chords: recognised notes (frequency, stream, share of the energy) and trust; ADAPT gain.
    std::atomic<bool> chordsOn { false };
    std::atomic<int> chordNotes { 0 };
    std::array<std::atomic<float>, dsp::ChordSplitter::kMaxNotes> chordHz {}, chordEnergy {};
    std::array<std::atomic<int>, dsp::ChordSplitter::kMaxNotes> chordStream {};
    std::atomic<float> chordTrust {}, adaptDb {};
    // Generated level over the last seconds of signal (not a number before any): stored in presets.
    std::atomic<double> generatedLongDb { std::numeric_limits<double>::quiet_NaN() };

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

    /** ADAPT (message thread): while it is on, every loaded preset is set to distort the signal
        playing now as much as it distorted the material it was made on. */
    enum class AdaptState
    {
        Off,
        NoTarget,   // the current setting has no known amount (no preset, or one without calibration)
        Hearing,    // waiting for a few seconds of signal
        Measuring,
        Done,
        NotPossible // this preset cannot do on this signal what it did on its own
    };
    void setAdaptEnabled (bool on);
    [[nodiscard]] bool isAdaptEnabled() const { return (bool) state.state.getProperty ("adaptOn", false); }
    void readapt(); // once more, on what is playing now
    [[nodiscard]] AdaptState getAdaptState() const noexcept { return adaptState; }

    /** LISTEN (message thread). The proposals are heard through audition(), which replaces the
        settings the audio thread uses without touching a parameter; keep() writes the chosen one
        as a single undo step. */
    InputCapture& getCapture() noexcept { return capture; }
    AssistService& getAssist();
    [[nodiscard]] dsp::assist::Setting currentSetting() const;
    void audition (const dsp::assist::Setting* setting); // nullptr: back to the plug-in's own settings
    [[nodiscard]] bool isAuditioning() const noexcept { return auditioned.get() != nullptr; }
    void keep (const dsp::assist::Proposal& proposal);
    /** Plays an excerpt over and over in place of the input (nullptr: the input again). */
    void setLoop (std::shared_ptr<const dsp::assist::Excerpt> excerpt);
    [[nodiscard]] bool isLooping() const noexcept { return looped.get() != nullptr; }
    /** The learned taste, shared by every instance through Documents/ZYGOTE DISTORT/taste.json. */
    dsp::assist::TasteModel& getTaste();
    void saveTaste();

    /** Message-thread work of the timer: latency, graph copies of Clean Chords, ADAPT (public for
        the tests, which have no message loop). */
    void serviceNow() { timerCallback(); }

protected:
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;

private:
    juce::AudioProcessorEditor* createEditor() override;
    void runEngine (juce::AudioBuffer<float>& buffer, const juce::MidiBuffer& midi, bool forceBypass) noexcept;
    void publishMorphSnapshots();
    void publishMeters (int numSamples) noexcept;
    void timerCallback() override;
    void routingFromState();
    void applySnapshot (const juce::ValueTree& snapshot);
    juce::ValueTree captureSnapshot();
    void valueTreePropertyChanged (juce::ValueTree& tree, const juce::Identifier& property) override;
    void valueTreeRedirected (juce::ValueTree& tree) override;
    void submitCabinetIr();
    void presetApplied (const presets::PresetInfo& info);
    void beginAdapt();
    void setPlain (const char* id, float value);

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

    InputCapture capture;
    std::unique_ptr<AssistService> assist;
    AdaptState adaptState = AdaptState::Off;
    std::optional<dsp::assist::TasteModel> taste;
    struct Override
    {
        dsp::EngineParams params;
        std::vector<float> values;
    };
    Handover<Override> auditioned;             // LISTEN: the setting that is heard instead of the parameters
    Handover<dsp::assist::Excerpt> looped;     // LISTEN: the take that is heard instead of the input
    std::size_t loopPosition = 0;         // audio thread
    double longGenerated = 0.0, longReference = 0.0; // audio thread
    std::atomic<bool> restartLong { false };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ZygoteDistortProcessor)
};

} // namespace zygote::distort
