#include "Plugin/PluginEditor.h"

#include "DSP/Engine/ParamTable.h"
#include "Plugin/PluginProcessor.h"

namespace zygote::distort
{
namespace
{
    namespace c = ui::colours;
    using dsp::DistortionType;

    const char* const kTabNames[] = { "DISTORTION", "DRIVER", "EXCITER", "SATURATOR", "ZHIA", "BANDS", "EQ", "MOD / CAB", "MATRIX", "OUTPUT / QUALITY" };
    constexpr int kEqSubs = 5;
    constexpr int kTabGroup = 0x7ab5, kEqGroup = 0x7ab6, kBandGroup = 0x7ab7;

    std::vector<juce::String> moduleIds (const juce::String& p, std::initializer_list<const char*> specific)
    {
        std::vector<juce::String> ids { p + "On", p + "Bypass", p + "Solo" };
        bool first = true;
        for (const char* s : specific)
        {
            ids.push_back (s);
            if (first)
            {
                // After the type/mode choice: oversampling and channel target choices, then input/drive.
                ids.push_back (p + "Os");
                ids.push_back (p + "Target");
                ids.push_back (p + "Input");
                ids.push_back (p + "Drive");
                first = false;
            }
        }
        ids.push_back (p + "Output");
        ids.push_back (p + "Mix");
        ids.push_back (p + "Harm");
        ids.push_back (p + "LowKeep");
        return ids;
    }

    std::vector<juce::String> eqIds (const juce::String& p)
    {
        std::vector<juce::String> ids;
        for (const char* s : { "EqOn", "HpSlope", "LpSlope", "HpFreq", "LpFreq", "LsFreq", "LsGain", "B1Freq", "B1Gain", "B1Q",
                               "B2Freq", "B2Gain", "B2Q", "HsFreq", "HsGain", "Tilt" })
            ids.push_back (p + s);
        return ids;
    }

