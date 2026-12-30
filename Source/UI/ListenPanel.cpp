#include "UI/ListenPanel.h"

#include "Plugin/PluginProcessor.h"

#include <juce_audio_formats/juce_audio_formats.h>

namespace zygote::distort::ui
{
namespace c = colours;
using dsp::assist::Goal;

namespace
{
    constexpr double kTakeSeconds = 8.0, kLeastSeconds = 2.0;

    const char* goalHint (Goal g)
    {
        switch (g)
        {
            case Goal::Warmth:    return "Low, soft harmonics; the sound stays clean and gets fuller.";
            case Goal::Grit:      return "Clearly audible drive with bite in the mids.";
            case Goal::Density:   return "Peaks held back, body forward: louder at the same peak level.";
            case Goal::Presence:  return "Harmonics in the upper range only; the low end is left alone.";
            case Goal::Destroy:   return "Heavy distortion as an effect.";
            case Goal::Reference: return "Four amounts, light to heavy, each as close as possible to a recording of yours in tone and density.";
            case Goal::Count:     break;
        }
        return "";
    }
} // namespace

ListenPanel::ListenPanel (ZygoteDistortProcessor& p) : processor (p)
{
    setTitle ("LISTEN");
    setDescription ("Settings made for your sound: choose a goal, play, compare, keep one.");
    setWantsKeyboardFocus (true);
    for (int g = 0; g < (int) Goal::Count; ++g)
    {
        auto& b = goals[(std::size_t) g];
        b.setButtonText (juce::String (dsp::assist::goalName ((Goal) g)).toUpperCase() + ((Goal) g == Goal::Reference ? "..." : ""));
        b.setTooltip (goalHint ((Goal) g));
        b.setClickingTogglesState (true);
        b.setRadioGroupId (0x7aba);
        b.setColour (juce::TextButton::buttonOnColourId, c::accent.withAlpha (0.55f));
        b.onClick = [this, g] {
            if (! goals[(std::size_t) g].getToggleState())
                return;
            if ((Goal) g == Goal::Reference)
                chooseReference();
            else
            {
                setGoal ((Goal) g);
                goalChosen();
            }
        };
        addAndMakeVisible (b);
    }
    goals[0].setToggleState (true, juce::dontSendNotification);
    listenButton.setColour (juce::TextButton::buttonColourId, c::accent.withAlpha (0.45f));
    listenButton.setColour (juce::TextButton::textColourOffId, c::textPrimary);
    listenButton.onClick = [this] {
        if (stage == Stage::Recording)
            startSearch (-1, false); // enough: with what has been recorded so far
        else if (stage == Stage::Searching)
        {
            processor.getAssist().cancel();
            stage = Stage::Choose;
            updateControls();
        }
        else
            startRecording();
    };
    useLastButton.setTooltip ("Use what you have just played instead of recording again.");
    useLastButton.onClick = [this] { startSearch (-1, false); };
    keepButton.setColour (juce::TextButton::buttonColourId, c::saturator.withAlpha (0.45f));
    keepButton.setColour (juce::TextButton::textColourOffId, c::textPrimary);
    keepButton.setTooltip ("Write the setting you are hearing into the plug-in (one undo step).");
    keepButton.onClick = [this] { keepPlaying(); };
    moreButton.setTooltip ("Four new settings around the one you are hearing.");
    moreButton.onClick = [this] { startSearch (playing, true); };
    loopButton.setClickingTogglesState (true);
    loopButton.setTooltip ("Play the recorded take over and over in place of the input, so you can compare with free hands.");
    loopButton.setColour (juce::TextButton::buttonOnColourId, c::highlight.withAlpha (0.5f));
    loopButton.onClick = [this] { processor.setLoop (loopButton.getToggleState() ? take : nullptr); };
    forgetButton.setTooltip ("Delete everything LISTEN has learned about your taste.");
    forgetButton.onClick = [this] {
        processor.getTaste().clear();
        processor.saveTaste();
        learned = 0;
        message = "Your taste has been forgotten.";
        updateControls();
    };
    closeButton.setTooltip ("Close without changing anything.");
    closeButton.onClick = [this] {
        close();
        if (onClose)
            onClose();
    };
    static const int verdictValue[4] = { -2, -1, 1, 2 };
    for (int k = 0; k < 4; ++k)
    {
        verdicts[(std::size_t) k].onClick = [this, k] { answer (verdictValue[k]); };
        addChildComponent (verdicts[(std::size_t) k]);
    }
    for (juce::Component* b : { (juce::Component*) &listenButton, (juce::Component*) &useLastButton, (juce::Component*) &keepButton, (juce::Component*) &moreButton,
                                (juce::Component*) &loopButton, (juce::Component*) &closeButton, (juce::Component*) &forgetButton })
        addAndMakeVisible (b);
    updateControls();
}

ListenPanel::~ListenPanel() { close(); } // the window was closed: nothing keeps playing in its place

void ListenPanel::open()
{
    if (stage != Stage::Ready)
        stage = Stage::Choose;
    message.clear();
    own = processor.currentSetting();
    learned = (int) processor.getTaste().answers().size();
    startTimerHz (15);
    updateControls();
    grabKeyboardFocus();
}

void ListenPanel::close()
{
    stopTimer();
    if (stage == Stage::Searching)
        processor.getAssist().cancel();
    if (stage != Stage::Ready)
        stage = Stage::Choose;
    processor.setLoop (nullptr);
    processor.audition (nullptr);
    loopButton.setToggleState (false, juce::dontSendNotification);
    playing = 0;
    before = -1;
}

void ListenPanel::setGoal (Goal g)
{
    goal = g;
    goals[(std::size_t) g].setToggleState (true, juce::dontSendNotification);
    message.clear();
    updateControls();
}

void ListenPanel::chooseReference()
{
    chooser = std::make_unique<juce::FileChooser> ("Choose a recording whose sound you like", juce::File(), "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this] (const juce::FileChooser& fc) {
        const auto f = fc.getResult();
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> r (f.existsAsFile() ? formats.createReaderFor (f) : nullptr);
        if (r == nullptr || r->sampleRate < 8000.0)
        {
            if (f != juce::File())
                message = "This file cannot be read.";
            goals[(std::size_t) goal].setToggleState (true, juce::dontSendNotification);
            updateControls();
            return;
        }
        // Up to a minute is read; its loudest ten seconds count (measured with the search, in the background).
        dsp::assist::Excerpt x;
        x.sampleRate = r->sampleRate;
        x.channels = juce::jlimit (1, 2, (int) r->numChannels);
        const int n = (int) juce::jmin<juce::int64> (r->lengthInSamples, (juce::int64) (60.0 * r->sampleRate));
        juce::AudioBuffer<float> buffer (2, n);
        r->read (&buffer, 0, n, 0, true, true);
        for (int ch = 0; ch < x.channels; ++ch)
            x.data[(std::size_t) ch].assign (buffer.getReadPointer (ch), buffer.getReadPointer (ch) + n);
        const auto range = dsp::assist::loudestStretch (x, 10.0);
        if (range.length < (int) (1.0 * x.sampleRate) || buffer.getMagnitude (range.start, range.length) < 1.0e-4f)
        {
            message = "The recording is too short or silent.";
            goals[(std::size_t) goal].setToggleState (true, juce::dontSendNotification);
            updateControls();
            return;
        }
        auto part = std::make_shared<dsp::assist::Excerpt>();
        part->sampleRate = x.sampleRate;
        part->channels = x.channels;
        for (int ch = 0; ch < x.channels; ++ch)
            part->data[(std::size_t) ch].assign (x.data[(std::size_t) ch].begin() + range.start, x.data[(std::size_t) ch].begin() + range.start + range.length);
        recording = std::move (part);
        referenceName = f.getFileNameWithoutExtension();
        setGoal (Goal::Reference);
        goalChosen();
    });
}

