#pragma once

#include "DSP/Engine/ParamTable.h"
#include "DSP/Engine/ZhiaEngine.h"

#include <array>
#include <atomic>
#include <memory>
#include <vector>

namespace zygote::distort::dsp::assist
{
/** A stretch of the user's signal (the plug-in input, before the input gain). */
struct Excerpt
{
    double sampleRate = 48000.0;
    int channels = 1;
    std::array<std::vector<float>, 2> data;
    [[nodiscard]] int size() const noexcept { return (int) data[0].size(); }
    [[nodiscard]] double seconds() const noexcept { return (double) size() / sampleRate; }
};

/** Everything the sound of the plug-in depends on: the parameter values (table order, natural
    units) and the routing. */
struct Setting
{
    std::vector<float> values;
    std::array<ModuleId, kNumModules> order { ModuleId::Driver, ModuleId::Distortion, ModuleId::Saturator, ModuleId::Exciter };
    std::array<int, kNumModules> lanes { 0, 0, 1, 1 };

    [[nodiscard]] float get (const char* id) const;
    void set (const char* id, float value);          // clamped; unknown ids are ignored
    void setChoice (const char* id, const char* name); // by the choice's name
    /** Engine parameters for a measurement: monitoring, bypass, threads and session switches neutral. */
    [[nodiscard]] EngineParams engineParams() const;
};

/** What a setting does to an excerpt, measured with the engine itself. */
struct Measure
{
    bool ok = false;
    double inLufs = -120.0, outLufs = -120.0; // integrated, gated (BS.1770-4)
    double outPeakDb = -120.0;
    double generatedDb = -120.0;              // generated energy over the linear reference (as the preset calibration)
    // Only with details: what is heard of the generated part (masking model) and what it does.
    double audibleDb = -120.0;                // audible generated energy over the reference
    double lowDb = -30.0, highDb = -30.0;     // share of it below 500 Hz, above 2.5 kHz (dB of the total)
    double crestDb = 0.0;                     // crest factor taken away (reference - output)
    double roughness = 0.0;                   // roughness added (Vassilakis' model, output - reference)
    std::array<double, BarkBands::kBands> spectrumDb {}; // output, Bark bands, 0 dB = its mean over the bands
    double outCrestDb = 0.0, outRoughness = 0.0;
};

/** A private engine for measurements on the user's signal: no audio thread, no real time; one
    object per worker thread. */
class Probe
{
public:
    /** Renders samples [start, start + length) of the excerpt; `details` adds the perceptual part.
        Returns ok = false when cancelled or when the excerpt is empty. */
    Measure run (const Setting& setting, const Excerpt& x, int start, int length, bool details, const std::atomic<bool>* cancel = nullptr);

private:
    std::unique_ptr<ZhiaEngine> engine;
};

/** Vassilakis' roughness of a spectrum's strongest peaks (magnitudes, bin width in Hz). */
double spectralRoughness (const std::vector<double>& magnitude, double binHz);

/** Integrated loudness and crest factor of a signal (channels summed as BS.1770). */
double integratedLufs (const float* const* x, int channels, int n, double sampleRate);

} // namespace zygote::distort::dsp::assist