    juce::Colour moduleAccent (int m)
    {
        switch (m)
        {
            case 0:  return c::distortion;
            case 1:  return c::driver;
            case 2:  return c::exciter;
            default: return c::saturator;
        }
    }
} // namespace

ZygoteDistortEditor::ZygoteDistortEditor (ZygoteDistortProcessor& p)
    : AudioProcessorEditor (p),
      processor (p),
      presetBar (p.getPresetManager(), p.getValueTreeState()),
      bypass (p.getValueTreeState(), "bypass", "BYPASS", "Bypass with the latency kept: the dry signal is delayed by the plugin latency (5 ms crossfade)."),
      autoGain (p.getValueTreeState(), "autoGain", "AUTO GAIN", ui::tooltipFor ("autoGain")),
      intelligence (p.getValueTreeState(), "intelligence", "ZHIA"),
      monitor (p.getValueTreeState(), "monitor", "MONITOR"),
      topology (p.getValueTreeState(), "topology", "ROUTING"),
      stereoMode (p.getValueTreeState(), "stereoMode", "STEREO"),
      inputGain (p.getValueTreeState(), "inputGain", "Input", c::metalLight, ui::tooltipFor ("inputGain")),
      outputGain (p.getValueTreeState(), "outputGain", "Output", c::metalLight, ui::tooltipFor ("outputGain")),
      globalDrive (p.getValueTreeState(), "globalDrive", "Global Drive", c::highlight, ui::tooltipFor ("globalDrive")),
      harmonics (p.getValueTreeState(), "harmonics", "Harmonics", c::generated, ui::tooltipFor ("harmonics")),
      cleanChords (p.getValueTreeState(), "chordAmount", "Clean Chords", c::zhia, ui::tooltipFor ("chordAmount")),
      driveComp (p.getValueTreeState(), "driveComp", "Drive Comp", c::metalLight, ui::tooltipFor ("driveComp")),
      lowPreserve (p.getValueTreeState(), "lowPreserve", "Low Preserve", c::saturator, ui::tooltipFor ("lowPreserve")),
      mix (p.getValueTreeState(), "mix", "Mix", c::metalLight, ui::tooltipFor ("mix"))
{
    auto& vts = p.getValueTreeState();

    // Pages generated from the parameter table.
    modulePages[0] = std::make_unique<ui::ParamPage> (
        vts, moduleIds ("dist", { "distType", "distThreshold", "distBias", "distSymmetry", "distShape", "distKnee", "distDensity",
                                  "distEvenOdd", "distTone", "distDynamics", "distTransient", "distFeedback", "distFbTone",
                                  "distCeiling", "distBits", "distRate", "distRing", "distChebLock", "distH2", "distH3", "distH4", "distH5", "distH6" }),
        c::distortion);
    modulePages[1] = std::make_unique<ui::ParamPage> (
        vts, moduleIds ("drv", { "drvMode", "drvStages", "drvStageGain", "drvBias", "drvHeadroom", "drvLoad", "drvTone", "drvPresence",
                                 "drvLow", "drvHigh", "drvCompression", "drvSag", "drvFeedback", "drvCoupling" }),
        c::driver);
    modulePages[2] = std::make_unique<ui::ParamPage> (
        vts, moduleIds ("exc", { "excMode", "excAmount", "excOrder", "excEvenOdd", "excShift", "excWidth",
                                 "excDensity", "excDynamic", "excTransient", "excSaturation", "excSoftness" }),
        c::exciter);
    modulePages[3] = std::make_unique<ui::ParamPage> (
        vts, moduleIds ("sat", { "satType", "satAmount", "satBias", "satBalance", "satDensity", "satSoftness", "satHeadroom", "satTilt",
                                 "satLowSat", "satHighSat", "satDynamic", "satNoise", "satWow", "satFlutter" }),
        c::saturator);
    zhiaPage = std::make_unique<ui::ParamPage> (
        vts, std::vector<juce::String> { "budgetOn", "zhiaMasking", "chordFifths", "budgetProfile", "conflictMode", "transientMode", "chordMode", "budget", "conflictThreshold",
                                         "dynamicsAmount", "attackDrive", "sustainDrive", "lowLevel", "peakGuard", "transientAmount" },
        c::zhia, std::vector<juce::String> { "Budget On", "Masking", "Split Fifths" });
    outputPage = std::make_unique<ui::ParamPage> (
        vts, std::vector<juce::String> { "ceilingOn", "multithreading", "offlineQuality", "zeroLatency", "adaa", "osQuality", "adaaOrder", "sendPoint", "monitorModule", "ceiling",
                                         "stereoLink", "harmonicSpread", "channelOffset", "laneBalance", "sendAmount", "returnAmount", "feedback",
                                         "feedbackDelay", "feedbackTone" },
        c::metalLight, std::vector<juce::String> { "Ceiling On", "Threads", "Offline Max", "Zero Latency", "ADAA", "OS Filter" }); // full names in the tooltips
    matrixControls = std::make_unique<ui::ParamPage> (
        vts, std::vector<juce::String> { "lfoSync", "lfo2Sync", "modRetrigger", "morphOn", "lfoDivision", "lfo2Shape", "lfo2Division", "seqDivision",
                                         "lfo2Rate", "seqSteps", "seqGlide", "morph" },
        c::accent, std::vector<juce::String> { "LFO 1 Sync", "LFO 2 Sync", "Retrigger", "Morph", "LFO 1 Div", "LFO 2 Shape", "LFO 2 Div", "Step",
                                               "LFO 2 Rate", "Steps", "Glide", "Morph A-B-C" });
    matrixView = std::make_unique<ui::ModMatrixView> (vts);
    seqView = std::make_unique<ui::StepSequencerView> (vts);
    simplePage = std::make_unique<ui::ParamPage> (
        vts, std::vector<juce::String> { "distOn", "drvOn", "excOn", "satOn", "distType", "drvMode", "excMode", "satType",
                                         "distDrive", "distMix", "drvDrive", "drvMix", "excAmount", "excMix", "satDrive", "satMix" },
        c::highlight, std::vector<juce::String> { "Distortion", "Driver", "Exciter", "Saturator", "Distortion", "Driver", "Exciter", "Saturator",
                                                  "Dist Drive", "Dist Mix", "Drv Drive", "Drv Mix", "Exc Amount", "Exc Mix", "Sat Drive", "Sat Mix" });
    guide = std::make_unique<ui::GuidePanel>();
    guide->onClose = [this] {
        guide->setVisible (false);
        grabKeyboardFocus();
    };
    modCabPage = std::make_unique<ui::ParamPage> (
        vts, std::vector<juce::String> { "sidechain", "lfoShape", "envSource", "cabModel", "lfoRate", "lfoDrive", "lfoMix", "lfoBias",
                                         "envAttack", "envRelease", "envDrive", "envMix", "envBias", "cabMix" },
        c::accent);
    geqControls = std::make_unique<ui::ParamPage> (vts, std::vector<juce::String> { "geqOn", "geqAccurate", "geqBands", "geqPosition" },
                                                   c::accent);
    geqView = std::make_unique<ui::GraphicEqView> (vts);
    {
        std::vector<juce::String> ids { "deqOn" };
        for (int k = 1; k <= 4; ++k)
            for (const char* s : { "On", "Freq", "Q", "Range", "Thresh", "Attack", "Release" })
                ids.push_back ("deq" + juce::String (k) + s);
        eqPages[4] = std::make_unique<ui::ParamPage> (vts, ids, c::accent);
    }
    suggestions = std::make_unique<ui::SuggestionBar> (vts, p.getUndoManager());
    browser = std::make_unique<ui::PresetBrowser> (p.getPresetManager());
    browser->onClose = [this] {
        browser->setVisible (false);
        grabKeyboardFocus();
    };
    listenPanel = std::make_unique<ui::ListenPanel> (p);
    listenPanel->onClose = [this] {
        listenPanel->setVisible (false);
        grabKeyboardFocus();
    };
    listenButton.setTooltip ("Play eight seconds: LISTEN tries dozens of settings on your sound, at the same loudness, and proposes four. It learns your taste from your answers.");
    listenButton.setColour (juce::TextButton::buttonColourId, c::accent.withAlpha (0.45f));
    listenButton.setColour (juce::TextButton::textColourOffId, c::textPrimary);
    listenButton.onClick = [this] { openListen(); };
    adaptToggle.setTooltip ("While ADAPT is on, every preset is set to distort your signal as much as it distorted the sound it was made on, at the loudness of your input. "
                            "It measures once per preset and then stays still.");
    adaptToggle.onClick = [this] {
        processor.setAdaptEnabled (adaptToggle.getToggleState());
        updateAdapt();
    };
    adaptValue.setTooltip ("Measure again on what is playing now (another take, instrument or level).");
    adaptValue.onClick = [this] {
        if (processor.isAdaptEnabled())
            processor.readapt();
        updateAdapt();
    };
    loadIrButton.setTooltip ("Load a cabinet impulse response (WAV, AIFF, FLAC). It is resampled to the session rate; Cabinet switches to User IR.");
    loadIrButton.onClick = [this] {
        irChooser = std::make_unique<juce::FileChooser> ("Load a cabinet impulse response", juce::File(), "*.wav;*.aif;*.aiff;*.flac");
        irChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this] (const juce::FileChooser& fc) {
            const auto f = fc.getResult();
            if (f.existsAsFile() && processor.loadCabinetIr (f))
                if (auto* prm = processor.getValueTreeState().getParameter ("cabModel"))
                    prm->setValueNotifyingHost (prm->convertTo0to1 (6.0f));
        });
    };
    irName.setColour (juce::Label::textColourId, c::textMuted);
    irName.setFont (ui::font (11.0f));
    browseButton.setTooltip ("Browse the presets: search and filter by category and intensity (Ctrl+B).");
    browseButton.onClick = [this] { openBrowser(); };
    scaleButton.setTooltip ("Interface size (75 % to 200 %).");
    scaleButton.onClick = [this] {
        juce::PopupMenu menu;
        for (int pct : { 75, 100, 125, 150, 175, 200 })
            menu.addItem (pct, juce::String (pct) + " %");
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&scaleButton), [this] (int r) {
            if (r > 0)
                setUiScale ((float) r / 100.0f);
        });
    };
    historyButton.setClickingTogglesState (true);
    historyButton.setTooltip ("Show the last ten seconds of budget, trim and conflict activity.");
    historyButton.onClick = [this] {
        showHistory = historyButton.getToggleState();
        zhiaStatus.setVisible (! showHistory);
        history.setVisible (showHistory);
    };

    bandsCommon = std::make_unique<ui::ParamPage> (
        vts, std::vector<juce::String> { "xoverSlope", "bands", "xover1", "xover2", "xover3", "xover4", "xover5", "xover6", "xover7" },
        c::accent, std::vector<juce::String> { "Slope", "Bands", "X1", "X2", "X3", "X4", "X5", "X6", "X7" });
    for (int k = 0; k < 8; ++k)
    {
        const juce::String b = "b" + juce::String (k + 1);
        bandPages[(std::size_t) k] = std::make_unique<ui::ParamPage> (
            vts, std::vector<juce::String> { b + "Solo", b + "Mute", b + "Bypass", b + "Dist", b + "Drv", b + "Exc", b + "Sat", b + "Stereo",
                                             b + "Drive", b + "Mix", b + "Output" },
            c::accent,
            std::vector<juce::String> { "Solo", "Mute", "Bypass", "Dist", "Driver", "Exciter", "Saturator", "Stereo", "Drive", "Mix", "Output" });
    }
    eqPages[0] = std::make_unique<ui::ParamPage> (vts, eqIds ("pre"), c::metalLight);
    eqPages[1] = std::make_unique<ui::ParamPage> (vts, eqIds ("post"), c::metalLight);
    eqPages[2] = std::make_unique<ui::ParamPage> (vts, std::vector<juce::String> { "hEqTilt", "hEqLowCut", "hEqHighCut" }, c::generated);

    for (int t = 0; t < (int) Page::Count; ++t)
    {
        auto& b = tabs[(std::size_t) t];
        b.setButtonText (kTabNames[t]);
        b.setClickingTogglesState (true);
        b.setRadioGroupId (kTabGroup);
        b.setColour (juce::TextButton::buttonOnColourId, c::panelRaised.brighter (0.25f));
        b.onClick = [this, t] {
            if (tabs[(std::size_t) t].getToggleState())
                showPage ((Page) t);
        };
        addAndMakeVisible (b);
    }
    static const char* eqNames[kEqSubs] = { "PRE EQ", "POST EQ", "HARMONIC EQ", "GRAPHIC EQ", "DYNAMIC EQ" };
    static const char* eqTips[kEqSubs] = { "EQ before the band split and the modules (shapes what is driven).",
                                           "EQ after the modules and the band sum (its bells can be dragged on the spectrum).",
                                           "Filters that act only on the generated components.",
                                           "31 / 15 / 10 band graphic EQ, before the modules or at the output.",
                                           "Four-band dynamic EQ at the output." };
    for (int s = 0; s < kEqSubs + 8; ++s)
    {
        auto b = std::make_unique<juce::TextButton> (s < kEqSubs ? juce::String (eqNames[s]) : "BAND " + juce::String (s - kEqSubs + 1));
        b->setClickingTogglesState (true);
        b->setRadioGroupId (s < kEqSubs ? kEqGroup : kBandGroup);
        b->setColour (juce::TextButton::buttonOnColourId, c::panelRaised.brighter (0.25f));
        b->setTooltip (s < kEqSubs ? juce::String (eqTips[s]) : "Band " + juce::String (s - kEqSubs + 1) + " settings (band 1 is the lowest).");
        b->onClick = [this, s] {
            if (subButtons[(std::size_t) s]->getToggleState())
                showSubPage (s < kEqSubs ? s : s - kEqSubs);
        };
        addAndMakeVisible (*b);
        subButtons.push_back (std::move (b));
    }
    subButtons[0]->setToggleState (true, juce::dontSendNotification);
    subButtons[(std::size_t) kEqSubs]->setToggleState (true, juce::dontSendNotification);

    for (auto& pg : modulePages)
        addChildComponent (*pg);
    for (auto& pg : eqPages)
        if (pg != nullptr)
            addChildComponent (*pg);
    addChildComponent (*modCabPage);
    addChildComponent (*geqControls);
    addChildComponent (*geqView);
    addChildComponent (loadIrButton);
    addChildComponent (irName);
    addChildComponent (history);
    for (auto& pg : bandPages)
        addChildComponent (*pg);
    addChildComponent (*zhiaPage);
    addChildComponent (*outputPage);
    addChildComponent (*bandsCommon);
    addChildComponent (*matrixControls);
    addChildComponent (*matrixView);
    addChildComponent (*seqView);
    addChildComponent (*simplePage);
    addChildComponent (scopeView);

    // Right-hand display: measured harmonics, oscilloscope or transfer curve.
    static const char* const panelNames[3] = { "HARMONICS", "SCOPE", "TRANSFER" };
    static const char* const panelTips[3] = { "Harmonics of the current settings, measured with test tones.",
                                              "Oscilloscope: input (aligned with the latency) and output waveforms.",
                                              "Transfer curve: the output against the aligned input (the whole chain, dynamics included)." };
    for (int k = 0; k < 3; ++k)
    {
        auto& b = panelModes[(std::size_t) k];
        b.setButtonText (panelNames[k]);
        b.setClickingTogglesState (true);
        b.setRadioGroupId (0x7ab9);
        b.setColour (juce::TextButton::buttonOnColourId, c::panelRaised.brighter (0.25f));
        b.setTooltip (panelTips[k]);
        b.onClick = [this, k] {
            if (panelModes[(std::size_t) k].getToggleState())
                setPanelMode (k);
        };
        addAndMakeVisible (b);
    }
    panelModes[0].setToggleState (true, juce::dontSendNotification);

    // Analysis view of the spectrum (never changes what is heard).
    viewBox.addItem ("VIEW: Output", 1);
    for (int b = 0; b < 8; ++b)
        viewBox.addItem ("VIEW: Band " + juce::String (b + 1), 10 + b);
    for (int b = 0; b < 8; ++b)
        viewBox.addItem ("VIEW: Band " + juce::String (b + 1) + " generated", 20 + b);
    static const char* const engines[4] = { "Distortion", "Driver", "Exciter", "Saturator" };
    for (int m = 0; m < 4; ++m)
        viewBox.addItem (juce::String ("VIEW: ") + engines[m] + " harmonics", 30 + m);
    viewBox.setSelectedId (1, juce::dontSendNotification);
    viewBox.setTooltip ("What the spectrum's output curve shows: the output, one band, one band's generated part, or one engine's own "
                        "harmonics (all bands). The sound never changes.");
    viewBox.onChange = [this] { applyAnalysisView(); };
    addAndMakeVisible (viewBox);
    readouts.onResetIntegrated = [this] { processor.resetIntegratedLoudness(); };
    readouts.setTooltip ("Click to restart the integrated loudness (LUFS-I) measurements.");

    modeButton.setTooltip ("Simple: the essential controls of every engine on one page. Advanced: every page and setting.");
    modeButton.onClick = [this] { setSimpleMode (! simpleMode); };
    guideButton.setTooltip ("Open the integrated guide (F1).");
    guideButton.onClick = [this] { openGuide(); };
    addChildComponent (*guide);
    addChildComponent (*listenPanel);

    // Header buttons.
    for (int s = 0; s < 3; ++s)
    {
        auto& b = abButtons[(std::size_t) s];
        b.setButtonText (juce::String::charToString ((juce::juce_wchar) ('A' + s)));
        b.setClickingTogglesState (true);
        b.setRadioGroupId (0x7ab8);
        b.setColour (juce::TextButton::buttonOnColourId, c::accent.withAlpha (0.55f));
        b.setToggleState (processor.getActiveAB() == s, juce::dontSendNotification);
        b.setTooltip ("Comparison slot " + b.getButtonText()
                      + ". Switching slots swaps every setting, the routing included; it is one undo step.");
        b.setTitle ("Comparison slot " + b.getButtonText());
        b.onClick = [this, s] {
            if (abButtons[(std::size_t) s].getToggleState())
                processor.selectAB (s);
        };
    }
    abCopy.setTooltip ("Copy the current settings to another comparison slot.");
    abCopy.onClick = [this] {
        juce::PopupMenu menu;
        for (int s = 0; s < 3; ++s)
            menu.addItem (s + 1, "Copy to " + juce::String::charToString ((juce::juce_wchar) ('A' + s)), s != processor.getActiveAB());
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&abCopy), [this] (int r) {
            if (r > 0)
                processor.copyABTo (r - 1);
        });
    };
    undoButton.setTooltip ("Undo the last change (Ctrl+Z).");
    redoButton.setTooltip ("Redo (Ctrl+Y).");
    undoButton.onClick = [this] { processor.getUndoManager().undo(); };
    redoButton.onClick = [this] { processor.getUndoManager().redo(); };

    // Routing editing.
    routingGraph.onSelect = [this] (int m) {
        selectedModule = m;
        showPage ((Page) m);
    };
    routingGraph.onMove = [this] (int m, int index, int lane) { moveModule (m, index, lane); };
    routingGraph.setWantsKeyboardFocus (true);
    routingGraph.setTitle ("Module routing");
    routingGraph.setDescription ("Drag a module to reorder it (or between lanes). Left and Right select, Ctrl+Left / Right move, L switches the lane.");
    spectrum.attach (vts);
    moveLeft.setTooltip ("Move the selected module earlier in the chain.");
    moveRight.setTooltip ("Move the selected module later in the chain.");
    laneButton.setTooltip ("Move the selected module to the other lane (Split routing).");
    moveLeft.onClick = [this] { moveSelected (-1); };
    moveRight.onClick = [this] { moveSelected (1); };
    laneButton.onClick = [this] { toggleSelectedLane(); };

    for (juce::Component* comp : std::initializer_list<juce::Component*> {
             &presetBar, &abButtons[0], &abButtons[1], &abButtons[2], &abCopy, &undoButton, &redoButton, &bypass, &autoGain, &intelligence, &monitor, &topology,
             &stereoMode, &inputMeter, &outputMeter, &inputGain, &outputGain, &spectrum, &harmonicPanel,
             &routingGraph, &moveLeft, &moveRight, &laneButton, &zhiaStatus, &readouts, &globalDrive, &harmonics, &cleanChords, &driveComp,
             &lowPreserve, &mix, &browseButton, &scaleButton, &historyButton, &modeButton, &guideButton, &listenButton, &adaptToggle, &adaptValue })
        addAndMakeVisible (comp);
    addChildComponent (*suggestions);
    addChildComponent (*browser);
    setFocusContainerType (juce::Component::FocusContainerType::keyboardFocusContainer);
    setTitle ("ZYGOTE DISTORT");

    for (auto& b : specBuf)
        b.assign ((std::size_t) ui::SpectrumView::kFftSize, 0.0f);

    // After the children exist, so that every child (e.g. slider text boxes) is rebuilt with it.
    setLookAndFeel (&lookAndFeel);
    addMouseListener (this, true);
    setWantsKeyboardFocus (true);
    tabs[(std::size_t) page].setToggleState (true, juce::dontSendNotification);
    updatePageVisibility();
    setResizable (true, true);
    setResizeLimits (900, 615, 2400, 1640);
    setUiScale (juce::jlimit (0.75f, 2.0f, (float) (double) processor.getValueTreeState().state.getProperty ("uiScale", 1.0)));
    setSimpleMode (processor.getValueTreeState().state.getProperty ("uiMode", "advanced").toString() == "simple");
    startTimerHz (30);
}

