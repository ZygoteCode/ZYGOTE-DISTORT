#pragma once

#include <juce_core/juce_core.h>

#include "DSP/Engine/ZhiaEngine.h"

#include <array>
#include <memory>

namespace zygote::distort
{
/** One harmonic measurement (docs/MEASUREMENT_PROTOCOL.md): coherent tones through a private
    engine; values in dB relative to the fundamental unless stated. */
struct HarmonicMeasurement
{
    float toneHz = 0.0f, fundamentalDb = -120.0f;   // fundamental level in dBFS
    std::array<float, 11> harmonicDb {};            // [2..10]
    float thdDb = -120.0f, inharmonicDb = -120.0f;  // inharmonic: below 20 kHz
    float imdDb = -120.0f, aliasDb = -120.0f;       // SMPTE-style IMD; inharmonic of a 5 kHz tone
};

/** Harmonic map: H2..H10 and THD of the 1 kHz-region tone at several input levels (with the
    settings as they are, ZHIA included). */
struct HarmonicMap
{
    static constexpr int kLevels = 7;
    static constexpr std::array<float, kLevels> levelsDb { -36.0f, -30.0f, -24.0f, -18.0f, -12.0f, -6.0f, 0.0f };
    std::array<std::array<float, 11>, kLevels> harmonicDb {};
    std::array<float, kLevels> thdDb {};
};

/** HVE measurement of the current settings, rendered off the audio thread through a private copy
    of the engine with coherently sampled test tones, so every figure is an exact spectral
    measurement of what the plugin does with these settings:
      - 1 kHz-region tone at -12 dBFS: fundamental level, H2..H10, THD, inharmonic energy;
      - SMPTE-style two tones (60 Hz + 7 kHz, 4:1): intermodulation sidebands around 7 kHz;
      - 5 kHz-region tone: inharmonic energy (dominated by aliasing);
      - the 1 kHz-region tone at seven levels (harmonic map).
    Two variants: with the settings as they are, and without ZHIA's automatic and dynamic actions
    (intelligence Manual, conflict guard off, dynamics 0, transient mode off), so the panel can show
    what the processing does on its own and what ZHIA changes. The live audio path is never used. */
struct HarmonicResult
{
    bool valid = false;
    double sampleRate = 0.0;
    HarmonicMeasurement withZhia, withoutZhia;
    bool zhiaMatters = false;   // false: the two variants are the same settings
    HarmonicMap map;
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

    /** Settings without ZHIA's automatic and dynamic actions (see HarmonicResult). */
    static dsp::EngineParams withoutZhia (dsp::EngineParams p);
    /** True when ZHIA settings can change what the processing does to a steady tone. */
    static bool zhiaCanAct (const dsp::EngineParams& p);

private:
    void run() override;
    HarmonicResult analyse (const dsp::EngineParams& params, double fs);
    HarmonicMeasurement measure (const dsp::EngineParams& params, double fs, int& latency);
    std::vector<float> render (const dsp::EngineParams& params, double fs, const std::vector<float>& tone, int& latency);

    juce::CriticalSection lock;
    juce::WaitableEvent wake;
    dsp::EngineParams pendingParams;
    double pendingRate = 48000.0;
    bool hasPending = false;
    HarmonicResult result;
    unsigned counter = 0;
    std::unique_ptr<dsp::ZhiaEngine> engine;
};

} // namespace zygote::distort
