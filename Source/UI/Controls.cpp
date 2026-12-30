#include "UI/Controls.h"

#include "DSP/Engine/ParamTable.h"

#include <map>

namespace zygote::distort::ui
{
Knob::Knob (juce::AudioProcessorValueTreeState& state, const juce::String& parameterId, const juce::String& name,
            juce::Colour accent, const juce::String& tooltip)
{
    label.setText (name.toUpperCase(), juce::dontSendNotification);
    label.setJustificationType (juce::Justification::centred);
    label.setInterceptsMouseClicks (false, false);
    addAndMakeVisible (label);

    slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 80, 18);
    slider.setRotaryParameters (juce::MathConstants<float>::pi * 1.25f, juce::MathConstants<float>::pi * 2.75f, true);
    slider.setColour (juce::Slider::rotarySliderFillColourId, accent);
    slider.setTooltip (tooltip);
    slider.setTitle (name);
    slider.setDescription (tooltip);
    slider.setWantsKeyboardFocus (true);
    slider.setMouseDragSensitivity (220);
    slider.setVelocityModeParameters (0.8, 1, 0.05, true, juce::ModifierKeys::shiftModifier);
    addAndMakeVisible (slider);

    attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (state, parameterId, slider);
    if (auto* p = state.getParameter (parameterId))
        slider.setDoubleClickReturnValue (true, p->convertFrom0to1 (p->getDefaultValue()));
}

void Knob::resized()
{
    auto r = getLocalBounds();
    label.setBounds (r.removeFromTop (juce::jlimit (14, 18, r.getHeight() / 6)));
    slider.setBounds (r);
}

//==================================================================================================
Toggle::Toggle (juce::AudioProcessorValueTreeState& state, const juce::String& parameterId, const juce::String& text,
                const juce::String& tooltip)
{
    button.setButtonText (text);
    button.setTooltip (tooltip);
    button.setTitle (text);
    button.setDescription (tooltip);
    addAndMakeVisible (button);
    attachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (state, parameterId, button);
}

//==================================================================================================
ChoiceBox::ChoiceBox (juce::AudioProcessorValueTreeState& state, const juce::String& parameterId, const juce::String& name,
                      const juce::String& tooltip)
{
    label.setText (name.toUpperCase(), juce::dontSendNotification);
    label.setJustificationType (juce::Justification::centred);
    label.setInterceptsMouseClicks (false, false);
    addAndMakeVisible (label);
    if (auto* choice = dynamic_cast<juce::AudioParameterChoice*> (state.getParameter (parameterId)))
        box.addItemList (choice->choices, 1);
    box.setTooltip (tooltip);
    box.setTitle (name);
    box.setWantsKeyboardFocus (true);
    addAndMakeVisible (box);
    attachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (state, parameterId, box);
}

void ChoiceBox::resized()
{
    auto r = getLocalBounds();
    label.setBounds (r.removeFromTop (juce::jlimit (14, 18, r.getHeight() / 3)));
    box.setBounds (r.withSizeKeepingCentre (r.getWidth() - 4, juce::jmin (26, r.getHeight())));
}

//==================================================================================================
InlineChoice::InlineChoice (juce::AudioProcessorValueTreeState& state, const juce::String& id, const juce::String& text)
{
    label.setText (text, juce::dontSendNotification);
    label.setJustificationType (juce::Justification::centredRight);
    label.setColour (juce::Label::textColourId, colours::textSecondary);
    label.setInterceptsMouseClicks (false, false);
    addAndMakeVisible (label);
    if (auto* choice = dynamic_cast<juce::AudioParameterChoice*> (state.getParameter (id)))
        box.addItemList (choice->choices, 1);
    box.setTooltip (tooltipFor (id));
    box.setTitle (text);
    box.setWantsKeyboardFocus (true);
    addAndMakeVisible (box);
    attachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (state, id, box);
}

void InlineChoice::resized()
{
    auto r = getLocalBounds();
    const int labelW = juce::jmin (juce::roundToInt (r.getWidth() * 0.45f),
                                   juce::roundToInt (juce::GlyphArrangement::getStringWidth (font (12.0f, true), label.getText()) + 12.0f));
    label.setBounds (r.removeFromLeft (labelW));
    box.setBounds (r.reduced (2, 0));
}