void ZygoteDistortEditor::setSimpleMode (bool simple)
{
    simpleMode = simple;
    processor.getValueTreeState().state.setProperty ("uiMode", simple ? "simple" : "advanced", nullptr);
    modeButton.setButtonText (simple ? "SIMPLE" : "ADVANCED");
    updatePageVisibility();
    resized();
}

ui::ListenPanel& ZygoteDistortEditor::openListen()
{
    listenPanel->setBounds (getLocalBounds().reduced (getWidth() / 24, getHeight() / 14));
    listenPanel->setVisible (true);
    listenPanel->toFront (true);
    listenPanel->open();
    return *listenPanel;
}

void ZygoteDistortEditor::updateAdapt()
{
    using State = ZygoteDistortProcessor::AdaptState;
    adaptToggle.setToggleState (processor.isAdaptEnabled(), juce::dontSendNotification);
    juce::String text;
    switch (processor.getAdaptState())
    {
        case State::Off:         text = "off"; break;
        case State::NoTarget:    text = "load a preset"; break;
        case State::Hearing:     text = "play now..."; break;
        case State::Measuring:   text = "measuring..."; break;
        case State::NotPossible: text = "not for this one"; break;
        case State::Done:
        {
            const float db = rawValue ("adapt");
            text = (db >= 0.05f ? "+" : "") + juce::String (db, 1) + " dB";
            break;
        }
    }
    adaptValue.setButtonText (text);
    adaptValue.setEnabled (processor.isAdaptEnabled());
}

