#include "UI/ModViews.h"

#include "DSP/Engine/Modulation.h"
#include "DSP/Engine/ParamTable.h"

namespace zygote::distort::ui
{
namespace c = colours;

namespace
{
    juce::String destinationLabel (int index)
    {
        if (index <= 0)
            return "None";
        const auto& ids = dsp::modDestinationTableIndex();
        if (index > (int) ids.size() || ids[(std::size_t) index - 1] < 0)
            return "?";
        // The parameter's own name (the menu groups them by section).
        return juce::String (dsp::paramTable()[(std::size_t) ids[(std::size_t) index - 1]].name);
    }

    void setChoice (juce::AudioProcessorValueTreeState& vts, const juce::String& id, int index)
    {
        if (auto* p = vts.getParameter (id))
        {
            p->beginChangeGesture();
            p->setValueNotifyingHost (p->convertTo0to1 ((float) index));
            p->endChangeGesture();
        }
    }
} // namespace

//==================================================================================================
ModMatrixView::ModMatrixView (juce::AudioProcessorValueTreeState& state) : vts (state)
{
    for (int k = 0; k < 8; ++k)
    {
        auto row = std::make_unique<Row>();
        const juce::String n (k + 1);
        const int src = dsp::findParam (("mod" + n + "Source").toStdString());
        int id = 1;
        for (const auto& s : dsp::paramTable()[(std::size_t) src].choices)
            row->source.addItem (juce::String (s), id++);
        row->source.setTooltip ("Modulation source of slot " + n + ": LFO 1 / 2, envelope follower, step sequencer, MIDI velocity, gate or note.");
        row->sourceAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (vts, "mod" + n + "Source", row->source);
        row->destination.setTooltip ("Destination of slot " + n + ": any continuous parameter (grouped by section).");
        row->destination.onClick = [this, k] { openDestinationMenu (k); };
        row->amount.setSliderStyle (juce::Slider::LinearBar);
        row->amount.setColour (juce::Slider::trackColourId, c::accent.withAlpha (0.45f));
        row->amount.setColour (juce::Slider::textBoxTextColourId, c::textPrimary);
        row->amount.setTooltip ("Amount of slot " + n + ": share of the destination knob's travel, -100 % to +100 %.");
        row->amountAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (vts, "mod" + n + "Amount", row->amount);
        row->amount.setDoubleClickReturnValue (true, 0.0);
        addAndMakeVisible (row->source);
        addAndMakeVisible (row->destination);
        addAndMakeVisible (row->amount);
        rows[(std::size_t) k] = std::move (row);
    }
    setTitle ("Modulation matrix");
}

ModMatrixView::~ModMatrixView() = default;

int ModMatrixView::destinationOf (int row) const
{
    if (auto* v = vts.getRawParameterValue ("mod" + juce::String (row + 1) + "Dest"))
        return juce::roundToInt (v->load (std::memory_order_relaxed));
    return 0;
}

void ModMatrixView::setDestination (int row, int index)
{
    setChoice (vts, "mod" + juce::String (row + 1) + "Dest", index);
    rows[(std::size_t) row]->destination.setButtonText (destinationLabel (index));
}

void ModMatrixView::openDestinationMenu (int row)
{
    juce::PopupMenu menu;
    menu.addItem (1, "None", true, destinationOf (row) == 0);
    // One sub-menu per section, in the order of the parameter table.
    std::vector<std::pair<juce::String, juce::PopupMenu>> groups;
    const auto& ids = dsp::modDestinationTableIndex();
    const int current = destinationOf (row);
    for (int i = 0; i < (int) ids.size(); ++i)
    {
        if (ids[(std::size_t) i] < 0)
            continue;
        const auto& spec = dsp::paramTable()[(std::size_t) ids[(std::size_t) i]];
        const juce::String group (spec.group);
        auto it = std::find_if (groups.begin(), groups.end(), [&] (const auto& g) { return g.first == group; });
        if (it == groups.end())
        {
            groups.emplace_back (group, juce::PopupMenu());
            it = groups.end() - 1;
        }
        it->second.addItem (i + 2, juce::String (spec.name), true, current == i + 1);
    }
    for (auto& [name, sub] : groups)
        menu.addSubMenu (name, sub);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&rows[(std::size_t) row]->destination), [this, row] (int r) {
        if (r > 0)
            setDestination (row, r - 1);
    });
}