//==================================================================================================
ParamPage::ParamPage (juce::AudioProcessorValueTreeState& state, const std::vector<juce::String>& ids, juce::Colour accent,
                      const std::vector<juce::String>& shortNames)
{
    for (std::size_t k = 0; k < ids.size(); ++k)
    {
        const int index = dsp::findParam (ids[k].toStdString());
        jassert (index >= 0);
        if (index < 0)
            continue;
        const auto& spec = dsp::paramTable()[(std::size_t) index];
        Item item;
        item.id = ids[k];
        item.kind = spec.kind == dsp::ParamKind::Bool ? 1 : spec.kind == dsp::ParamKind::Choice ? 2 : 0;
        item.comp = makeControl (state, ids[k], accent, k < shortNames.size() ? shortNames[k] : juce::String());
        addAndMakeVisible (*item.comp);
        items.push_back (std::move (item));
    }
}

void ParamPage::setRelevant (const juce::String& id, bool relevant)
{
    for (auto& item : items)
        if (item.id == id)
            item.comp->setAlpha (relevant ? 1.0f : 0.35f);
}

void ParamPage::resized()
{
    auto r = getLocalBounds();
    std::vector<juce::Component*> toggles, choices, knobs;
    for (auto& item : items)
        (item.kind == 1 ? toggles : item.kind == 2 ? choices : knobs).push_back (item.comp.get());

    if (! toggles.empty())
    {
        const int cols = toggles.size() > 4 ? 2 : 1;
        // Pages with few knobs (a band, the output page) can give the toggles more room.
        int knobCount = 0;
        for (auto& item : items)
            knobCount += item.kind == 0 ? 1 : 0;
        const float share = knobCount <= 4 ? 0.45f : 0.25f;
        auto col = r.removeFromLeft (juce::jmin (cols * 104, juce::roundToInt ((float) r.getWidth() * share)));
        r.removeFromLeft (6);
        const int perCol = (int) (toggles.size() + (std::size_t) cols - 1) / cols;
        const int th = juce::jmin (28, col.getHeight() / juce::jmax (1, perCol));
        const int cw = col.getWidth() / cols;
        for (int k = 0; k < (int) toggles.size(); ++k)
        {
            const int cx = k / perCol, cy = k % perCol;
            toggles[(std::size_t) k]->setBounds (col.getX() + cx * cw, col.getY() + cy * th + 2, cw - 4, th - 4);
        }
    }
    const bool knobsPresent = ! knobs.empty();
    if (! choices.empty())
    {
        // Without knobs the choices take the remaining width (up to 220 px).
        auto col = r.removeFromLeft (knobsPresent ? juce::jmin (180, r.getWidth() / 4) : juce::jmin (220, r.getWidth()));
        r.removeFromLeft (6);
        const int chH = juce::jmin (54, col.getHeight() / (int) choices.size());
        for (auto* c : choices)
            c->setBounds (col.removeFromTop (chH));
    }
    if (knobs.empty())
        return;
    const int n = (int) knobs.size();
    const int rows = (n > 9 && r.getHeight() >= 150) ? 2 : 1;
    const int perRow = (n + rows - 1) / rows;
    const int cellW = juce::jmin (r.getWidth() / perRow, 104);
    const int rowH = juce::jmin (r.getHeight() / rows, 110);
    const int top = r.getY() + (r.getHeight() - rowH * rows) / 2;
    for (int k = 0; k < n; ++k)
    {
        const int row = k / perRow, colIdx = k % perRow;
        knobs[(std::size_t) k]->setBounds (r.getX() + colIdx * cellW, top + row * rowH, cellW, rowH);
    }
}