/** With results on the screen another goal means: the same take, other proposals. */
void ListenPanel::goalChosen()
{
    if (stage == Stage::Ready && take != nullptr)
        startSearch (-1, true);
}

void ListenPanel::startRecording()
{
    processor.audition (nullptr);
    processor.setLoop (nullptr);
    loopButton.setToggleState (false, juce::dontSendNotification);
    processor.getCapture().restart();
    stage = Stage::Recording;
    message.clear();
    updateControls();
}

void ListenPanel::startSearch (int around, bool sameTake)
{
    if (! sameTake || take == nullptr)
    {
        auto x = std::make_shared<dsp::assist::Excerpt> (processor.getCapture().copy (kTakeSeconds));
        if (x->seconds() < kLeastSeconds)
        {
            message = "Not enough signal: play for at least " + juce::String (kLeastSeconds, 0) + " seconds.";
            updateControls();
            return;
        }
        take = x;
    }
    dsp::assist::ListenJob job;
    job.goal = goal;
    job.excerpt = *take;
    job.current = own;
    job.taste = processor.getTaste();
    if (around > 0 && around <= (int) results.list.size())
    {
        job.around = results.list[(std::size_t) around - 1].recipe;
        job.aroundPoint = results.list[(std::size_t) around - 1].point;
    }
    processor.audition (nullptr);
    playing = 0;
    before = -1;
    processor.getAssist().listen (std::move (job), goal == Goal::Reference ? recording : nullptr);
    stage = Stage::Searching;
    message.clear();
    updateControls();
}

