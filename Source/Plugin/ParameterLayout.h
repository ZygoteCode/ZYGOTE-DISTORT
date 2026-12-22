#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "DSP/Engine/EngineParams.h"

#include <vector>

namespace zygote::distort::params
{
inline constexpr int kStateVersion = 1;

/** Builds the host-visible parameters from the DSP parameter table (one entry per table row,
    stable IDs, natural units, value-to-text by unit). */
juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

/** Formats a natural value of a table parameter for display (e.g. "-6.0 dB", "1.20 kHz", "35 %"). */
juce::String formatValue (int tableIndex, float naturalValue);

/** Parameters that presets do not store or change (session-level controls). */
bool isExcludedFromPresets (const juce::String& parameterId);

/** Lock-free reader of the parameter values in table order, for the audio thread: caches the
    raw-value pointers once and builds EngineParams without allocating. */
class ParameterReader
{
public:
    explicit ParameterReader (juce::AudioProcessorValueTreeState& state);
    /** Fills the engine parameters (routing order and lanes are set by the caller). */
    void read (dsp::EngineParams& out) const noexcept;
    /** The values the last read() used, in table order (natural units). */
    [[nodiscard]] const std::vector<float>& lastValues() const noexcept { return values; }

private:
    std::vector<std::atomic<float>*> raw;
    mutable std::vector<float> values;
};

} // namespace zygote::distort::params