void ModMatrixView::refresh (const std::array<float, 8>& sourceValues, bool active)
{
    values = sourceValues;
    modActive = active;
    for (int k = 0; k < 8; ++k)
    {
        const auto label = destinationLabel (destinationOf (k));
        if (rows[(std::size_t) k]->destination.getButtonText() != label)
            rows[(std::size_t) k]->destination.setButtonText (label);
    }
    repaint();
}

void ModMatrixView::resized()
{
    auto r = getLocalBounds().reduced (6, 4);
    const int colW = r.getWidth() / 2, rowH = r.getHeight() / 4;
    for (int k = 0; k < 8; ++k)
    {
        auto cell = juce::Rectangle<int> (r.getX() + (k / 4) * colW, r.getY() + (k % 4) * rowH, colW, rowH).reduced (4, 3);
        cell.removeFromBottom (5); // activity bar
        cell.removeFromLeft (16);  // slot number
        auto& row = *rows[(std::size_t) k];
        row.source.setBounds (cell.removeFromLeft (juce::jmax (88, (int) ((float) cell.getWidth() * 0.32f))).reduced (0, 1));
        cell.removeFromLeft (4);
        row.amount.setBounds (cell.removeFromRight (juce::jmax (60, (int) ((float) cell.getWidth() * 0.22f))).reduced (0, 1));
        cell.removeFromRight (4);
        row.destination.setBounds (cell.reduced (0, 1));
    }
}

void ModMatrixView::paint (juce::Graphics& g)
{
    drawPanel (g, getLocalBounds().toFloat(), 6.0f);
    auto r = getLocalBounds().reduced (6, 4);
    const int colW = r.getWidth() / 2, rowH = r.getHeight() / 4;
    for (int k = 0; k < 8; ++k)
    {
        auto cell = juce::Rectangle<int> (r.getX() + (k / 4) * colW, r.getY() + (k % 4) * rowH, colW, rowH).reduced (4, 3);
        g.setColour (c::textMuted);
        g.setFont (font (11.0f, true));
        g.drawText (juce::String (k + 1), cell.removeFromLeft (14), juce::Justification::centred);
        // Activity of the row's source (bipolar sources around the centre).
        auto bar = cell.removeFromBottom (4).toFloat().withTrimmedLeft (2.0f);
        g.setColour (c::panelRaised);
        g.fillRect (bar);
        const int src = rows[(std::size_t) k]->source.getSelectedItemIndex();
        if (src > 0 && src < 8 && modActive)
        {
            const float v = juce::jlimit (-1.0f, 1.0f, values[(std::size_t) src]);
            const float mid = bar.getCentreX(), x = mid + v * bar.getWidth() * 0.5f;
            g.setColour (c::accent);
            g.fillRect (juce::Rectangle<float>::leftTopRightBottom (juce::jmin (mid, x), bar.getY(), juce::jmax (mid, x), bar.getBottom()));
        }
    }
}

//==================================================================================================
StepSequencerView::StepSequencerView (juce::AudioProcessorValueTreeState& state) : vts (state)
{
    setTitle ("Step sequencer");
    setDescription ("Sixteen steps from -1 to +1: drag to draw, double-click to reset a step.");
    setRepaintsOnMouseActivity (false);
}

juce::Rectangle<float> StepSequencerView::plotArea() const
{
    return getLocalBounds().toFloat().reduced (8.0f, 16.0f).withTrimmedTop (2.0f);
}

int StepSequencerView::stepAt (float x) const
{
    const auto r = plotArea();
    return juce::jlimit (0, 15, (int) ((x - r.getX()) / (r.getWidth() / 16.0f)));
}