void ListenPanel::showResults (AssistService::Proposals p)
{
    results = std::move (p);
    stage = Stage::Ready;
    before = -1;
    answered = false;
    play (results.list.empty() ? 0 : 1);
}

void ListenPanel::timerCallback()
{
    if (stage == Stage::Recording && processor.getCapture().seconds() >= kTakeSeconds)
        startSearch (-1, false);
    else if (stage == Stage::Searching)
    {
        if (auto p = processor.getAssist().takeProposals())
        {
            if (p->list.empty())
            {
                stage = Stage::Choose;
                message = "No proposal for this signal: try another goal, or play something louder.";
                updateControls();
            }
            else
                showResults (std::move (*p));
        }
    }
    if (stage != Stage::Ready)
    {
        useLastButton.setVisible (stage == Stage::Choose && processor.getCapture().seconds() >= 4.0);
        repaint (statusArea);
    }
}

juce::String ListenPanel::cardName (int card) const { return card == 0 ? juce::String ("YOUR SETTING") : juce::String (results.list[(std::size_t) card - 1].name).toUpperCase(); }

dsp::assist::TasteModel::Point ListenPanel::cardPoint (int card) const
{
    return card == 0 ? dsp::assist::coordinates (results.current, goal) : results.list[(std::size_t) card - 1].point;
}

void ListenPanel::play (int card)
{
    if (card < 0 || card >= numCards())
        return;
    if (card != playing)
    {
        before = playing;
        answered = false;
    }
    playing = card;
    if (card == 0)
    {
        // The user's setting at the loudness of the input, like the others.
        auto s = own;
        if (results.current.ok && results.current.outLufs > -70.0 && results.current.inLufs > -70.0)
            s.set ("outputGain", s.get ("outputGain") + (float) (results.current.inLufs + s.get ("inputGain") - results.current.outLufs));
        s.set ("autoGain", 0.0f);
        processor.audition (&s);
    }
    else
        processor.audition (&results.list[(std::size_t) card - 1].setting);
    updateControls();
}

void ListenPanel::answer (int verdict)
{
    if (before < 0 || answered || verdict == 0 || ! results.current.ok)
        return;
    // Learned in coordinates relative to the goal: it carries over to other goals and sounds.
    dsp::assist::TasteModel::Answer a;
    a.better = cardPoint (verdict < 0 ? before : playing);
    a.worse = cardPoint (verdict < 0 ? playing : before);
    a.strength = std::abs (verdict) >= 2 ? 2.0 : 1.0;
    auto& taste = processor.getTaste();
    taste.add (a);
    processor.saveTaste();
    answered = true;
    const int n = learned = (int) taste.answers().size();
    message = "Learned from " + juce::String (n) + (n == 1 ? " answer." : " answers.")
              + (n >= 6 && taste.consistency() < 0.65 ? " Your answers disagree with each other: LISTEN will rely on them less." : "");
    updateControls();
}

void ListenPanel::keepPlaying()
{
    if (stage != Stage::Ready)
        return;
    if (playing > 0)
        processor.keep (results.list[(std::size_t) playing - 1]);
    close();
    stage = Stage::Choose;
    if (onClose)
        onClose();
}

