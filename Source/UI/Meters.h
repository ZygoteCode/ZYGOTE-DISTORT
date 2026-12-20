#pragma once

#include "UI/Theme.h"

#include <array>

namespace zygote::distort::ui
{
/** Vertical level meter (one or two channels, dBFS, peak with hold) or gain-reduction meter
    (bar growing downwards). Ballistics: instantaneous rise, 24 dB/s fall, 1.5 s peak hold. */
class LevelMeter final : public juce::Component
{
public:
    enum class Kind
    {
        Level,
        GainReduction
    };

    LevelMeter (const juce::String& title, Kind kind);

    /** Level: linear peaks per channel. Gain reduction: dB (>= 0) in left, right ignored. */
    void push (float left, float right, int numChannels, float dtSeconds);
    void paint (juce::Graphics&) override;

private:
    float dbToY (float db, juce::Rectangle<float> r) const;

    juce::String title;
    Kind kind;
    int channels = 2;
    std::array<float, 2> display { -120.0f, -120.0f }, hold { -120.0f, -120.0f }, holdTimer { 0.0f, 0.0f };
};

} // namespace zygote::distort::ui