void StepSequencerView::setStep (int step, float y)
{
    const auto r = plotArea();
    const float v = juce::jlimit (-1.0f, 1.0f, 1.0f - 2.0f * (y - r.getY()) / r.getHeight());
    if (auto* p = vts.getParameter ("seq" + juce::String (step + 1)))
    {
        if (! touched[(std::size_t) step])
        {
            p->beginChangeGesture();
            touched[(std::size_t) step] = true;
        }
        p->setValueNotifyingHost (p->convertTo0to1 (v));
    }
    repaint();
}

void StepSequencerView::mouseDown (const juce::MouseEvent& e)
{
    setStep (stepAt (e.position.x), e.position.y);
}

void StepSequencerView::mouseDrag (const juce::MouseEvent& e)
{
    setStep (stepAt (e.position.x), e.position.y);
}

void StepSequencerView::mouseUp (const juce::MouseEvent&)
{
    for (int k = 0; k < 16; ++k)
        if (touched[(std::size_t) k])
        {
            if (auto* p = vts.getParameter ("seq" + juce::String (k + 1)))
                p->endChangeGesture();
            touched[(std::size_t) k] = false;
        }
}

void StepSequencerView::mouseDoubleClick (const juce::MouseEvent& e)
{
    const int k = stepAt (e.position.x);
    if (auto* p = vts.getParameter ("seq" + juce::String (k + 1)))
    {
        p->beginChangeGesture();
        p->setValueNotifyingHost (p->convertTo0to1 (0.0f));
        p->endChangeGesture();
    }
    repaint();
}

void StepSequencerView::setCurrentStep (int step)
{
    if (step != current)
    {
        current = step;
        repaint();
    }
}

void StepSequencerView::paint (juce::Graphics& g)
{
    drawPanel (g, getLocalBounds().toFloat(), 6.0f);
    g.setColour (c::accent);
    g.setFont (font (11.0f, true));
    g.drawText ("STEP SEQUENCER", getLocalBounds().toFloat().reduced (8.0f, 2.0f).removeFromTop (14.0f), juce::Justification::centredLeft);
    const auto r = plotArea();
    int steps = 16;
    if (auto* v = vts.getRawParameterValue ("seqSteps"))
        steps = juce::jlimit (1, 16, juce::roundToInt (v->load()));
    const float w = r.getWidth() / 16.0f, mid = r.getCentreY();
    g.setColour (c::panelEdge);
    g.drawHorizontalLine (juce::roundToInt (mid), r.getX(), r.getRight());
    for (int k = 0; k < 16; ++k)
    {
        float v = 0.0f;
        if (auto* raw = vts.getRawParameterValue ("seq" + juce::String (k + 1)))
            v = raw->load();
        auto col = juce::Rectangle<float> (r.getX() + (float) k * w, r.getY(), w, r.getHeight()).reduced (2.0f, 0.0f);
        const bool on = k < steps;
        g.setColour (c::panelRaised.withAlpha (on ? 1.0f : 0.4f));
        g.fillRect (col);
        const float y = mid - v * r.getHeight() * 0.5f;
        g.setColour ((k == current ? c::highlight : c::accent).withAlpha (on ? 0.9f : 0.25f));
        g.fillRect (juce::Rectangle<float>::leftTopRightBottom (col.getX(), juce::jmin (y, mid), col.getRight(), juce::jmax (y, mid) + 1.0f));
        if (k == current)
        {
            g.setColour (c::highlight);
            g.drawRect (col, 1.0f);
        }
    }
}

//==================================================================================================
void ScopeView::push (const float* inL, const float* inR, const float* outL, const float* outR, int n, int lat, double sampleRate)
{
    in.resize ((std::size_t) n);
    out.resize ((std::size_t) n);
    for (int i = 0; i < n; ++i)
    {
        in[(std::size_t) i] = 0.5f * (inL[i] + inR[i]);
        out[(std::size_t) i] = 0.5f * (outL[i] + outR[i]);
    }
    latency = lat;
    rate = sampleRate;
    repaint();
}

