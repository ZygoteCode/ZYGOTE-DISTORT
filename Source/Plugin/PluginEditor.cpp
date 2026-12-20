#include "Plugin/PluginEditor.h"

#include "DSP/Engine/ParamTable.h"
#include "Plugin/PluginProcessor.h"

namespace zygote::distort
{
namespace
{
    namespace c = ui::colours;
    using dsp::DistortionType;

    const char* const kTabNames[] = { "DISTORTION", "DRIVER", "EXCITER", "SATURATOR", "ZHIA", "BANDS", "EQ", "STEREO / OUTPUT" };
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
      osQuality (p.getValueTreeState(), "osQuality", "OS FILTER"),
      stereoMode (p.getValueTreeState(), "stereoMode", "STEREO"),
      adaa (p.getValueTreeState(), "adaa", "ADAA", ui::tooltipFor ("adaa")),
      inputGain (p.getValueTreeState(), "inputGain", "Input", c::metalLight, ui::tooltipFor ("inputGain")),
      outputGain (p.getValueTreeState(), "outputGain", "Output", c::metalLight, ui::tooltipFor ("outputGain")),
      globalDrive (p.getValueTreeState(), "globalDrive", "Global Drive", c::highlight, ui::tooltipFor ("globalDrive")),
      harmonics (p.getValueTreeState(), "harmonics", "Harmonics", c::generated, ui::tooltipFor ("harmonics")),
      driveComp (p.getValueTreeState(), "driveComp", "Drive Comp", c::metalLight, ui::tooltipFor ("driveComp")),
      lowPreserve (p.getValueTreeState(), "lowPreserve", "Low Preserve", c::saturator, ui::tooltipFor ("lowPreserve")),
      mix (p.getValueTreeState(), "mix", "Mix", c::metalLight, ui::tooltipFor ("mix"))
{
    auto& vts = p.getValueTreeState();

    // Pages generated from the parameter table.
    modulePages[0] = std::make_unique<ui::ParamPage> (
        vts, moduleIds ("dist", { "distType", "distThreshold", "distBias", "distSymmetry", "distShape", "distKnee", "distDensity",
                                  "distEvenOdd", "distTone", "distDynamics", "distTransient", "distFeedback", "distFbTone",
                                  "distCeiling", "distBits", "distRate", "distRing", "distH2", "distH3", "distH4", "distH5", "distH6" }),
        c::distortion);
    modulePages[1] = std::make_unique<ui::ParamPage> (
        vts, moduleIds ("drv", { "drvMode", "drvStages", "drvStageGain", "drvBias", "drvHeadroom", "drvLoad", "drvTone", "drvPresence",
                                 "drvLow", "drvHigh", "drvCompression", "drvSag", "drvCoupling" }),
        c::driver);
    modulePages[2] = std::make_unique<ui::ParamPage> (
        vts, moduleIds ("exc", { "excMode", "excAmount", "excOrder", "excEvenOdd", "excShift", "excWidth",
                                 "excDensity", "excDynamic", "excTransient", "excSaturation", "excSoftness" }),
        c::exciter);
    modulePages[3] = std::make_unique<ui::ParamPage> (
        vts, moduleIds ("sat", { "satType", "satAmount", "satBias", "satBalance", "satDensity", "satSoftness", "satHeadroom", "satTilt",
                                 "satLowSat", "satHighSat", "satDynamic", "satNoise" }),
        c::saturator);
    zhiaPage = std::make_unique<ui::ParamPage> (
        vts, std::vector<juce::String> { "budgetOn", "budgetProfile", "conflictMode", "transientMode", "budget", "conflictThreshold",
                                         "dynamicsAmount", "attackDrive", "sustainDrive", "lowLevel", "peakGuard", "transientAmount" },
        c::zhia);
    outputPage = std::make_unique<ui::ParamPage> (
        vts, std::vector<juce::String> { "ceilingOn", "ceiling", "stereoLink", "harmonicSpread", "channelOffset", "laneBalance" },
        c::metalLight);
    bandsCommon = std::make_unique<ui::ParamPage> (
        vts, std::vector<juce::String> { "xoverSlope", "bands", "xover1", "xover2", "xover3", "xover4", "xover5", "xover6", "xover7" },
        c::accent, std::vector<juce::String> { "Slope", "Bands", "X1", "X2", "X3", "X4", "X5", "X6", "X7" });
    for (int k = 0; k < 8; ++k)
    {
        const juce::String b = "b" + juce::String (k + 1);
        bandPages[(std::size_t) k] = std::make_unique<ui::ParamPage> (
            vts, std::vector<juce::String> { b + "Solo", b + "Mute", b + "Bypass", b + "Dist", b + "Drv", b + "Exc", b + "Sat",
                                             b + "Drive", b + "Mix", b + "Output" },
            c::accent,
            std::vector<juce::String> { "Solo", "Mute", "Bypass", "Dist", "Driver", "Exciter", "Saturator", "Drive", "Mix", "Output" });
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
    for (int s = 0; s < 11; ++s)
    {
        auto b = std::make_unique<juce::TextButton> (s < 3 ? juce::String (s == 0 ? "PRE EQ" : s == 1 ? "POST EQ" : "HARMONIC EQ")
                                                           : "BAND " + juce::String (s - 2));
        b->setClickingTogglesState (true);
        b->setRadioGroupId (s < 3 ? kEqGroup : kBandGroup);
        b->setColour (juce::TextButton::buttonOnColourId, c::panelRaised.brighter (0.25f));
        b->setTooltip (s == 0   ? juce::String ("EQ before the band split and the modules (shapes what is driven).")
                       : s == 1 ? juce::String ("EQ after the modules and the band sum.")
                       : s == 2 ? juce::String ("Filters that act only on the generated components.")
                                : "Band " + juce::String (s - 2) + " settings (band 1 is the lowest).");
        b->onClick = [this, s] {
            if (subButtons[(std::size_t) s]->getToggleState())
                showSubPage (s < 3 ? s : s - 3);
        };
        addAndMakeVisible (*b);
        subButtons.push_back (std::move (b));
    }
    subButtons[0]->setToggleState (true, juce::dontSendNotification);
    subButtons[3]->setToggleState (true, juce::dontSendNotification);

    for (auto& pg : modulePages)
        addChildComponent (*pg);
    for (auto& pg : eqPages)
        addChildComponent (*pg);
    for (auto& pg : bandPages)
        addChildComponent (*pg);
    addChildComponent (*zhiaPage);
    addChildComponent (*outputPage);
    addChildComponent (*bandsCommon);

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
    moveLeft.setTooltip ("Move the selected module earlier in the chain.");
    moveRight.setTooltip ("Move the selected module later in the chain.");
    laneButton.setTooltip ("Move the selected module to the other lane (Split routing).");
    moveLeft.onClick = [this] { moveSelected (-1); };
    moveRight.onClick = [this] { moveSelected (1); };
    laneButton.onClick = [this] { toggleSelectedLane(); };

    for (juce::Component* comp : std::initializer_list<juce::Component*> {
             &presetBar, &abButtons[0], &abButtons[1], &abButtons[2], &abCopy, &undoButton, &redoButton, &bypass, &autoGain, &intelligence, &monitor, &topology,
             &osQuality, &stereoMode, &adaa, &inputMeter, &outputMeter, &inputGain, &outputGain, &spectrum, &harmonicPanel,
             &routingGraph, &moveLeft, &moveRight, &laneButton, &zhiaStatus, &readouts, &globalDrive, &harmonics, &driveComp,
             &lowPreserve, &mix })
        addAndMakeVisible (comp);

    for (auto& b : specBuf)
        b.assign ((std::size_t) ui::SpectrumView::kFftSize, 0.0f);

    // After the children exist, so that every child (e.g. slider text boxes) is rebuilt with it.
    setLookAndFeel (&lookAndFeel);
    addMouseListener (this, true);
    setWantsKeyboardFocus (true);
    tabs[(std::size_t) page].setToggleState (true, juce::dontSendNotification);
    updatePageVisibility();
    setResizable (true, true);
    setResizeLimits (1000, 700, 2000, 1400);
    setSize (1200, 820);
    startTimerHz (30);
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
        eqSub = juce::jlimit (0, 2, index);
    else if (page == Page::Bands)
        bandSub = juce::jlimit (0, 7, index);
    for (int s = 0; s < 3; ++s)
        subButtons[(std::size_t) s]->setToggleState (s == eqSub, juce::dontSendNotification);
    for (int s = 0; s < 8; ++s)
        subButtons[(std::size_t) (s + 3)]->setToggleState (s == bandSub, juce::dontSendNotification);
    updatePageVisibility();
    resized();
}

void ZygoteDistortEditor::updatePageVisibility()
{
    for (int m = 0; m < 4; ++m)
        modulePages[(std::size_t) m]->setVisible ((int) page == m);
    zhiaPage->setVisible (page == Page::Zhia);
    outputPage->setVisible (page == Page::Output);
    bandsCommon->setVisible (page == Page::Bands);
    for (int k = 0; k < 8; ++k)
        bandPages[(std::size_t) k]->setVisible (page == Page::Bands && k == bandSub);
    for (int k = 0; k < 3; ++k)
        eqPages[(std::size_t) k]->setVisible (page == Page::Eq && k == eqSub);
    for (int s = 0; s < 11; ++s)
        subButtons[(std::size_t) s]->setVisible (s < 3 ? page == Page::Eq : page == Page::Bands);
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
        auto h = headerArea.reduced (px (14.0f), px (12.0f));
        bypass.setBounds (h.removeFromRight (px (100.0f)));
        h.removeFromRight (px (8.0f));
        autoGain.setBounds (h.removeFromRight (px (118.0f)));
        h.removeFromRight (px (12.0f));
        redoButton.setBounds (h.removeFromRight (px (56.0f)));
        h.removeFromRight (px (4.0f));
        undoButton.setBounds (h.removeFromRight (px (56.0f)));
        h.removeFromRight (px (12.0f));
        abCopy.setBounds (h.removeFromRight (px (58.0f)));
        h.removeFromRight (px (4.0f));
        for (int s = 2; s >= 0; --s)
        {
            abButtons[(std::size_t) s].setBounds (h.removeFromRight (px (30.0f)));
            h.removeFromRight (px (2.0f));
        }
        h.removeFromRight (px (12.0f));
        presetBar.setBounds (h.removeFromRight (juce::jmin (px (430.0f), h.getWidth() - px (230.0f))).reduced (0, px (1.0f)));
    }

    r.reduce (px (14.0f), px (8.0f));
    {
        auto row = r.removeFromTop (px (28.0f));
        const float total = 1160.0f;
        const int fullWidth = row.getWidth();
        auto take = [&] (float w) { return row.removeFromLeft (juce::roundToInt (w * (float) fullWidth / total)); };
        intelligence.setBounds (take (240.0f).reduced (0, px (1.0f)));
        monitor.setBounds (take (210.0f).reduced (0, px (1.0f)));
        topology.setBounds (take (200.0f).reduced (0, px (1.0f)));
        stereoMode.setBounds (take (210.0f).reduced (0, px (1.0f)));
        osQuality.setBounds (take (210.0f).reduced (0, px (1.0f)));
        adaa.setBounds (row.reduced (px (10.0f), px (2.0f)));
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
    {
        auto area = pageArea.reduced (px (4.0f), px (4.0f));
        if (page == Page::Eq || page == Page::Bands)
        {
            auto sub = area.removeFromTop (px (24.0f));
            area.removeFromTop (px (6.0f));
            const int first = page == Page::Eq ? 0 : 3, count = page == Page::Eq ? 3 : 8;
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
            case Page::Output: outputPage->setBounds (area.withWidth (juce::jmin (area.getWidth(), px (760.0f)))); break;
            case Page::Eq: eqPages[(std::size_t) eqSub]->setBounds (eqSub == 2 ? area.withWidth (juce::jmin (area.getWidth(), px (420.0f))) : area); break;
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
        const int bigW = juce::jmin (knobs.getWidth() / 4, px (150.0f));
        const int smallW = (knobs.getWidth() - bigW) / 4;
        globalDrive.setBounds (knobs.removeFromLeft (bigW));
        harmonics.setBounds (knobs.removeFromLeft (smallW).reduced (0, px (6.0f)));
        driveComp.setBounds (knobs.removeFromLeft (smallW).reduced (0, px (6.0f)));
        lowPreserve.setBounds (knobs.removeFromLeft (smallW).reduced (0, px (6.0f)));
        mix.setBounds (knobs.reduced (0, px (6.0f)));
    }
    r.removeFromBottom (px (6.0f));
    readouts.setBounds (r.removeFromBottom (px (24.0f)));
    r.removeFromBottom (px (6.0f));
    {
        auto row = r.removeFromBottom (px (118.0f));
        zhiaStatus.setBounds (row.removeFromRight (juce::roundToInt ((float) row.getWidth() * 0.42f)));
        row.removeFromRight (px (6.0f));
        auto buttons = row.removeFromRight (px (74.0f));
        const int bh = juce::jmin (px (28.0f), buttons.getHeight() / 3 - px (4.0f));
        buttons = buttons.withSizeKeepingCentre (buttons.getWidth(), bh * 3 + px (8.0f));
        auto arrows = buttons.removeFromTop (bh);
        moveLeft.setBounds (arrows.removeFromLeft (arrows.getWidth() / 2).reduced (px (1.0f), 0));
        moveRight.setBounds (arrows.reduced (px (1.0f), 0));
        buttons.removeFromTop (px (8.0f));
        laneButton.setBounds (buttons.removeFromTop (bh));
        row.removeFromRight (px (6.0f));
        routingGraph.setBounds (row);
    }
    r.removeFromBottom (px (6.0f));
    harmonicPanel.setBounds (r.removeFromRight (juce::jmin (px (340.0f), juce::roundToInt ((float) r.getWidth() * 0.36f))));
    r.removeFromRight (px (6.0f));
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
    outputMeter.push (MeterState::take (m.outputPeak[0]), MeterState::take (m.outputPeak[1]), ch, dt);

    const double fs = processor.getCurrentSampleRate();
    {
        std::array<float*, 6> dst {};
        for (int s = 0; s < 6; ++s)
            dst[(std::size_t) s] = specBuf[(std::size_t) s].data();
        processor.getTaps().readLatest (dst, ui::SpectrumView::kFftSize);
        spectrum.push ({ specBuf[0].data(), specBuf[1].data() }, { specBuf[2].data(), specBuf[3].data() },
                       { specBuf[4].data(), specBuf[5].data() }, fs);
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
    zhiaStatus.setState (zs);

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
