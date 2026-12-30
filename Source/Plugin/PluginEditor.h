#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "UI/Controls.h"
#include "UI/ListenPanel.h"
#include "UI/Meters.h"
#include "UI/ModViews.h"
#include "UI/Panels.h"
#include "UI/PresetBar.h"
#include "UI/Views.h"
#include "UI/ZygoteLookAndFeel.h"

#include <array>
#include <memory>
#include <vector>

namespace zygote::distort
{
class ZygoteDistortProcessor;

/** ZYGOTE DISTORT editor (same visual language as ZYGOTE COMP): header with presets, A/B,
    undo/redo, auto gain and bypass; toolbar with the ZHIA mode, monitor, routing and antialiasing;
    spectrum of input / output / generated components, measured harmonics of the current settings,
    routing graph, ZHIA status and readouts; tabbed pages with every parameter. Meters are read
    lock-free at 30 Hz. */
class ZygoteDistortEditor final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit ZygoteDistortEditor (ZygoteDistortProcessor&);
    ~ZygoteDistortEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    void mouseDown (const juce::MouseEvent&) override;

    /** Pulls meters, taps and analysis results from the processor (called by the timer; public
        so that the offline UI snapshot tool can drive it deterministically). */
    void refreshFromProcessor();

    enum class Page
    {
        Distortion = 0,
        Driver,
        Exciter,
        Saturator,
        Zhia,
        Bands,
        Eq,
        ModCab,
        Matrix,
        Output,
        Count
    };
    /** Simple shows the essential controls of every engine on one page; Advanced every page. */
    void setSimpleMode (bool simple);
    /** Opens the integrated guide (public for the snapshot tool). */
    void openGuide();
    /** Opens LISTEN (public for the snapshot tool and the tests). */
    ui::ListenPanel& openListen();
    /** Right-hand display: 0 measured harmonics, 1 oscilloscope, 2 transfer curve. */
    void setPanelMode (int mode);
    void showPage (Page page);
    /** Shows one sub-page: EQ 0 pre / 1 post / 2 harmonic / 3 graphic / 4 dynamic; Bands 0..7 (public for the snapshot tool). */
    void showSubPage (int index);

private:
    void timerCallback() override { refreshFromProcessor(); }
    void updatePageVisibility();
    void moveSelected (int direction);
    void toggleSelectedLane();
    void requestAnalysisIfChanged();
    float rawValue (const char* id) const;
    void moveModule (int module, int index, int lane);
    void setUiScale (float scale);
    void openBrowser();

    ZygoteDistortProcessor& processor;
    ui::ZygoteLookAndFeel lookAndFeel;
    juce::TooltipWindow tooltips { this, 600 };

    // Header.
    ui::PresetBar presetBar;
    std::array<juce::TextButton, 3> abButtons;
    juce::TextButton abCopy { "COPY" }, undoButton { "UNDO" }, redoButton { "REDO" };
    juce::TextButton browseButton { "BROWSE" }, scaleButton { "100%" };
    juce::TextButton modeButton { "ADVANCED" }, guideButton { "GUIDE" };
    bool simpleMode = false;
    ui::Toggle bypass, autoGain;

    // Toolbar.
    ui::InlineChoice intelligence, monitor, topology, stereoMode;

    // Displays.
    ui::LevelMeter inputMeter { "IN", ui::LevelMeter::Kind::Level };
    ui::LevelMeter outputMeter { "OUT", ui::LevelMeter::Kind::Level };
    ui::Knob inputGain, outputGain;
    ui::SpectrumView spectrum;
    ui::HarmonicPanel harmonicPanel;
    ui::ScopeView scopeView;
    std::array<juce::TextButton, 3> panelModes;
    int panelMode = 0;
    float tpHold = 0.0f;
    juce::ComboBox viewBox; // analysis view of the spectrum
    void applyAnalysisView();
    ui::RoutingGraph routingGraph;
    juce::TextButton moveLeft { "<" }, moveRight { ">" }, laneButton { "LANE A/B" };
    ui::ZhiaStatusView zhiaStatus;
    ui::HistoryView history;
    juce::TextButton historyButton { "HISTORY" };
    bool showHistory = false;
    ui::ReadoutStrip readouts;
    std::unique_ptr<ui::SuggestionBar> suggestions;
    std::unique_ptr<ui::PresetBrowser> browser;

    // Main row.
    ui::Knob globalDrive, harmonics, cleanChords, driveComp, lowPreserve, mix;

    // LISTEN and ADAPT.
    juce::TextButton listenButton { "LISTEN" }, adaptValue;
    juce::ToggleButton adaptToggle { "ADAPT" };
    std::unique_ptr<ui::ListenPanel> listenPanel;
    void updateAdapt();

    // Pages.
    std::array<juce::TextButton, (int) Page::Count> tabs;
    std::array<std::unique_ptr<ui::ParamPage>, 4> modulePages;
    std::unique_ptr<ui::ParamPage> zhiaPage, outputPage, bandsCommon, modCabPage, geqControls, matrixControls, simplePage;
    std::unique_ptr<ui::ModMatrixView> matrixView;
    std::unique_ptr<ui::StepSequencerView> seqView;
    std::unique_ptr<ui::GuidePanel> guide;
    std::array<std::unique_ptr<ui::ParamPage>, 5> eqPages; // pre, post, harmonic, (graphic: geqControls + geqView), dynamic
    std::unique_ptr<ui::GraphicEqView> geqView;
    juce::TextButton loadIrButton { "LOAD IR..." };
    juce::Label irName;
    std::unique_ptr<juce::FileChooser> irChooser;
    std::array<std::unique_ptr<ui::ParamPage>, 8> bandPages;
    std::vector<std::unique_ptr<juce::TextButton>> subButtons; // EQ (5) then bands (8)
    Page page = Page::Saturator;
    int eqSub = 0, bandSub = 0;
    int selectedModule = 3;

    std::array<std::vector<float>, 8> specBuf; // input L/R, output L/R, generated L/R, analysis view L/R
    std::vector<float> lastAnalysedValues;
    std::uint32_t lastAnalysedRouting = 0;
    int analysisTicks = 0;
    juce::Rectangle<int> headerArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ZygoteDistortEditor)
};

} // namespace zygote::distort