void ScopeView::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();
    drawPanel (g, bounds, 6.0f);
    auto r = bounds.reduced (10.0f, 8.0f);
    g.setColour (c::accent);
    g.setFont (font (12.0f, true));
    g.drawText (mode == Mode::Scope ? "OSCILLOSCOPE" : "TRANSFER CURVE", r.removeFromTop (16.0f), juce::Justification::centredLeft);
    const int n = (int) out.size();
    if (n < 64 || latency >= n - 64)
    {
        g.setColour (c::textMuted);
        g.setFont (font (11.0f));
        g.drawText (latency >= n - 64 && n > 0 ? "Latency too long for this view" : "No signal", r, juce::Justification::centred);
        return;
    }
    float peak = 0.05f;
    for (int i = latency; i < n; ++i)
        peak = juce::jmax (peak, std::abs (out[(std::size_t) i]), std::abs (in[(std::size_t) (i - latency)]));
    g.setColour (c::panelEdge);
    if (mode == Mode::Scope)
    {
        // About 20 ms after the last rising zero crossing of the output that leaves room for it.
        const int window = juce::jlimit (64, n - latency - 1, (int) (0.02 * rate));
        int start = n - window;
        for (int i = n - window; i > latency + 1; --i)
            if (out[(std::size_t) i - 1] < 0.0f && out[(std::size_t) i] >= 0.0f)
            {
                start = i;
                break;
            }
        g.drawHorizontalLine (juce::roundToInt (r.getCentreY()), r.getX(), r.getRight());
        auto trace = [&] (const std::vector<float>& x, int offset, juce::Colour col) {
            juce::Path p;
            for (int k = 0; k < window; ++k)
            {
                const float px = r.getX() + r.getWidth() * (float) k / (float) (window - 1);
                const float py = r.getCentreY() - 0.48f * r.getHeight() * x[(std::size_t) (start + k - offset)] / peak;
                if (k == 0)
                    p.startNewSubPath (px, py);
                else
                    p.lineTo (px, py);
            }
            g.setColour (col);
            g.strokePath (p, juce::PathStrokeType (1.4f));
        };
        trace (in, latency, c::textMuted);
        trace (out, 0, c::accent);
        g.setColour (c::textMuted);
        g.setFont (font (10.0f));
        g.drawText ("in (aligned)  /  out, " + juce::String (1000.0 * window / rate, 0) + " ms", r.removeFromBottom (12.0f),
                    juce::Justification::centredRight);
    }
    else
    {
        auto sq = r.withSizeKeepingCentre (juce::jmin (r.getWidth(), r.getHeight()), juce::jmin (r.getWidth(), r.getHeight()));
        g.drawHorizontalLine (juce::roundToInt (sq.getCentreY()), sq.getX(), sq.getRight());
        g.drawVerticalLine (juce::roundToInt (sq.getCentreX()), sq.getY(), sq.getBottom());
        g.drawLine (sq.getX(), sq.getBottom(), sq.getRight(), sq.getY(), 1.0f); // y = x
        const int count = juce::jmin (n - latency, 2048);
        for (int k = 0; k < count; ++k)
        {
            const int i = n - count + k;
            const float x = in[(std::size_t) (i - latency)] / peak, y = out[(std::size_t) i] / peak;
            const float px = sq.getCentreX() + 0.48f * sq.getWidth() * x, py = sq.getCentreY() - 0.48f * sq.getHeight() * y;
            g.setColour (c::accent.withAlpha (0.15f + 0.6f * (float) k / (float) count));
            g.fillRect (px - 0.75f, py - 0.75f, 1.5f, 1.5f);
        }
        g.setColour (c::textMuted);
        g.setFont (font (10.0f));
        g.drawText ("output vs input, full scale " + juce::String (juce::Decibels::gainToDecibels (peak), 1) + " dBFS", r.removeFromBottom (12.0f),
                    juce::Justification::centredRight);
    }
}

