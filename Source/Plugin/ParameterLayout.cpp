#include "Plugin/ParameterLayout.h"

#include "DSP/Engine/ParamTable.h"

namespace zygote::distort::params
{
juce::String formatValue (int tableIndex, float v)
{
    const auto& table = dsp::paramTable();
    if (tableIndex < 0 || tableIndex >= (int) table.size())
        return juce::String (v);
    const auto& p = table[(std::size_t) tableIndex];
    if (p.kind == dsp::ParamKind::Choice)
    {
        const int k = juce::jlimit (0, (int) p.choices.size() - 1, juce::roundToInt (v));
        return p.choices[(std::size_t) k];
    }
    if (p.kind == dsp::ParamKind::Bool)
        return v >= 0.5f ? "On" : "Off";
    if (p.kind == dsp::ParamKind::Int)
        return juce::String (juce::roundToInt (v));
    if (std::abs (v) < 0.005f)
        v = 0.0f; // no "-0.0"
    if (p.unit == "dB")
    {
        if (p.id == "distCeiling" && v >= 5.99f)
            return "Off";
        if (p.id == "satNoise" && v <= -119.9f)
            return "Off";
        return juce::String (v, 1) + " dB";
    }
    if (p.unit == "ms")
        return juce::String (v, v < 10.0f ? 1 : 0) + " ms";
    if (p.unit == "Hz")
    {
        if ((p.id == "lowPreserve" || p.id.size() > 7 && p.id.substr (p.id.size() - 7) == "LowKeep") && v < 20.0f)
            return "Off";
        if (v >= 1000.0f)
            return juce::String (v / 1000.0f, 2) + " kHz";
        // Rates below 10 Hz (LFOs) need their decimals.
        return v < 10.0f ? juce::String (v, 2) + " Hz" : (v < 100.0f ? juce::String (v, 1) + " Hz" : juce::String (juce::roundToInt (v)) + " Hz");
    }
    if (p.unit == "%")
        return juce::String (juce::roundToInt (v * 100.0f)) + " %";
    if (p.unit == "x")
        return juce::String (v, 2) + "x";
    if (p.unit == "oct")
        return (v > 0.0f ? "+" : "") + juce::String (v, 2) + " oct";
    return juce::String (v, 2);
}

juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    const auto& table = dsp::paramTable();
    for (int k = 0; k < (int) table.size(); ++k)
    {
        const auto& p = table[(std::size_t) k];
        const juce::ParameterID pid { juce::String (p.id), 1 };
        const juce::String name (p.name);
        switch (p.kind)
        {
            case dsp::ParamKind::Float:
            {
                juce::NormalisableRange<float> range (p.min, p.max);
                if (p.centre > p.min && p.centre < p.max)
                    range.setSkewForCentre (p.centre);
                auto attributes = juce::AudioParameterFloatAttributes()
                                      .withLabel (juce::String (p.unit))
                                      .withStringFromValueFunction ([k] (float v, int) { return formatValue (k, v); });
                layout.add (std::make_unique<juce::AudioParameterFloat> (pid, name, range, p.def, attributes));
                break;
            }
            case dsp::ParamKind::Int:
                layout.add (std::make_unique<juce::AudioParameterInt> (pid, name, (int) p.min, (int) p.max, (int) p.def));
                break;
            case dsp::ParamKind::Bool:
                layout.add (std::make_unique<juce::AudioParameterBool> (pid, name, p.def >= 0.5f));
                break;
            case dsp::ParamKind::Choice:
            {
                juce::StringArray choices;
                for (const auto& c : p.choices)
                    choices.add (c);
                layout.add (std::make_unique<juce::AudioParameterChoice> (pid, name, choices, (int) p.def));
                break;
            }
        }
    }
    return layout;
}

bool isExcludedFromPresets (const juce::String& id)
{
    return id == "bypass" || id == "monitor" || id == "monitorModule" || id == "multithreading" || id == "offlineQuality" || id == "zeroLatency"
           || id == "adapt" || id == "adaptTrim";
}

ParameterReader::ParameterReader (juce::AudioProcessorValueTreeState& state)
{
    const auto& table = dsp::paramTable();
    raw.reserve (table.size());
    for (const auto& p : table)
    {
        auto* v = state.getRawParameterValue (juce::String (p.id));
        jassert (v != nullptr);
        raw.push_back (v);
    }
    values.assign (table.size(), 0.0f);
}

void ParameterReader::read (dsp::EngineParams& out) const noexcept
{
    for (std::size_t k = 0; k < raw.size(); ++k)
        values[k] = raw[k]->load (std::memory_order_relaxed);
    const auto order = out.order;
    const auto lane = out.lane;
    out = dsp::paramsFromValues (values);
    out.order = order;
    out.lane = lane;
}

} // namespace zygote::distort::params