void ZygoteDistortEditor::openGuide()
{
    guide->setBounds (getLocalBounds().reduced (getWidth() / 8, getHeight() / 10));
    guide->setVisible (true);
    guide->toFront (true);
    guide->grabKeyboardFocus();
}

void ZygoteDistortEditor::setPanelMode (int mode)
{
    panelMode = juce::jlimit (0, 2, mode);
    for (int k = 0; k < 3; ++k)
        panelModes[(std::size_t) k].setToggleState (k == panelMode, juce::dontSendNotification);
    harmonicPanel.setVisible (panelMode == 0);
    scopeView.setVisible (panelMode != 0);
    scopeView.setMode (panelMode == 2 ? ui::ScopeView::Mode::Transfer : ui::ScopeView::Mode::Scope);
}

void ZygoteDistortEditor::applyAnalysisView()
{
    using Kind = dsp::ZhiaEngine::AnalysisKind;
    const int id = viewBox.getSelectedId();
    if (id >= 30)
        processor.setAnalysisView (Kind::ModuleGenerated, -1, id - 30);
    else if (id >= 20)
        processor.setAnalysisView (Kind::BandGenerated, id - 20, 0);
    else if (id >= 10)
        processor.setAnalysisView (Kind::BandOutput, id - 10, 0);
    else
        processor.setAnalysisView (Kind::Output, -1, 0);
}

ZygoteDistortEditor::~ZygoteDistortEditor()
{
    stopTimer();
    removeMouseListener (this);
    setLookAndFeel (nullptr);
}

float ZygoteDistortEditor::rawValue (const char* id) const
{
    if (auto* v = processor.getValueTreeState().getRawParameterValue (id))
        return v->load (std::memory_order_relaxed);
    return 0.0f;
}

void ZygoteDistortEditor::setUiScale (float scale)
{
    processor.getValueTreeState().state.setProperty ("uiScale", scale, nullptr);
    scaleButton.setButtonText (juce::String (juce::roundToInt (scale * 100.0f)) + "%");
    setSize (juce::roundToInt (1200.0f * scale), juce::roundToInt (820.0f * scale));
}

void ZygoteDistortEditor::openBrowser()
{
    browser->setBounds (getLocalBounds().reduced (getWidth() / 10, getHeight() / 10));
    browser->setVisible (true);
    browser->toFront (true);
    browser->open();
}

void ZygoteDistortEditor::moveModule (int module, int index, int lane)
{
    auto order = processor.getOrder();
    auto lanes = processor.getLanes();
    std::vector<dsp::ModuleId> rest;
    for (auto id : order)
        if ((int) id != module)
            rest.push_back (id);
    rest.insert (rest.begin() + juce::jlimit (0, (int) rest.size(), index), (dsp::ModuleId) module);
    for (int k = 0; k < dsp::kNumModules; ++k)
        order[(std::size_t) k] = rest[(std::size_t) k];
    lanes[(std::size_t) module] = juce::jlimit (0, 1, lane);
    selectedModule = module;
    processor.setRouting (order, lanes);
}

void ZygoteDistortEditor::showPage (Page newPage)
{
    page = newPage;
    for (int t = 0; t < (int) Page::Count; ++t)
        tabs[(std::size_t) t].setToggleState (t == (int) page, juce::dontSendNotification);
    if ((int) page < 4)
        selectedModule = (int) page;
    updatePageVisibility();
    resized();
}