//==================================================================================================
juce::String tooltipFor (const juce::String& id)
{
    static const std::map<juce::String, juce::String> tips {
        { "inputGain", "Gain before every module (drives the whole chain)." },
        { "outputGain", "Gain after processing, mix and auto gain." },
        { "mix", "Dry/wet of the whole plugin. The dry path is delayed by the plugin latency, so parallel blends stay phase-aligned." },
        { "globalDrive", "Drive offset added to every enabled module." },
        { "autoGain", "Matches the output loudness to the input (ITU-R BS.1770, gated, 3 s) for fair comparisons. The applied gain is shown in the readout strip." },
        { "monitor", "Normal, Delta (output minus the aligned dry signal) or Harmonics (only the components the nonlinearities generated, measured against the linear reference)." },
        { "ceiling", "Soft output ceiling (antialiased knee clip) applied after the output gain." },
        { "osQuality", "Oversampling filters: High (100 dB stopband, more latency) or Low Latency (70 dB)." },
        { "adaa", "Antiderivative antialiasing on every curve that supports it (measured alias reduction, see the manual)." },
        { "multithreading", "Multithreading: bands are processed on up to three worker threads; the output is identical to one thread." },
        { "offlineQuality", "Max Quality Offline: while the host bounces, Auto oversampling rises by two stages and High filters become Ultra." },
        { "zeroLatency", "Zero Latency: no compensated delay (0 samples). The curves work on the current sample (ADAA keeps the aliasing down), Auto oversampling runs at 1x, explicit factors use minimum-phase filters. Spectral distortion, tape wow / flutter and linear-phase crossovers keep the delay they need." },
        { "driveComp", "0 %: drive raises the level like a gain stage. 100 %: drive keeps the small-signal level constant and only changes the harmonic content." },
        { "stereoMode", "L/R (linked or dual-mono detection), Mid/Side, Mid only or Side only." },
        { "harmonicSpread", "Mirrors a small operating-point offset between the channels: even harmonics decorrelate and widen the image without random decorrelation." },
        { "channelOffset", "Drive offset: + on the first channel, - on the second." },
        { "topology", "Serial: modules in the order shown. Parallel: every module fed by the input, outputs averaged. Split: two serial lanes merged with Lane Balance." },
        { "bands", "Number of frequency bands (1-8). Every band runs its own copy of the enabled modules." },
        { "xoverSlope", "Linkwitz-Riley 24 or 48 dB/oct; the band sum is all-pass compensated (flat magnitude)." },
        { "intelligence", "Manual: nothing changes automatically. Assisted: ZHIA only measures and reports. Adaptive / Conservative / Creative: the harmonic budget and the conflict guard act, with tighter or wider limits." },
        { "budgetOn", "Harmonic budget: limits the weighted energy of the generated components relative to the signal by lowering the drive of every module (shown in the readout strip)." },
        { "budget", "Allowed generated energy relative to the linear reference, after the weighting." },
        { "budgetProfile", "Weighting of the generated energy: flat, presence (1-5 kHz), harshness (above 3 kHz), low end (IMD mud), air (above 9 kHz), or Auto: follows the recognised source (vocal: harshness, drums: air, bass: low end, instrument: presence, mix: flat)." },
        { "zhiaMasking", "Psychoacoustic masking: the budget and the conflict guard count only the generated components the signal does not mask (critical bands, spreading, tonality, threshold in quiet, forward masking). Masked distortion is left alone." },
        { "conflictMode", "Spectral conflict management per region (<250 Hz, 250-2k, 2-6k, >6k): Monitor shows the build-up of generated components, Guard and Strict attenuate only the generated components above the threshold." },
        { "conflictThreshold", "Region excess threshold: generated minus reference level in a region." },
        { "dynamicsAmount", "Depth of the dynamic harmonic evolution (attack, sustain, low-level and peak drive changes)." },
        { "attackDrive", "Drive change on transients (measured with a fast/slow envelope ratio)." },
        { "sustainDrive", "Drive change on sustained parts." },
        { "lowLevel", "Extra drive on quiet passages, relative to the recent maximum." },
        { "peakGuard", "Lowers the drive near full scale." },
        { "transientMode", "Transient integrity: Preserve and Balanced keep attacks cleaner (less drive, dry blend on transients), Punch emphasises them, Aggressive and Destroy drive them harder." },
        { "harmonics", "Scale of the generated components only: output = linear reference + Harmonics x generated. 0 % leaves the linear path (EQ) only." },
        { "lowPreserve", "Below this frequency no generated component is added: the low end stays as linear as the input." },
        { "hEqTilt", "Spectral tilt applied only to the generated components." },
        { "distType", "Distortion algorithm (curves with antialiasing, quantisers, sample-rate reduction, ring/frequency modulation, feedback, multi-stage, dynamic, spectral, and circuit models: diode and op-amp clippers as wave digital filters, two-transistor fuzz). Circuit models: Shape sets the diode clipper's corner or the op-amp's gain, Symmetry > 0 makes the diodes asymmetric, Bias moves the fuzz operating points." },
        { "distEvenOdd", "Exact even/odd balance of the curve's distortion (on symmetric curves, positive values add an operating-point offset)." },
        { "distTone", "Pre-emphasis before the curve and the inverse after it: moves where the harmonics are generated without changing the clean frequency response." },
        { "distDensity", "Blend towards a hard knee: more upper harmonics." },
        { "distCeiling", "Soft ceiling at the module output (+6 dB = off)." },
        { "distFeedback", "Feedback around the curve, normalised so the loop gain stays below one (stable)." },
        { "drvMode", "Driver voicing: curve, bias behaviour, interstage bandwidth and pre-voicing of each stage. Triode (WDF) and Power Amp (Sag) are generic circuit models, not emulations of specific products." },
        { "drvStages", "Number of cascaded gain stages; interstage coupling and bandwidth filters make the cascade frequency dependent." },
        { "drvSag", "Supply sag. Power Amp: the reservoir sags with the current drawn, lowering the headroom and moving the bias towards cut-off (bloom and compression on sustained notes). Other modes: the envelope lowers the stage gains and shifts the bias." },
        { "drvFeedback", "Power Amp: global negative feedback, solved without delay. More feedback: flatter and tighter below clipping, harder clipping above it (the level stays matched)." },
        { "drvLoad", "Output-stage load response: low resonance and high roll-off." },
        { "excMode", "Where and how harmonics are generated: Air, Presence, Body, Detail, Vocal Clarity, Transient, Low-End Harmonics, Mastering." },
        { "excAmount", "Level of the generated components added to the untouched dry signal." },
        { "excDynamic", "Adaptive excitation: less excitation on sibilant, dense or loud passages, and a self-limit on the generated energy." },
        { "excShift", "Moves the mode's band and focus up or down (octaves). Air starts around 6-20 kHz, Presence 1.5-6 kHz, Body 120-700 Hz, Detail 3-12 kHz, Vocal Clarity 1-5 kHz, Transient 2-12 kHz, Low-End Harmonics below 120 Hz, Mastering 2-16 kHz." },
        { "excWidth", "Narrows (below 1x) or widens (above 1x) the mode's band around its centre." },
        { "chordAmount", "Clean Chords: notes that clash when they are distorted together (thirds, sixths, seconds, sevenths) are distorted apart, up to three groups; octaves, fifths and fourths stay whole. The mud goes, the amount of distortion and the clean part stay. 0 % is off. Needs the CPU of up to four chains while chords play." },
        { "chordMode", "Live: no added latency; a new chord is separated within about a tenth of a second. Studio: looks 85 ms ahead (reported to the host) and separates from the attack on." },
        { "chordFifths", "Separate fifths and fourths too: every note as clean as possible, but power chords lose their growl." },
        { "adapt", "Gain into the chain set by ADAPT; its inverse follows the chain, so only the amount of distortion changes." },
        { "adaptTrim", "Output trim set by ADAPT: keeps the loudness of the input." },
        { "satType", "Saturation family (tube-, tape-, transformer-, console-, diode-, transistor-inspired, soft, asymmetric, dynamic, frequency dependent, multi-stage, harmonic, parallel; Tape and Transformer Hysteresis are magnetic models with memory). Transformer Hysteresis: the core's flux saturates, so low frequencies distort first." },
        { "satAmount", "Scale of the generated components (the clean part is unchanged)." },
        { "satBalance", "Exact even/odd balance of the saturation." },
        { "satNoise", "Optional deterministic noise floor (off at -120 dB)." },
    };
    if (const auto it = tips.find (id); it != tips.end())
        return it->second;
    const int k = dsp::findParam (id.toStdString());
    if (k < 0)
        return {};
    const auto& p = dsp::paramTable()[(std::size_t) k];
    return juce::String (p.name) + " (" + juce::String (p.group) + ")";
}

