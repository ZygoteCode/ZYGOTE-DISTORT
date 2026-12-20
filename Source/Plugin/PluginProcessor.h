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
    std::atomic<float> harmonicRatioDb { -120.0f }, budgetReductionDb {}, budgetTrimDb {}, budgetRatioDb { -120.0f };
    std::array<std::atomic<float>, 4> conflictGainDb {}, conflictExcessDb {};
    std::array<std::atomic<float>, 4> moduleActivityDb {};
    std::atomic<float> transient {}, autoGainDb {}, exciterAdaptive { 1.0f };
    std::atomic<float> centroidHz {}, flatness {}, flux {};
    std::atomic<int> latency { 0 }, numChannels { 2 };
    std::atomic<bool> fading { false };

    static void raise (std::atomic<float>& a, float v) noexcept
    {
        float current = a.load (std::memory_order_relaxed);
        while (v > current && ! a.compare_exchange_weak (current, v, std::memory_order_relaxed)) {}
    }
    static float take (std::atomic<float>& a) noexcept { return a.exchange (0.0f, std::memory_order_relaxed); }
};

/** Single-producer (audio thread) / single-consumer (GUI) ring of the three mono analysis taps.
    The writer never blocks: when the reader is behind, the oldest samples are overwritten. */
class TapRing
{
public:
    static constexpr int kSize = 1 << 15;

    void push (const float* in, const float* out, const float* gen, int n) noexcept
    {
        int w = write.load (std::memory_order_relaxed);
        for (int i = 0; i < n; ++i)
        {
            ringIn[(std::size_t) w] = in[i];
            ringOut[(std::size_t) w] = out[i];
            ringGen[(std::size_t) w] = gen[i];
            w = (w + 1) & (kSize - 1);
        }
        write.store (w, std::memory_order_release);
    }

    /** Copies the latest n samples of each tap (n <= kSize / 2). */
    void readLatest (float* in, float* out, float* gen, int n) const noexcept
    {
        const int w = write.load (std::memory_order_acquire);
        int r = (w - n + kSize) & (kSize - 1);
        for (int i = 0; i < n; ++i)
        {
            in[i] = ringIn[(std::size_t) r];
            out[i] = ringOut[(std::size_t) r];
            gen[i] = ringGen[(std::size_t) r];
            r = (r + 1) & (kSize - 1);
        }
    }

private:
    std::array<float, kSize> ringIn {}, ringOut {}, ringGen {};
    std::atomic<int> write { 0 };
};

/** ZYGOTE DISTORT audio processor (JUCE side): adapts host callbacks, parameters, state, meters
    and analysis taps to the JUCE-independent ZHIA engine. */
class ZygoteDistortProcessor final : public juce::AudioProcessor, private juce::Timer
{
public:
    ZygoteDistortProcessor();
    ~ZygoteDistortProcessor() override;

    void prepareToPlay (double sampleRate, int maximumExpectedSamplesPerBlock) override;
    void releaseResources() override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;
    using AudioProcessor::processBlockBypassed;

    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "ZYGOTE DISTORT"; }
    bool acceptsMidi() const override { return false; }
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

    /** Routing order (four distinct modules) and Split lanes; message thread. Also stored in the
        plugin state and in presets. */
    void setRouting (const std::array<dsp::ModuleId, dsp::kNumModules>& order, const std::array<int, dsp::kNumModules>& lanes);
    std::array<dsp::ModuleId, dsp::kNumModules> getOrder() const noexcept;
    std::array<int, dsp::kNumModules> getLanes() const noexcept;

    /** A/B comparison slots (message thread). */
    void selectAB (int slot);
    void copyABToOther();
    int getActiveAB() const noexcept { return abActive; }

    /** Current engine parameters as the audio thread sees them (message thread snapshot). */
    dsp::EngineParams snapshotParameters() const;

    presets::PresetManager& getPresetManager();
    HarmonicAnalyzer& getAnalyzer();

protected:
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;

private:
    juce::AudioProcessorEditor* createEditor() override;
    void runEngine (juce::AudioBuffer<float>& buffer, bool forceBypass) noexcept;
    void publishMeters() noexcept;
    void timerCallback() override;
    void routingFromState();

    juce::UndoManager undoManager;
    juce::AudioProcessorValueTreeState state;
    params::ParameterReader reader;     // audio thread only
    params::ParameterReader guiReader;  // message thread only (snapshots)
    std::unique_ptr<dsp::ZhiaEngine> engine;
    dsp::EngineParams engineParams;
    MeterState meters;
    TapRing taps;
    std::vector<float> tapIn, tapOut, tapGen;
    std::atomic<std::uint32_t> orderCode { 0x1032 }, laneCode { 0x0C };
    std::atomic<double> currentRate { 48000.0 };
    juce::AudioParameterBool* bypassParameter = nullptr;
    std::unique_ptr<presets::PresetManager> presetManager;
    std::unique_ptr<HarmonicAnalyzer> analyzer;
    std::array<juce::ValueTree, 2> abSlots;
    int abActive = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ZygoteDistortProcessor)
};

} // namespace zygote::distort
