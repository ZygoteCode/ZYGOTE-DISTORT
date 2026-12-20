#pragma once

#include "DSP/Engine/EngineParams.h"
#include "Presets/PresetManager.h"
#include "UI/Theme.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <functional>
#include <vector>

namespace zygote::distort::ui
{
/** Graphic EQ editor: the 31 ISO centres as vertical faders (the bands outside the current 10 /
    15 band layout are dimmed: they have no effect there), the realised response drawn on top.
    Drag a fader (or use the keyboard: Left / Right select, Up / Down 0.5 dB, Shift 0.1 dB,
    Delete resets), double-click resets it. Every drag is one host gesture. */
class GraphicEqView final : public juce::Component
{
public:
    explicit GraphicEqView (juce::AudioProcessorValueTreeState& state);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    bool keyPressed (const juce::KeyPress&) override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;
    void refresh() { repaint(); }

private:
    juce::Rectangle<float> plotArea() const;
    int columnAt (float x) const;
    float gainOf (int band) const;
    void setGain (int band, float db);
    int layout() const;

    juce::AudioProcessorValueTreeState& vts;
    int dragBand = -1, focusBand = 17;
};

/** Ten seconds of ZHIA activity: drive reduction of the budget, trim of the remaining excess and
    the strongest conflict attenuation, scrolling at the editor refresh rate. */
class HistoryView final : public juce::Component
{
public:
    HistoryView();
    void push (float budgetReductionDb, float trimDb, float conflictDb);
    void paint (juce::Graphics&) override;

private:
    static constexpr int kFrames = 300;
    std::array<std::array<float, kFrames>, 3> series {};
    int write = 0;
};

/** Assisted mode: up to two one-click suggestions from what the meters show (generated energy
    over the budget, crest factor loss, build-up in a region, masking low end, clipping, loudness
    change). APPLY changes the named settings as one undo step. */
class SuggestionBar final : public juce::Component
{
public:
    struct State
    {
        bool assisted = false, budgetOn = false, autoGainOn = false, ceilingOn = false;
        float budgetDb = -20.0f, budgetRatioDb = -120.0f, generatedDb = -120.0f;
        float crestIn = 0.0f, crestOut = 0.0f, inLufs = -120.0f, outLufs = -120.0f, outPeak = 0.0f;
        std::array<float, 4> conflictExcessDb {};
        int conflictMode = 1, transientMode = 0;
        float lowPreserveHz = 0.0f;
    };
    SuggestionBar (juce::AudioProcessorValueTreeState& state, juce::UndoManager& undo);
    void setState (const State& s);
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    struct Suggestion
    {
        juce::String text;
        std::vector<std::pair<juce::String, float>> changes; // parameter id, plain value
    };
    void apply (int index);

    juce::AudioProcessorValueTreeState& vts;
    juce::UndoManager& undoManager;
    std::vector<Suggestion> current;
    std::array<juce::TextButton, 2> applyButtons;
    State state;
};

/** Preset browser: text search over names, descriptions and intended sources, filters by
    category and intensity, the description of the selected preset; double-click or Enter loads,
    Escape closes. */
class PresetBrowser final : public juce::Component, private juce::ListBoxModel
{
public:
    explicit PresetBrowser (presets::PresetManager& manager);
    std::function<void()> onClose;
    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    void open();

private:
    int getNumRows() override { return (int) shown.size(); }
    void paintListBoxItem (int row, juce::Graphics&, int width, int height, bool selected) override;
    void listBoxItemDoubleClicked (int row, const juce::MouseEvent&) override;
    void selectedRowsChanged (int lastRowSelected) override;
    void returnKeyPressed (int lastRowSelected) override;
    void refilter();
    void loadRow (int row);

    presets::PresetManager& presetManager;
    juce::TextEditor search;
    juce::ComboBox category, intensity;
    juce::ListBox list { "Presets", this };
    juce::TextButton close { "CLOSE" };
    std::vector<int> shown;
    juce::String detail;
};

} // namespace zygote::distort::ui
