#pragma once

#include "UI/Theme.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <functional>
#include <memory>
#include <vector>

namespace zygote::distort::ui
{
/** The modulation matrix: eight rows of source, destination and amount. The destination menu
    groups the 211 continuous parameters by section; the amount is a share of the destination
    knob's travel (bipolar). Each row shows its source moving. */
class ModMatrixView final : public juce::Component
{
public:
    explicit ModMatrixView (juce::AudioProcessorValueTreeState& state);
    ~ModMatrixView() override;
    void resized() override;
    void paint (juce::Graphics&) override;
    /** Current source values (index ModSource) for the activity bars; refreshes the labels. */
    void refresh (const std::array<float, 8>& sourceValues, bool active);

private:
    struct Row
    {
        juce::ComboBox source;
        juce::TextButton destination;
        juce::Slider amount;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> sourceAttachment;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> amountAttachment;
    };
    void openDestinationMenu (int row);
    void setDestination (int row, int index);
    int destinationOf (int row) const;

    juce::AudioProcessorValueTreeState& vts;
    std::array<std::unique_ptr<Row>, 8> rows;
    std::array<float, 8> values {};
    bool modActive = false;
};

/** Sixteen bipolar steps bound to seq1..seq16: drag up or down (across steps to draw), double
    click resets a step to 0; the steps beyond Sequencer Steps are dimmed and the step playing is
    lit. Every drag is one host gesture per step touched. */
class StepSequencerView final : public juce::Component
{
public:
    explicit StepSequencerView (juce::AudioProcessorValueTreeState& state);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void setCurrentStep (int step);

private:
    int stepAt (float x) const;
    void setStep (int step, float y);
    juce::Rectangle<float> plotArea() const;

    juce::AudioProcessorValueTreeState& vts;
    std::array<bool, 16> touched {};
    int current = -1;
};

/** Oscilloscope (input and output, triggered on the output's rising zero crossing) or transfer
    curve (output against the latency-aligned input, the last frames fading): the real
    behaviour of the whole chain, dynamics and filters included. */
class ScopeView final : public juce::Component
{
public:
    enum class Mode
    {
        Scope,
        Transfer
    };
    void setMode (Mode m)
    {
        mode = m;
        repaint();
    }
    /** Latest samples of the input and output taps (mono sums), the engine latency. */
    void push (const float* inL, const float* inR, const float* outL, const float* outR, int n, int latency, double sampleRate);
    void paint (juce::Graphics&) override;

private:
    Mode mode = Mode::Scope;
    std::vector<float> in, out;
    int latency = 0;
    double rate = 48000.0;
};

/** The integrated guide: a short manual on top of the editor (Escape or CLOSE). */
class GuidePanel final : public juce::Component
{
public:
    GuidePanel();
    std::function<void()> onClose;
    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    /** The guide's text (also used by the tests: every section must be present). */
    static juce::String text();

private:
    juce::TextEditor body;
    juce::TextButton close { "CLOSE" };
};

} // namespace zygote::distort::ui