void ListenPanel::updateControls()
{
    const bool ready = stage == Stage::Ready;
    listenButton.setButtonText (stage == Stage::Recording ? "ENOUGH" : stage == Stage::Searching ? "STOP" : ready ? "LISTEN AGAIN" : "LISTEN");
    listenButton.setTooltip (stage == Stage::Recording ? "Go on with what has been recorded so far."
                                                       : "Record eight seconds of what you play (silence does not count).");
    useLastButton.setVisible (stage == Stage::Choose && processor.getCapture().seconds() >= 4.0);
    for (auto& g : goals)
        g.setEnabled (stage == Stage::Choose || ready);
    keepButton.setVisible (ready);
    keepButton.setEnabled (playing > 0);
    keepButton.setButtonText (playing > 0 && ready ? "KEEP " + cardName (playing) : "KEEP");
    moreButton.setVisible (ready);
    moreButton.setEnabled (playing > 0);
    loopButton.setVisible (ready && take != nullptr);
    forgetButton.setVisible (stage != Stage::Recording && stage != Stage::Searching);
    const bool ask = ready && before >= 0 && before < numCards() && ! answered;
    if (ask)
    {
        verdicts[0].setButtonText (cardName (before) + ", BY FAR");
        verdicts[1].setButtonText (cardName (before));
        verdicts[2].setButtonText (cardName (playing));
        verdicts[3].setButtonText (cardName (playing) + ", BY FAR");
    }
    for (auto& v : verdicts)
        v.setVisible (ask);
    repaint();
}

juce::Rectangle<int> ListenPanel::cardBounds (int card) const
{
    const int n = juce::jmax (1, numCards()), gap = 8, w = (cardArea.getWidth() - gap * (n - 1)) / n;
    return { cardArea.getX() + card * (w + gap), cardArea.getY(), w, cardArea.getHeight() };
}

void ListenPanel::resized()
{
    auto r = getLocalBounds().reduced (20, 16);
    auto top = r.removeFromTop (30);
    closeButton.setBounds (top.removeFromRight (80));
    top.removeFromRight (8);
    forgetButton.setBounds (top.removeFromRight (150));
    r.removeFromTop (8);
    auto row = r.removeFromTop (30);
    const int w = juce::jmin (150, row.getWidth() / (int) Goal::Count);
    for (auto& g : goals)
        g.setBounds (row.removeFromLeft (w).reduced (2, 0));
    r.removeFromTop (6);
    r.removeFromTop (18); // the goal's description
    r.removeFromTop (6);
    auto action = r.removeFromTop (38);
    listenButton.setBounds (action.removeFromLeft (150));
    action.removeFromLeft (10);
    useLastButton.setBounds (action.removeFromRight (190));
    action.removeFromRight (10);
    statusArea = action;
    r.removeFromTop (12);
    auto bottom = r.removeFromBottom (34);
    keepButton.setBounds (bottom.removeFromRight (240));
    bottom.removeFromRight (8);
    moreButton.setBounds (bottom.removeFromRight (150));
    bottom.removeFromRight (8);
    loopButton.setBounds (bottom.removeFromRight (140));
    r.removeFromBottom (10);
    questionArea = r.removeFromBottom (54);
    {
        auto q = questionArea.withTrimmedTop (20);
        const int vw = q.getWidth() / 4;
        for (auto& v : verdicts)
            v.setBounds (q.removeFromLeft (vw).reduced (3, 0));
    }
    r.removeFromBottom (8);
    cardArea = r;
}

