#pragma once

#include "Plugin/AssistService.h"
#include "UI/Theme.h"

#include <array>
#include <functional>
#include <memory>
#include <optional>

namespace zygote::distort
{
class ZygoteDistortProcessor;
}

namespace zygote::distort::ui
{
/** LISTEN on top of the editor: choose a goal, play eight seconds, hear four settings made for that
    sound next to your own at the same loudness, say which one is better, keep one. Nothing in the
    plug-in changes before KEEP. Keys: 1 .. 5 play a card, Enter keeps, Escape closes. */
class ListenPanel final : public juce::Component, private juce::Timer
{
public:
    explicit ListenPanel (ZygoteDistortProcessor& processor);
    ~ListenPanel() override;

    std::function<void()> onClose;
    void open();
    void close(); // stops recording, searching, looping and auditioning

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;

    enum class Stage
    {
        Choose, // pick a goal, then LISTEN
        Recording,
        Searching,
        Ready
    };
    [[nodiscard]] Stage getStage() const noexcept { return stage; }
    /** Card that is heard: 0 = the user's own setting, 1 .. 4 = the proposals. */
    void play (int card);
    /** Shows results without recording or searching (tests, documentation snapshot). */
    void showResults (AssistService::Proposals p);
    void setGoal (dsp::assist::Goal g);
    /** Answer to "which one is better" about the last two cards played: -2 .. +2 (the first much
        better .. the second much better). */
    void answer (int verdict);

private:
    void timerCallback() override;
    void startRecording();
    void startSearch (int around, bool sameTake);
    void goalChosen();
    void chooseReference();
    void keepPlaying();
    void updateControls();
    [[nodiscard]] int numCards() const noexcept { return stage == Stage::Ready ? 1 + (int) results.list.size() : 0; }
    [[nodiscard]] juce::Rectangle<int> cardBounds (int card) const;
    [[nodiscard]] juce::String cardName (int card) const;
    [[nodiscard]] dsp::assist::TasteModel::Point cardPoint (int card) const;
    void paintCard (juce::Graphics&, int card) const;

    ZygoteDistortProcessor& processor;
    std::array<juce::TextButton, (int) dsp::assist::Goal::Count> goals;
    juce::TextButton listenButton, useLastButton { "USE THE LAST SECONDS" }, keepButton { "KEEP" }, moreButton { "MORE LIKE THIS" }, loopButton { "LOOP MY TAKE" },
        closeButton { "CLOSE" }, forgetButton { "FORGET MY TASTE" };
    std::array<juce::TextButton, 4> verdicts;
    std::unique_ptr<juce::FileChooser> chooser;

    Stage stage = Stage::Choose;
    dsp::assist::Goal goal = dsp::assist::Goal::Warmth;
    std::shared_ptr<const dsp::assist::Excerpt> recording; // the reference: its loudest seconds
    juce::String referenceName, message;
    std::shared_ptr<const dsp::assist::Excerpt> take;
    dsp::assist::Setting own;
    AssistService::Proposals results;
    int playing = 0, before = -1, hovered = -1; // the two cards the question is about: before, playing
    bool answered = false;
    int learned = 0; // answers the taste model knows
    juce::Rectangle<int> cardArea, questionArea, statusArea;
};

} // namespace zygote::distort::ui
