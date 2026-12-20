#pragma once

#include <juce_core/juce_core.h>

#include "DSP/Engine/ZhiaEngine.h"

#include <array>
#include <memory>

namespace zygote::distort
{
/** HVE measurement of the current settings (docs/MEASUREMENT_PROTOCOL.md): rendered off the
    audio thread through a private copy of the engine, with coherently sampled test tones, so every
    figure is an exact spectral measurement of what the plugin does with these settings:
      - 1 kHz-region tone at -12 dBFS: fundamental level, H2..H10 relative to it, THD (harmonics below
        Nyquist), inharmonic energy (aliases, intermodulation of the processing with itself, noise);
      - SMPTE-style two tones (60 Hz + 7 kHz, 4:1): intermodulation sidebands around 7 kHz;
      - 5 kHz-region tone: inharmonic energy (dominated by aliasing products).
    The live audio path is never used for these numbers. */
struct HarmonicResult
{
    bool valid = false;
    double sampleRate = 0.0;
    float toneHz = 0.0f, fundamentalDb = -120.0f;
    std::array<float, 11> harmonicDb {};   // [2..10], dB relative to the fundamental
    float thdDb = -120.0f, inharmonicDb = -120.0f, imdDb = -120.0f, aliasDb = -120.0f;
    int latency = 0;
    unsigned version = 0;
};

class HarmonicAnalyzer final : private juce::Thread
{
public:
    HarmonicAnalyzer();
    ~HarmonicAnalyzer() override;

    /** Message thread: asks for a new measurement of these settings (latest request wins). */
    void request (const dsp::EngineParams& params, double sampleRate);
    /** Message thread: copies the latest result; returns false if there is none yet. */
    bool getResult (HarmonicResult& out) const;

private:
    void run() override;
    HarmonicResult analyse (const dsp::EngineParams& params, double fs);

    juce::CriticalSection lock;
    juce::WaitableEvent wake;
    dsp::EngineParams pendingParams;
    double pendingRate = 48000.0;
    bool hasPending = false;
    HarmonicResult result;
    unsigned counter = 0;
    std::unique_ptr<dsp::ZhiaEngine> engine;
    double engineRate = 0.0;
};

} // namespace zygote::distort