namespace
{
    /** Name without the group prefix ("Distortion Drive" -> "Drive", "Band 3 Mix" -> "Mix"). */
    juce::String shortNameFor (const dsp::ParamSpec& p)
    {
        const juce::String n (p.name), g (p.group);
        if (n.startsWith (g + " "))
            return n.substring (g.length() + 1);
        if ((g == "Pre EQ" && n.startsWith ("Pre ")) || (g == "Post EQ" && n.startsWith ("Post ")))
            return n.fromFirstOccurrenceOf (" ", false, false);
        if (g == "Harmonic EQ" && n.startsWith ("Harmonic "))
            return n.fromFirstOccurrenceOf (" ", false, false);
        if (n.startsWith ("Band "))
            return n.fromFirstOccurrenceOf (" ", false, false).fromFirstOccurrenceOf (" ", false, false);
        return n;
    }
} // namespace

std::unique_ptr<juce::Component> makeControl (juce::AudioProcessorValueTreeState& state, const juce::String& id,
                                              juce::Colour accent, const juce::String& shortName)
{
    const int k = dsp::findParam (id.toStdString());
    jassert (k >= 0);
    const auto& p = dsp::paramTable()[(std::size_t) k];
    const juce::String name = shortName.isNotEmpty() ? shortName : shortNameFor (p);
    switch (p.kind)
    {
        case dsp::ParamKind::Bool:
            return std::make_unique<Toggle> (state, id, name.toUpperCase(), tooltipFor (id));
        case dsp::ParamKind::Choice:
            return std::make_unique<ChoiceBox> (state, id, name, tooltipFor (id));
        default:
            return std::make_unique<Knob> (state, id, name, accent, tooltipFor (id));
    }
}

} // namespace zygote::distort::ui