//==================================================================================================
GuidePanel::GuidePanel()
{
    body.setMultiLine (true);
    body.setReadOnly (true);
    body.setScrollbarsShown (true);
    body.setCaretVisible (false);
    body.setFont (font (14.0f));
    body.setColour (juce::TextEditor::backgroundColourId, c::panel);
    body.setColour (juce::TextEditor::textColourId, c::textPrimary);
    body.setColour (juce::TextEditor::outlineColourId, c::panelEdge);
    body.setText (text(), false);
    close.onClick = [this] {
        if (onClose)
            onClose();
    };
    addAndMakeVisible (body);
    addAndMakeVisible (close);
    setWantsKeyboardFocus (true);
    setTitle ("Guide");
}

void GuidePanel::paint (juce::Graphics& g)
{
    g.setColour (c::background.withAlpha (0.97f));
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 8.0f);
    g.setColour (c::panelEdge);
    g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (0.5f), 8.0f, 1.0f);
    g.setColour (c::accent);
    g.setFont (displayFont (20.0f));
    g.drawText ("GUIDE", getLocalBounds().reduced (16, 10).removeFromTop (28), juce::Justification::centredLeft);
}

void GuidePanel::resized()
{
    auto r = getLocalBounds().reduced (16, 10);
    auto top = r.removeFromTop (28);
    close.setBounds (top.removeFromRight (90));
    r.removeFromTop (8);
    body.setBounds (r);
}

bool GuidePanel::keyPressed (const juce::KeyPress& key)
{
    if (key == juce::KeyPress::escapeKey)
    {
        if (onClose)
            onClose();
        return true;
    }
    return false;
}