void ZygoteDistortEditor::showSubPage (int index)
{
    if (page == Page::Eq)
        eqSub = juce::jlimit (0, kEqSubs - 1, index);
    else if (page == Page::Bands)
        bandSub = juce::jlimit (0, 7, index);
    for (int s = 0; s < kEqSubs; ++s)
        subButtons[(std::size_t) s]->setToggleState (s == eqSub, juce::dontSendNotification);
    for (int s = 0; s < 8; ++s)
        subButtons[(std::size_t) (s + kEqSubs)]->setToggleState (s == bandSub, juce::dontSendNotification);
    updatePageVisibility();
    resized();
}

void ZygoteDistortEditor::updatePageVisibility()
{
    // Simple mode: one page with the essentials, no tabs.
    const bool adv = ! simpleMode;
    for (auto& t : tabs)
        t.setVisible (adv);
    simplePage->setVisible (simpleMode);
    for (int m = 0; m < 4; ++m)
        modulePages[(std::size_t) m]->setVisible (adv && (int) page == m);
    zhiaPage->setVisible (adv && page == Page::Zhia);
    outputPage->setVisible (adv && page == Page::Output);
    bandsCommon->setVisible (adv && page == Page::Bands);
    for (int k = 0; k < 8; ++k)
        bandPages[(std::size_t) k]->setVisible (adv && page == Page::Bands && k == bandSub);
    for (int k = 0; k < kEqSubs; ++k)
        if (eqPages[(std::size_t) k] != nullptr)
            eqPages[(std::size_t) k]->setVisible (adv && page == Page::Eq && k == eqSub);
    geqControls->setVisible (adv && page == Page::Eq && eqSub == 3);
    geqView->setVisible (adv && page == Page::Eq && eqSub == 3);
    modCabPage->setVisible (adv && page == Page::ModCab);
    loadIrButton.setVisible (adv && page == Page::ModCab);
    irName.setVisible (adv && page == Page::ModCab);
    matrixControls->setVisible (adv && page == Page::Matrix);
    matrixView->setVisible (adv && page == Page::Matrix);
    seqView->setVisible (adv && page == Page::Matrix);
    for (int s = 0; s < kEqSubs + 8; ++s)
        subButtons[(std::size_t) s]->setVisible (adv && (s < kEqSubs ? page == Page::Eq : page == Page::Bands));
}

void ZygoteDistortEditor::moveSelected (int direction)
{
    auto order = processor.getOrder();
    const auto lanes = processor.getLanes();
    int pos = 0;
    for (int k = 0; k < dsp::kNumModules; ++k)
        if ((int) order[(std::size_t) k] == selectedModule)
            pos = k;
    const int target = juce::jlimit (0, dsp::kNumModules - 1, pos + direction);
    if (target == pos)
        return;
    std::swap (order[(std::size_t) pos], order[(std::size_t) target]);
    processor.setRouting (order, lanes);
}

void ZygoteDistortEditor::toggleSelectedLane()
{
    auto lanes = processor.getLanes();
    lanes[(std::size_t) selectedModule] = 1 - lanes[(std::size_t) selectedModule];
    processor.setRouting (processor.getOrder(), lanes);
}

bool ZygoteDistortEditor::keyPressed (const juce::KeyPress& key)
{
    const auto mods = key.getModifiers();
    if (mods.isCommandDown() && key.getKeyCode() == 'Z')
    {
        if (mods.isShiftDown())
            processor.getUndoManager().redo();
        else
            processor.getUndoManager().undo();
        return true;
    }
    if (mods.isCommandDown() && key.getKeyCode() == 'Y')
    {
        processor.getUndoManager().redo();
        return true;
    }
    if (mods.isCommandDown() && key.getKeyCode() == 'B')
    {
        openBrowser();
        return true;
    }
    if (mods.isCommandDown() && key.getKeyCode() == 'L')
    {
        openListen();
        return true;
    }
    if (mods.isCommandDown() && key.getKeyCode() >= '1' && key.getKeyCode() <= '9') // Ctrl+1..9: pages
    {
        showPage ((Page) juce::jlimit (0, (int) Page::Count - 1, key.getKeyCode() - '1'));
        return true;
    }
    if (mods.isCommandDown() && key.getKeyCode() == '0') // Ctrl+0: the tenth page
    {
        showPage ((Page) juce::jlimit (0, (int) Page::Count - 1, 9));
        return true;
    }
    if (key == juce::KeyPress::F1Key)
    {
        openGuide();
        return true;
    }
    return false;
}

void ZygoteDistortEditor::mouseDown (const juce::MouseEvent&)
{
    // Every gesture (knob drag, preset load, toggle) becomes one undo step.
    processor.getUndoManager().beginNewTransaction();
}

void ZygoteDistortEditor::paint (juce::Graphics& g)
{
    g.fillAll (c::background);
    juce::ColourGradient vignette (juce::Colour (0xff1b1e23), (float) getWidth() * 0.5f, 0.0f, c::background, (float) getWidth() * 0.5f,
                                   (float) getHeight(), false);
    g.setGradientFill (vignette);
    g.fillRect (getLocalBounds());

    auto h = headerArea.toFloat().withTrimmedLeft (18.0f);
    auto titleArea = h.removeFromTop (h.getHeight() * 0.64f);
    g.setColour (c::textPrimary);
    g.setFont (ui::displayFont (headerArea.getHeight() * 0.42f));
    g.drawText ("ZYGOTE DISTORT", titleArea.withTrimmedTop (headerArea.getHeight() * 0.08f), juce::Justification::bottomLeft);
    g.setColour (c::textMuted);
    g.setFont (ui::font (headerArea.getHeight() * 0.19f, true));
    g.drawText (juce::String (juce::CharPointer_UTF8 ("HARMONIC INTELLIGENCE  \xc2\xb7  ZHIA")), h, juce::Justification::topLeft);
    g.setColour (c::panelEdge);
    g.drawHorizontalLine (headerArea.getBottom(), 0.0f, (float) getWidth());
}