void ListenPanel::paintCard (juce::Graphics& g, int card) const
{
    const auto bounds = cardBounds (card).toFloat();
    const bool on = card == playing;
    drawPanel (g, bounds, 8.0f);
    if (on || card == hovered)
    {
        g.setColour ((on ? c::accent : c::metalDark).withAlpha (on ? 1.0f : 0.8f));
        g.drawRoundedRectangle (bounds.reduced (1.0f), 8.0f, on ? 2.0f : 1.0f);
    }
    auto r = bounds.reduced (12.0f, 10.0f);
    auto head = r.removeFromTop (18.0f);
    g.setFont (font (10.0f, true));
    g.setColour (on ? c::accent : c::textMuted);
    g.drawText (on ? "PLAYING" : "PLAY  " + juce::String (card + 1), head, juce::Justification::centredRight);
    g.setColour (c::textMuted);
    g.drawText (card == 0 ? "NOW" : "PROPOSAL " + juce::String (card), head, juce::Justification::centredLeft);
    g.setColour (c::textPrimary);
    g.setFont (displayFont (14.0f));
    g.drawFittedText (cardName (card), r.removeFromTop (38.0f).toNearestInt(), juce::Justification::centredLeft, 2);
    g.setColour (c::textSecondary);
    g.setFont (font (11.0f));
    const auto& m = card == 0 ? results.current : results.list[(std::size_t) card - 1].measure;
    g.drawFittedText (card == 0 ? juce::String ("What the plug-in does now") : juce::String (results.list[(std::size_t) card - 1].detail),
                      r.removeFromTop (44.0f).toNearestInt(), juce::Justification::topLeft, 3);
    // The five coordinates in plain words.
    struct Bar
    {
        const char* name;
        float value; // 0 .. 1
        juce::Colour colour;
    };
    const Bar bars[5] = { { "DISTORTION", juce::jmap ((float) m.audibleDb, -45.0f, 5.0f, 0.0f, 1.0f), c::generated },
                          { "BRIGHT", juce::jmap ((float) m.highDb, -20.0f, 0.0f, 0.0f, 1.0f), c::exciter },
                          { "WARM", juce::jmap ((float) m.lowDb, -20.0f, 0.0f, 0.0f, 1.0f), c::driver },
                          { "ROUGH", juce::jmap ((float) m.roughness, 0.0f, 0.2f, 0.0f, 1.0f), c::distortion },
                          { "DENSE", juce::jmap ((float) m.crestDb, 0.0f, 8.0f, 0.0f, 1.0f), c::saturator } };
    const float h = juce::jmin (24.0f, r.getHeight() / 5.0f);
    for (const auto& b : bars)
    {
        auto line = r.removeFromTop (h);
        g.setFont (font (9.5f, true));
        g.setColour (c::textMuted);
        g.drawText (b.name, line.removeFromLeft (70.0f), juce::Justification::centredLeft);
        const auto track = line.withSizeKeepingCentre (line.getWidth(), 5.0f);
        g.setColour (c::panelEdge);
        g.fillRoundedRectangle (track, 2.5f);
        g.setColour (b.colour);
        g.fillRoundedRectangle (track.withWidth (juce::jmax (5.0f, track.getWidth() * juce::jlimit (0.0f, 1.0f, b.value))), 2.5f);
    }
    r.removeFromTop (12.0f);
    if (r.getHeight() < 60.0f)
        return;
    // Tone: the output's level in the 24 Bark bands, the user's own setting as a line.
    g.setColour (c::textMuted);
    g.setFont (font (9.5f, true));
    g.drawText (card == 0 ? "TONE" : "TONE  (LINE: YOUR SETTING)", r.removeFromTop (14.0f), juce::Justification::centredLeft);
    const auto area = r.withHeight (juce::jmin (r.getHeight(), 150.0f));
    const auto& mine = results.current.spectrumDb;
    const int n = (int) m.spectrumDb.size();
    double top = -1.0e9;
    for (int k = 0; k < n; ++k)
        top = juce::jmax (top, m.spectrumDb[(std::size_t) k], mine[(std::size_t) k]);
    const auto level = [&] (double db) { return area.getBottom() - area.getHeight() * juce::jlimit (0.02f, 1.0f, (float) (1.0 - (top - db) / 60.0)); };
    const float step = area.getWidth() / (float) n;
    g.setColour ((on ? c::accent : c::metalDark).withAlpha (on ? 0.75f : 0.9f));
    for (int k = 0; k < n; ++k)
    {
        const float y = level (m.spectrumDb[(std::size_t) k]);
        g.fillRect (area.getX() + step * (float) k + 0.5f, y, step - 1.0f, area.getBottom() - y);
    }
    if (card > 0 && results.current.ok)
    {
        juce::Path line;
        for (int k = 0; k < n; ++k)
        {
            const juce::Point<float> at (area.getX() + step * ((float) k + 0.5f), level (mine[(std::size_t) k]));
            k == 0 ? line.startNewSubPath (at) : line.lineTo (at);
        }
        g.setColour (c::textSecondary);
        g.strokePath (line, juce::PathStrokeType (1.2f));
    }
}