juce::String GuidePanel::text()
{
    return juce::String::fromUTF8 (R"GUIDE(GETTING STARTED
- Pick a preset (BROWSE, or the arrows next to the preset name), then adjust Global Drive and Mix.
- Turn engines on and off on their pages (DISTORTION, DRIVER, EXCITER, SATURATOR). The routing graph shows their order; drag a module to move it.
- AUTO GAIN keeps the output loudness equal to the input (BS.1770), so you judge colour, not level.
- SIMPLE shows only the essential controls; ADVANCED shows every page.

LISTEN (SETTINGS MADE FOR YOUR SOUND)
- Press LISTEN, choose a goal (Warmth, Grit, Density, Presence, Destroy) and play for eight seconds. Silence does not count. With a recording as Reference you get four amounts, light to heavy, each as close to it as possible in tone and density.
- LISTEN sets dozens of starting points to the goal's amount on your own signal, measures them with the plugin's engine and proposes four that differ, all at the loudness of your input. Click a card to hear it (keys 1 to 5); LOOP MY TAKE plays your recording while you compare.
- Say which of two is better: LISTEN learns your taste and starts from it next time. MORE LIKE THIS searches around the card you are hearing.
- Nothing in the plugin changes before KEEP, and KEEP is one undo step. EQs, cabinet, stereo mode and quality settings stay yours.

ADAPT (PRESETS THAT FIT YOUR LEVEL AND SOUND)
- A preset was made on one sound; on yours it can distort much more or much less. With ADAPT on, every preset you load is set to generate as much distortion on your signal as on its own, at the loudness of your input.
- It measures once per preset (about a second) and then never moves by itself. Click the value to measure again. The clean part of the sound is not changed.

CLEAN CHORDS
- Distorting a chord as a whole creates notes that are not in it: that is the mud. Clean Chords recognises the notes and distorts the clashing ones apart. Octaves, fifths and fourths stay together, so power chords keep their growl (Split Fifths separates them too).
- The clean part of the signal never goes through the separation, and single notes sound exactly as before. Attacks and noise use the normal distortion.
- Live adds no latency. Studio looks 85 ms ahead for cleaner attacks (mixing, not playing). The ZHIA status shows the notes and their groups.

SIGNAL FLOW
Input gain -> stereo domain (L/R or M/S) -> pre EQ -> band split (1 to 8 bands) -> the engines in each band (Serial, Parallel, Split or Send/Return) -> band sum -> cabinet -> post EQ -> mix with the delayed dry signal -> output gain -> ceiling.
Every engine keeps an exact linear reference of itself, so the plugin always knows which part of the output it generated. That is what the spectrum's "generated" curve, the harmonic budget and the conflict guard measure.

THE FOUR ENGINES
- DISTORTION: 28 algorithms, from soft and hard clipping to folding, rectifiers, quantisers, modulation, spectral processing and three circuit models: Diode Clipper and Op-Amp Clipper (wave digital filters) and a two-transistor fuzz.
- DRIVER: cascaded gain stages with voicing, sag and load; Triode (WDF) and Power Amp (Sag) are circuit models (the power amp's supply sags on loud passages; Feedback tightens it).
- EXCITER: adds harmonics in one region (air, presence, body, detail...) and adapts to dense or sibilant material.
- SATURATOR: 15 families, from tube and tape to console and transformer; Tape and Transformer Hysteresis are magnetic models with memory (the transformer saturates the lows first).

QUALITY
- Oversampling Auto chooses the factor per algorithm and per band; a factor can be forced per engine.
- OS Filter (OUTPUT page): High (default), Low Latency, Minimum Phase or Ultra.
- ADAA (antiderivative antialiasing, OUTPUT page) removes most aliasing without oversampling; ADAA Order Second (OUTPUT page) removes more, at a higher CPU cost.
- Max Quality Offline raises Auto oversampling and the filter quality while the host renders offline.
- Zero Latency removes every compensated delay: the curves work on the current sample (ADAA keeps the aliasing down), Auto oversampling is off and explicit factors use minimum-phase filters. Only effects that need time by nature keep it: Spectral distortion, tape wow and flutter, linear-phase crossovers.
- Explicit oversampling never runs above 1.536 MHz (32x at 48 kHz): at 96 and 192 kHz the highest factors keep that processing rate for a fraction of the CPU.
- Multithreading shares the bands out over worker threads (identical output).

BANDS
Up to 8 bands with Linkwitz-Riley, Butterworth or linear-phase crossovers. Linear Phase (about 21 ms latency) has the sharpest transitions; Linear Phase (Low Latency) keeps the phase linear at about 6 ms with wider transitions. Drag the crossover lines on the spectrum.

ZHIA (HARMONIC INTELLIGENCE)
- Manual changes nothing by itself; Assisted measures and suggests; Adaptive, Conservative and Creative act.
- Harmonic Budget: limits the weighted energy of the generated components relative to the signal, first with the drive, then by trimming what is left over.
- Masking: the budget and the conflict guard count only what the signal does not mask (a psychoacoustic model: critical bands, spreading, tonality, threshold in quiet, forward masking).
- Budget Weighting Auto follows the recognised source (Vocal, Drums, Bass, Instrument or Mix: shown in the ZHIA status).
- Conflict Guard: watches the build-up of generated components in four regions and trims only them.
- Dynamics and Transient Integrity: drive that follows attacks and sustains.

MODULATION (MOD / CAB and MATRIX pages)
- LFO 1 and LFO 2 (free, or on the host tempo), the envelope follower, a 16-step sequencer with glide, and MIDI (gate, velocity, note; Retrigger restarts the LFOs and the sequencer on every note).
- The matrix routes any source to any continuous parameter: eight slots, amount as a share of the knob's travel.
- MIDI notes reach the plugin when the track sends MIDI to it (the plugin accepts MIDI input).

A / B / C AND MORPH
A, B and C are three complete settings (compare them with one click; COPY copies the current one). With Morph on, the Morph knob blends them: A at 0, B in the middle, C at the end (continuous controls glide, switches change at the midpoints). The matrix can move the morph.

METERS AND ANALYSIS
- Spectrum: input, output and generated components. VIEW shows one band, one band's generated part, or one engine's own harmonics, without changing what you hear.
- HARMONICS measures the current settings with test tones; SCOPE shows the waveforms; TRANSFER plots the output against the input.
- Readouts: momentary loudness, integrated loudness (LUFS-I; click the readouts to restart), true peak (dBTP), crest factor, correlation, generated energy, latency.

KEYBOARD
Ctrl+Z / Ctrl+Y undo and redo, Ctrl+B presets, Ctrl+L LISTEN, Ctrl+1..9 and Ctrl+0 pages. Double-click a control to reset it. Every control has a tooltip.
)GUIDE");
}

} // namespace zygote::distort::ui
