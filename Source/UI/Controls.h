#pragma once

#include "UI/Theme.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <memory>

namespace zygote::distort::ui
{
/** Rotary control bound to a parameter: name label, value read-out, tooltip, keyboard focus,
    double-click to reset to the parameter's default (same look as ZYGOTE COMP). */
class Knob final : public juce::Component
{
public:
    Knob (juce::AudioProcessorValueTreeState& state, const juce::String& parameterId, const juce::String& name,
          juce::Colour accent, const juce::String& tooltip);
    void resized() override;

    juce::Slider slider;

private:
    juce::Label label;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
};

/** Toggle bound to a boolean parameter. */
class Toggle final : public juce::Component
{
public:
    Toggle (juce::AudioProcessorValueTreeState& state, const juce::String& parameterId, const juce::String& text,
            const juce::String& tooltip);
    void resized() override { button.setBounds (getLocalBounds()); }

    juce::ToggleButton button;

private:
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> attachment;
};

/** Labelled combo box bound to a choice parameter. */
class ChoiceBox final : public juce::Component
{
public:
    ChoiceBox (juce::AudioProcessorValueTreeState& state, const juce::String& parameterId, const juce::String& name,
               const juce::String& tooltip);
    void resized() override;

    juce::ComboBox box;

private:
    juce::Label label;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> attachment;
};

/** Compact "LABEL [combo]" bound to a choice parameter (toolbar). */
class InlineChoice final : public juce::Component
{
public:
    InlineChoice (juce::AudioProcessorValueTreeState& state, const juce::String& parameterId, const juce::String& text);
    void resized() override;

    juce::ComboBox box;

private:
    juce::Label label;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> attachment;
};

/** A group of parameter controls generated from the parameter table: toggles stacked in the
    first column, choice boxes in the second, knobs in one or two rows. Controls that do not
    apply to the current settings can be dimmed (they keep working: automation stays valid). */
class ParamPage final : public juce::Component
{
public:
    ParamPage (juce::AudioProcessorValueTreeState& state, const std::vector<juce::String>& ids, juce::Colour accent,
               const std::vector<juce::String>& shortNames = {});
    void resized() override;
    void setRelevant (const juce::String& id, bool relevant);

private:
    struct Item
    {
        juce::String id;
        int kind = 0; // 0 knob, 1 toggle, 2 choice
        std::unique_ptr<juce::Component> comp;
    };
    std::vector<Item> items;
};

/** Short user-facing explanation of a parameter (falls back to its group and name). */
juce::String tooltipFor (const juce::String& parameterId);

/** Creates the control matching the parameter kind (knob, toggle or combo box). */
std::unique_ptr<juce::Component> makeControl (juce::AudioProcessorValueTreeState& state, const juce::String& parameterId,
                                              juce::Colour accent, const juce::String& shortName = {});

} // namespace zygote::distort::ui