void ZygoteDistortEditor::resized()
{
    auto r = getLocalBounds();
    const float sy = (float) getHeight() / 820.0f;
    auto px = [sy] (float v) { return juce::roundToInt (v * sy); };

    headerArea = r.removeFromTop (px (56.0f));
    {
        // Presets take what the fixed controls leave: the name must always be readable.
        auto h = headerArea.reduced (px (14.0f), px (12.0f));
        h.removeFromLeft (px (212.0f)); // the title
        bypass.setBounds (h.removeFromRight (px (92.0f)));
        h.removeFromRight (px (6.0f));
        autoGain.setBounds (h.removeFromRight (px (112.0f)));
        h.removeFromRight (px (10.0f));
        modeButton.setBounds (h.removeFromRight (px (82.0f)));
        h.removeFromRight (px (10.0f));
        abCopy.setBounds (h.removeFromRight (px (52.0f)));
        h.removeFromRight (px (4.0f));
        for (int s = 2; s >= 0; --s)
        {
            abButtons[(std::size_t) s].setBounds (h.removeFromRight (px (28.0f)));
            h.removeFromRight (px (2.0f));
        }
        h.removeFromRight (px (8.0f));
        browseButton.setBounds (h.removeFromRight (px (68.0f)));
        h.removeFromRight (px (6.0f));
        presetBar.setBounds (h.reduced (0, px (1.0f)));
        if (listenPanel->isVisible())
            listenPanel->setBounds (getLocalBounds().reduced (getWidth() / 24, getHeight() / 14));
        if (browser->isVisible())
            browser->setBounds (getLocalBounds().reduced (getWidth() / 10, getHeight() / 10));
        if (guide->isVisible())
            guide->setBounds (getLocalBounds().reduced (getWidth() / 8, getHeight() / 10));
    }

    r.reduce (px (14.0f), px (8.0f));
    {
        auto row = r.removeFromTop (px (28.0f));
        const float total = 1160.0f;
        const int fullWidth = row.getWidth();
        auto take = [&] (float w) { return row.removeFromLeft (juce::roundToInt (w * (float) fullWidth / total)); };
        intelligence.setBounds (take (232.0f).reduced (0, px (1.0f)));
        monitor.setBounds (take (226.0f).reduced (0, px (1.0f)));
        topology.setBounds (take (212.0f).reduced (0, px (1.0f)));
        stereoMode.setBounds (take (212.0f).reduced (0, px (1.0f)));
        row.removeFromLeft (px (10.0f));
        const int w = row.getWidth() / 4;
        for (auto* button : { &undoButton, &redoButton, &guideButton, &scaleButton })
            button->setBounds (row.removeFromLeft (w).reduced (px (2.0f), px (1.0f)));
    }
    r.removeFromTop (px (8.0f));

    // Pages at the bottom.
    auto pageArea = r.removeFromBottom (px (196.0f));
    r.removeFromBottom (px (4.0f));
    {
        auto tabRow = r.removeFromBottom (px (26.0f));
        const int w = tabRow.getWidth() / (int) Page::Count;
        for (int t = 0; t < (int) Page::Count; ++t)
            tabs[(std::size_t) t].setBounds (tabRow.removeFromLeft (w).reduced (px (2.0f), 0));
    }
    r.removeFromBottom (px (6.0f));
    if (simpleMode)
        simplePage->setBounds (pageArea.reduced (px (4.0f), px (4.0f)));
    {
        auto area = pageArea.reduced (px (4.0f), px (4.0f));
        if (page == Page::Eq || page == Page::Bands)
        {
            auto sub = area.removeFromTop (px (24.0f));
            area.removeFromTop (px (6.0f));
            const int first = page == Page::Eq ? 0 : kEqSubs, count = page == Page::Eq ? kEqSubs : 8;
            const int w = juce::jmin (px (130.0f), sub.getWidth() / count);
            for (int s = 0; s < count; ++s)
                subButtons[(std::size_t) (first + s)]->setBounds (sub.removeFromLeft (w).reduced (px (2.0f), 0));
        }
        switch (page)
        {
            case Page::Distortion:
            case Page::Driver:
            case Page::Exciter:
            case Page::Saturator: modulePages[(std::size_t) page]->setBounds (area); break;
            case Page::Zhia: zhiaPage->setBounds (area); break;
            case Page::Output: outputPage->setBounds (area.withWidth (juce::jmin (area.getWidth(), px (1000.0f)))); break;
            case Page::Eq:
                if (eqSub == 3)
                {
                    geqControls->setBounds (area.removeFromLeft (px (340.0f)));
                    area.removeFromLeft (px (8.0f));
                    geqView->setBounds (area);
                }
                else
                    eqPages[(std::size_t) eqSub]->setBounds (eqSub == 2 ? area.withWidth (juce::jmin (area.getWidth(), px (420.0f))) : area);
                break;
            case Page::ModCab:
            {
                auto side = area.removeFromRight (px (170.0f));
                loadIrButton.setBounds (side.removeFromTop (px (30.0f)).reduced (px (4.0f), 0));
                side.removeFromTop (px (6.0f));
                irName.setBounds (side.removeFromTop (px (22.0f)));
                modCabPage->setBounds (area);
                break;
            }
            case Page::Matrix:
            {
                matrixView->setBounds (area.removeFromLeft (juce::roundToInt ((float) area.getWidth() * 0.46f)));
                area.removeFromLeft (px (8.0f));
                seqView->setBounds (area.removeFromLeft (juce::roundToInt ((float) area.getWidth() * 0.40f)));
                area.removeFromLeft (px (8.0f));
                matrixControls->setBounds (area);
                break;
            }
            case Page::Bands:
            {
                auto common = area.removeFromLeft (juce::roundToInt ((float) area.getWidth() * 0.55f));
                area.removeFromLeft (px (10.0f));
                bandsCommon->setBounds (common);
                bandPages[(std::size_t) bandSub]->setBounds (area);
                break;
            }
            case Page::Count: break;
        }
    }

    // Side columns: meters and input / output gain.
    auto left = r.removeFromLeft (px (78.0f));
    inputGain.setBounds (left.removeFromBottom (px (92.0f)));
    inputMeter.setBounds (left.reduced (0, px (2.0f)));
    r.removeFromLeft (px (10.0f));
    auto right = r.removeFromRight (px (78.0f));
    outputGain.setBounds (right.removeFromBottom (px (92.0f)));
    outputMeter.setBounds (right.reduced (0, px (2.0f)));
    r.removeFromRight (px (10.0f));

    // Centre: main knobs, readouts, routing + status, displays.
    {
        auto knobs = r.removeFromBottom (px (92.0f));
        auto assistant = knobs.removeFromRight (px (196.0f)).reduced (px (6.0f), px (12.0f));
        listenButton.setBounds (assistant.removeFromTop (px (34.0f)));
        assistant.removeFromTop (px (6.0f));
        adaptToggle.setBounds (assistant.removeFromLeft (px (82.0f)));
        adaptValue.setBounds (assistant.reduced (0, px (2.0f)));
        const int bigW = juce::jmin (knobs.getWidth() / 5, px (140.0f));
        const int smallW = (knobs.getWidth() - bigW) / 5;
        globalDrive.setBounds (knobs.removeFromLeft (bigW));
        for (auto* knob : { &harmonics, &cleanChords, &driveComp, &lowPreserve, &mix })
            knob->setBounds (knobs.removeFromLeft (smallW).reduced (0, px (6.0f)));
    }
    r.removeFromBottom (px (6.0f));
    readouts.setBounds (r.removeFromBottom (px (24.0f)));
    if (suggestions->isVisible())
    {
        r.removeFromBottom (px (4.0f));
        suggestions->setBounds (r.removeFromBottom (px (40.0f)));
    }
    r.removeFromBottom (px (6.0f));
    {
        auto row = r.removeFromBottom (px (118.0f));
        auto statusArea = row.removeFromRight (juce::roundToInt ((float) row.getWidth() * 0.42f));
        zhiaStatus.setBounds (statusArea);
        history.setBounds (statusArea);
        row.removeFromRight (px (6.0f));
        auto buttons = row.removeFromRight (px (74.0f));
        const int bh = juce::jmin (px (24.0f), buttons.getHeight() / 4 - px (4.0f));
        buttons = buttons.withSizeKeepingCentre (buttons.getWidth(), bh * 4 + px (16.0f));
        auto arrows = buttons.removeFromTop (bh);
        moveLeft.setBounds (arrows.removeFromLeft (arrows.getWidth() / 2).reduced (px (1.0f), 0));
        moveRight.setBounds (arrows.reduced (px (1.0f), 0));
        buttons.removeFromTop (px (8.0f));
        laneButton.setBounds (buttons.removeFromTop (bh));
        buttons.removeFromTop (px (8.0f));
        historyButton.setBounds (buttons.removeFromTop (bh));
        row.removeFromRight (px (6.0f));
        routingGraph.setBounds (row);
    }
    r.removeFromBottom (px (6.0f));
    {
        auto side = r.removeFromRight (juce::jmin (px (340.0f), juce::roundToInt ((float) r.getWidth() * 0.36f)));
        auto modes = side.removeFromTop (px (22.0f));
        const int w = modes.getWidth() / 3;
        for (int k = 0; k < 3; ++k)
            panelModes[(std::size_t) k].setBounds (modes.removeFromLeft (w).reduced (px (1.0f), 0));
        side.removeFromTop (px (4.0f));
        harmonicPanel.setBounds (side);
        scopeView.setBounds (side);
    }
    r.removeFromRight (px (6.0f));
    {
        auto top = r.removeFromTop (px (22.0f));
        viewBox.setBounds (top.removeFromLeft (juce::jmin (px (260.0f), top.getWidth())));
        r.removeFromTop (px (4.0f));
    }
    spectrum.setBounds (r);
}