void ListenPanel::paint (juce::Graphics& g)
{
    g.fillAll (c::background.withAlpha (0.98f));
    g.setColour (c::panelEdge);
    g.drawRect (getLocalBounds().toFloat().reduced (2.0f), 1.0f);
    auto r = getLocalBounds().reduced (20, 16);
    auto top = r.removeFromTop (30);
    g.setColour (c::textPrimary);
    g.setFont (displayFont (20.0f));
    g.drawText ("LISTEN", top.removeFromLeft (110), juce::Justification::centredLeft);
    g.setColour (c::textSecondary);
    g.setFont (font (12.0f));
    g.drawText ("Settings made for your sound, all at the same loudness. Nothing changes until you press KEEP.", top.withTrimmedRight (250), juce::Justification::centredLeft, true);
    r.removeFromTop (8 + 30 + 6);
    g.setColour (c::textSecondary);
    g.drawText (goal == Goal::Reference && referenceName.isNotEmpty() ? "Four amounts, light to heavy, each as close as possible to \"" + referenceName + "\" in tone and density." : juce::String (goalHint (goal)),
                r.removeFromTop (18), juce::Justification::centredLeft, true);

    // Progress of the recording and of the search.
    const auto s = statusArea.toFloat();
    const auto bar = s.withSizeKeepingCentre (s.getWidth(), 10.0f).translated (0.0f, 8.0f);
    float amount = -1.0f;
    juce::String text = message;
    if (stage == Stage::Recording)
    {
        const double t = processor.getCapture().seconds();
        amount = (float) (t / kTakeSeconds);
        text = processor.getCapture().isHearing() ? "Listening: " + juce::String (t, 1) + " of " + juce::String (kTakeSeconds, 0) + " seconds"
                                                  : juce::String ("Play now, the way you want to use it...");
    }
    else if (stage == Stage::Searching)
    {
        amount = processor.getAssist().progress();
        text = "Trying settings on your sound: " + juce::String (juce::roundToInt (100.0f * amount)) + " %";
    }
    else if (text.isEmpty())
        text = stage == Stage::Ready ? "Click a card to hear it (keys 1 to " + juce::String (numCards()) + ")." : "Choose a goal, press LISTEN and play.";
    g.setColour (c::textPrimary);
    g.setFont (font (12.0f));
    g.drawText (text, amount >= 0.0f ? s.withTrimmedBottom (18.0f) : s, juce::Justification::centredLeft, true);
    if (amount >= 0.0f)
    {
        g.setColour (c::panelEdge);
        g.fillRoundedRectangle (bar, 5.0f);
        g.setColour (stage == Stage::Recording ? c::distortion : c::accent);
        g.fillRoundedRectangle (bar.withWidth (juce::jmax (10.0f, bar.getWidth() * juce::jlimit (0.0f, 1.0f, amount))), 5.0f);
    }

    if (stage == Stage::Ready)
    {
        for (int k = 0; k < numCards(); ++k)
            paintCard (g, k);
        g.setColour (c::textSecondary);
        g.setFont (font (12.0f));
        g.drawText (before < 0 ? "Hear two of them, then say which one is better: the next proposals start from your taste."
                               : (answered ? "Thank you. Hear another one to compare it with " + cardName (playing) + "." : juce::String ("WHICH ONE IS BETTER?")),
                    questionArea.withHeight (18), juce::Justification::centredLeft, true);
    }
    else
    {
        g.setColour (c::textMuted);
        g.setFont (font (13.0f));
        g.drawFittedText ("1  Choose what you are after.\n2  Press LISTEN and play for eight seconds.\n3  Compare four settings with your own and keep the one you like."
                              + (learned > 0 ? "\n\nLISTEN knows your taste from " + juce::String (learned) + (learned == 1 ? " answer." : " answers.") : juce::String()),
                          cardArea, juce::Justification::centred, 6);
    }
}

void ListenPanel::mouseDown (const juce::MouseEvent& e)
{
    for (int k = 0; k < numCards(); ++k)
        if (cardBounds (k).contains (e.getPosition()))
            play (k);
}

void ListenPanel::mouseMove (const juce::MouseEvent& e)
{
    int now = -1;
    for (int k = 0; k < numCards(); ++k)
        if (cardBounds (k).contains (e.getPosition()))
            now = k;
    if (now != hovered)
    {
        hovered = now;
        repaint (cardArea);
    }
}

bool ListenPanel::keyPressed (const juce::KeyPress& key)
{
    if (key == juce::KeyPress::escapeKey)
    {
        close();
        if (onClose)
            onClose();
        return true;
    }
    if (key == juce::KeyPress::returnKey && stage == Stage::Ready && playing > 0)
    {
        keepPlaying();
        return true;
    }
    const int digit = key.getKeyCode() - '1';
    if (digit >= 0 && digit < numCards())
    {
        play (digit);
        return true;
    }
    return false;
}

} // namespace zygote::distort::ui