void ZygoteDistortEditor::requestAnalysisIfChanged()
{
    const auto& params = processor.getParameters();
    std::vector<float> values;
    values.reserve ((std::size_t) params.size());
    for (auto* prm : params)
        values.push_back (prm->getValue());
    std::uint32_t routing = 0;
    const auto order = processor.getOrder();
    const auto lanes = processor.getLanes();
    for (int k = 0; k < dsp::kNumModules; ++k)
        routing |= ((std::uint32_t) order[(std::size_t) k] << (4 * k)) | ((std::uint32_t) lanes[(std::size_t) k] << (16 + k));
    if (values == lastAnalysedValues && routing == lastAnalysedRouting)
        return;
    lastAnalysedValues = std::move (values);
    lastAnalysedRouting = routing;
    processor.getAnalyzer().request (processor.snapshotParameters(), processor.getCurrentSampleRate());
}

void ZygoteDistortEditor::refreshFromProcessor()
{
    auto& m = processor.getMetersForReading();
    constexpr float dt = 1.0f / 30.0f;
    constexpr auto relaxed = std::memory_order_relaxed;
    const int ch = m.numChannels.load (relaxed);
    inputMeter.push (MeterState::take (m.inputPeak[0]), MeterState::take (m.inputPeak[1]), ch, dt);
    const float outPeak0 = MeterState::take (m.outputPeak[0]), outPeak1 = MeterState::take (m.outputPeak[1]);
    outputMeter.push (outPeak0, outPeak1, ch, dt);

    const double fs = processor.getCurrentSampleRate();
    {
        std::array<float*, TapRing::kStreams> dst {};
        for (int s = 0; s < TapRing::kStreams; ++s)
            dst[(std::size_t) s] = specBuf[(std::size_t) s].data();
        processor.getTaps().readLatest (dst, ui::SpectrumView::kFftSize);
        // The output curve shows the analysis view when one is chosen.
        const bool view = viewBox.getSelectedId() != 1;
        spectrum.push ({ specBuf[0].data(), specBuf[1].data() }, { specBuf[view ? 6 : 2].data(), specBuf[view ? 7 : 3].data() },
                       { specBuf[4].data(), specBuf[5].data() }, fs);
        if (scopeView.isVisible())
            scopeView.push (specBuf[0].data(), specBuf[1].data(), specBuf[2].data(), specBuf[3].data(), ui::SpectrumView::kFftSize,
                            m.latency.load (relaxed), fs);
    }

    ui::ReadoutStrip::State rs;
    rs.inLufs = m.inLufsS.load (relaxed);
    rs.outLufs = m.outLufsS.load (relaxed);
    rs.crestIn = m.crestIn.load (relaxed);
    rs.crestOut = m.crestOut.load (relaxed);
    rs.correlation = m.correlation.load (relaxed);
    rs.harmonicRatioDb = m.generatedDb.load (relaxed);
    rs.budgetReductionDb = m.budgetReductionDb.load (relaxed);
    rs.autoGainDb = m.autoGainDb.load (relaxed);
    rs.autoGainOn = rawValue ("autoGain") > 0.5f;
    rs.latency = m.latency.load (relaxed);
    rs.sampleRate = fs;
    rs.centroidHz = m.centroidHz.load (relaxed);
    {
        const float tp = MeterState::take (m.outTruePeak);
        tpHold = juce::jmax (tp, tpHold * 0.97f); // a short hold so the readout can be read
        rs.outTruePeakDb = juce::Decibels::gainToDecibels (tpHold, -120.0f);
    }
    rs.inLufsI = m.inLufsI.load (relaxed);
    rs.outLufsI = m.outLufsI.load (relaxed);
    readouts.setState (rs);

    ui::ZhiaStatusView::State zs;
    zs.mode = (dsp::IntelligenceMode) juce::roundToInt (rawValue ("intelligence"));
    zs.budgetOn = rawValue ("budgetOn") > 0.5f;
    zs.budgetDb = rawValue ("budget");
    zs.budgetRatioDb = m.budgetRatioDb.load (relaxed);
    zs.budgetReductionDb = m.budgetReductionDb.load (relaxed);
    zs.budgetTrimDb = m.budgetTrimDb.load (relaxed);
    zs.conflict = (dsp::ConflictMode) juce::roundToInt (rawValue ("conflictMode"));
    zs.conflictThresholdDb = rawValue ("conflictThreshold");
    for (int k = 0; k < 4; ++k)
    {
        zs.excessDb[(std::size_t) k] = m.conflictExcessDb[(std::size_t) k].load (relaxed);
        zs.gainDb[(std::size_t) k] = m.conflictGainDb[(std::size_t) k].load (relaxed);
    }
    zs.transient = (dsp::TransientMode) juce::roundToInt (rawValue ("transientMode"));
    zs.exciterAdaptive = m.exciterAdaptive.load (relaxed);
    zs.exciterOn = rawValue ("excOn") > 0.5f;
    zs.harmonicRatioDb = m.generatedDb.load (relaxed);
    zs.budgetProfile = (dsp::BudgetProfile) juce::roundToInt (rawValue ("budgetProfile"));
    zs.source = m.source.load (relaxed);
    zs.sourceConfidence = m.sourceConfidence.load (relaxed);
    zs.maskingOn = m.maskingOn.load (relaxed);
    zs.maskedShare = m.maskedShare.load (relaxed);
    zs.audibleDb = m.audibleDb.load (relaxed);
    zs.chordsOn = m.chordsOn.load (relaxed);
    if (zs.chordsOn)
    {
        zs.chordTrust = m.chordTrust.load (relaxed);
        const int count = juce::jlimit (0, dsp::ChordSplitter::kMaxNotes, m.chordNotes.load (relaxed));
        for (int k = 0; k < count; ++k)
            zs.chord.push_back ({ m.chordHz[(std::size_t) k].load (relaxed), m.chordStream[(std::size_t) k].load (relaxed) });
    }
    updateAdapt();
    zhiaStatus.setState (zs);
    if (matrixView->isVisible())
    {
        std::array<float, 8> sv {};
        for (int k = 0; k < 8; ++k)
            sv[(std::size_t) k] = m.modValue[(std::size_t) k].load (relaxed);
        matrixView->refresh (sv, m.modActive.load (relaxed));
        seqView->setCurrentStep (m.seqStep.load (relaxed));
    }
    {
        float worstConflict = 0.0f;
        for (int k = 0; k < 4; ++k)
            worstConflict = juce::jmin (worstConflict, zs.gainDb[(std::size_t) k]);
        history.push (zs.budgetReductionDb, zs.budgetTrimDb, worstConflict);
        ui::SuggestionBar::State ss;
        ss.assisted = zs.mode == dsp::IntelligenceMode::Assisted;
        ss.budgetOn = zs.budgetOn;
        ss.budgetDb = zs.budgetDb;
        ss.budgetRatioDb = zs.budgetRatioDb;
        ss.generatedDb = zs.harmonicRatioDb;
        ss.crestIn = rs.crestIn;
        ss.crestOut = rs.crestOut;
        ss.inLufs = rs.inLufs;
        ss.outLufs = rs.outLufs;
        ss.autoGainOn = rs.autoGainOn;
        ss.ceilingOn = rawValue ("ceilingOn") > 0.5f;
        ss.outPeak = juce::jmax (outPeak0, outPeak1);
        ss.conflictExcessDb = zs.excessDb;
        ss.conflictMode = (int) zs.conflict;
        ss.transientMode = (int) zs.transient;
        ss.lowPreserveHz = rawValue ("lowPreserve");
        const bool wasVisible = suggestions->isVisible();
        suggestions->setState (ss);
        if (wasVisible != suggestions->isVisible())
            resized();
        const int mon = juce::roundToInt (rawValue ("monitor"));
        spectrum.setMonitorLabel (mon == (int) dsp::MonitorMode::ModuleHarmonics
                                      ? juce::String ("OUTPUT = generated components of the ")
                                            + dsp::moduleName ((dsp::ModuleId) juce::roundToInt (rawValue ("monitorModule")))
                                      : (viewBox.getSelectedId() != 1 ? "OUTPUT CURVE = " + viewBox.getText().fromFirstOccurrenceOf ("VIEW: ", false, false)
                                                                     : juce::String()));
        if (geqView->isVisible())
            geqView->refresh();
        irName.setText (processor.getCabinetIrName().isEmpty() ? juce::String ("No IR loaded") : processor.getCabinetIrName(),
                        juce::dontSendNotification);
    }

    ui::RoutingGraph::State gs;
    gs.topology = (dsp::Topology) juce::roundToInt (rawValue ("topology"));
    gs.order = processor.getOrder();
    gs.lanes = processor.getLanes();
    static const char* const onIds[4] = { "distOn", "drvOn", "excOn", "satOn" };
    static const char* const bypassIds[4] = { "distBypass", "drvBypass", "excBypass", "satBypass" };
    for (int k = 0; k < 4; ++k)
    {
        gs.enabled[(std::size_t) k] = rawValue (onIds[k]) > 0.5f;
        gs.bypassed[(std::size_t) k] = rawValue (bypassIds[k]) > 0.5f;
        gs.activityDb[(std::size_t) k] = m.moduleActivityDb[(std::size_t) k].load (relaxed);
    }
    gs.bands = juce::roundToInt (rawValue ("bands"));
    gs.selected = selectedModule;
    routingGraph.setState (gs);
    moveLeft.setEnabled (gs.topology != dsp::Topology::Parallel);
    moveRight.setEnabled (gs.topology != dsp::Topology::Parallel);
    laneButton.setEnabled (gs.topology == dsp::Topology::Split);

    // Controls that the current settings do not use are dimmed.
    const auto type = (DistortionType) juce::roundToInt (rawValue ("distType"));
    auto& dist = *modulePages[0];
    dist.setRelevant ("distBits", type == DistortionType::Quantization || type == DistortionType::BitReduction);
    dist.setRelevant ("distRate", type == DistortionType::SampleRateReduction);
    dist.setRelevant ("distRing", type == DistortionType::RingModulation);
    for (const char* id : { "distH2", "distH3", "distH4", "distH5", "distH6" })
        dist.setRelevant (id, type == DistortionType::Chebyshev);
    dist.setRelevant ("distFeedback", type == DistortionType::Feedback);
    dist.setRelevant ("distFbTone", type == DistortionType::Feedback);
    const bool freqDep = juce::roundToInt (rawValue ("satType")) == (int) dsp::SaturatorType::FrequencyDependent;
    modulePages[3]->setRelevant ("satLowSat", freqDep);
    modulePages[3]->setRelevant ("satHighSat", freqDep);
    const bool tapeH = juce::roundToInt (rawValue ("satType")) == (int) dsp::SaturatorType::TapeHysteresis;
    modulePages[3]->setRelevant ("satWow", tapeH);
    modulePages[3]->setRelevant ("satFlutter", tapeH);
    const bool powerAmp = juce::roundToInt (rawValue ("drvMode")) == (int) dsp::DriverMode::PowerAmp;
    modulePages[1]->setRelevant ("drvFeedback", powerAmp);
    modulePages[1]->setRelevant ("drvStages", ! powerAmp); // one push-pull stage
    modulePages[1]->setRelevant ("drvCoupling", ! powerAmp);
    dist.setRelevant ("distChebLock", type == DistortionType::Chebyshev);
    for (const char* id : { "sendPoint", "sendAmount", "returnAmount" })
        outputPage->setRelevant (id, gs.topology == dsp::Topology::SendReturn);
    for (const char* id : { "feedbackDelay", "feedbackTone" })
        outputPage->setRelevant (id, std::abs (rawValue ("feedback")) > 0.001f);
    for (const char* id : { "chordMode", "chordFifths" })
        zhiaPage->setRelevant (id, rawValue ("chordAmount") > 0.001f);
    outputPage->setRelevant ("monitorModule", juce::roundToInt (rawValue ("monitor")) == (int) dsp::MonitorMode::ModuleHarmonics);
    modCabPage->setRelevant ("cabMix", juce::roundToInt (rawValue ("cabModel")) != 0);
    for (int k = 0; k < 7; ++k)
        bandsCommon->setRelevant ("xover" + juce::String (k + 1), k < gs.bands - 1);
    outputPage->setRelevant ("laneBalance", gs.topology == dsp::Topology::Split);
    outputPage->setRelevant ("ceiling", rawValue ("ceilingOn") > 0.5f);

    HarmonicResult hr;
    if (processor.getAnalyzer().getResult (hr))
        harmonicPanel.setResult (hr);
    if (++analysisTicks >= 8)
    {
        analysisTicks = 0;
        requestAnalysisIfChanged();
        presetBar.update();
        undoButton.setEnabled (processor.getUndoManager().canUndo());
        redoButton.setEnabled (processor.getUndoManager().canRedo());
        for (int s = 0; s < 3; ++s)
            abButtons[(std::size_t) s].setToggleState (processor.getActiveAB() == s, juce::dontSendNotification);
    }
}

} // namespace zygote::distort
