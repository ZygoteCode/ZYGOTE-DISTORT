#include "UI/Panels.h"

#include "DSP/Filters/GraphicEq.h"

namespace zygote::distort::ui
{
namespace c = colours;

namespace
{
    juce::String geqId (int band) { return juce::String::formatted ("geq%02d", band + 1); }

    /** ISO 266 nominal label of a third-octave centre. */
    juce::String isoLabel (int band)
    {
        static const char* names[31] = { "20", "25", "31.5", "40", "50", "63", "80", "100", "125", "160", "200", "250", "315", "400", "500", "630",
                                         "800", "1k", "1.25k", "1.6k", "2k", "2.5k", "3.15k", "4k", "5k", "6.3k", "8k", "10k", "12.5k", "16k", "20k" };
        return names[juce::jlimit (0, 30, band)];
    }

    void setPlain (juce::AudioProcessorValueTreeState& vts, const juce::String& id, float value)
    {
        if (auto* p = vts.getParameter (id))
        {
            p->beginChangeGesture();
            p->setValueNotifyingHost (p->convertTo0to1 (value));
            p->endChangeGesture();
        }
    }

    float plainOf (juce::AudioProcessorValueTreeState& vts, const juce::String& id)
    {
        if (auto* v = vts.getRawParameterValue (id))
            return v->load();
        return 0.0f;
    }
} // namespace

//==================================================================================================
GraphicEqView::GraphicEqView (juce::AudioProcessorValueTreeState& state) : vts (state)
{
    setTitle ("Graphic EQ");
    setDescription ("31 faders on the ISO third-octave centres. Left and Right select a band, Up and Down change its gain.");
    setWantsKeyboardFocus (true);
}

int GraphicEqView::layout() const { return juce::roundToInt (plainOf (vts, "geqBands")); }

float GraphicEqView::gainOf (int band) const { return plainOf (vts, geqId (band)); }

void GraphicEqView::setGain (int band, float db)
{
    if (auto* p = vts.getParameter (geqId (band)))
        p->setValueNotifyingHost (p->convertTo0to1 (juce::jlimit (-12.0f, 12.0f, db)));
}

juce::Rectangle<float> GraphicEqView::plotArea() const
{
    auto r = getLocalBounds().toFloat().reduced (8.0f, 6.0f);
    r.removeFromBottom (14.0f);
    r.removeFromLeft (26.0f);
    return r;
}

int GraphicEqView::columnAt (float x) const
{
    const auto r = plotArea();
    const int k = (int) std::floor ((x - r.getX()) / (r.getWidth() / (float) dsp::GraphicEq::kBands));
    return juce::jlimit (0, dsp::GraphicEq::kBands - 1, k);
}

void GraphicEqView::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();
    drawPanel (g, bounds, 6.0f);
    const auto r = plotArea();
    const int lay = layout();
    const bool on = plainOf (vts, "geqOn") > 0.5f;
    auto dbToY = [r] (float db) { return juce::jmap (juce::jlimit (-12.0f, 12.0f, db), -12.0f, 12.0f, r.getBottom(), r.getY()); };
    g.setFont (font (9.0f));
    for (float db : { 12.0f, 6.0f, 0.0f, -6.0f, -12.0f })
    {
        g.setColour (c::panelEdge.withAlpha (db == 0.0f ? 0.9f : 0.45f));
        g.drawHorizontalLine ((int) dbToY (db), r.getX(), r.getRight());
        g.setColour (c::textMuted);
        g.drawText (juce::String ((int) db), juce::Rectangle<float> (r.getX() - 26.0f, dbToY (db) - 6.0f, 22.0f, 12.0f),
                    juce::Justification::right);
    }
    const float w = r.getWidth() / (float) dsp::GraphicEq::kBands;
    for (int k = 0; k < dsp::GraphicEq::kBands; ++k)
    {
        const bool active = dsp::GraphicEq::inLayout (k, lay);
        const float x = r.getX() + w * ((float) k + 0.5f);
        const float gain = gainOf (k);
        g.setColour (c::panelEdge.withAlpha (active ? 0.8f : 0.3f));
        g.drawVerticalLine ((int) x, r.getY(), r.getBottom());
        const auto col = (on && active ? c::accent : c::textMuted).withAlpha (active ? 1.0f : 0.35f);
        const float y0 = dbToY (0.0f), y1 = dbToY (gain);
        g.setColour (col.withAlpha (active ? 0.55f : 0.2f));
        g.fillRect (juce::Rectangle<float> (x - w * 0.28f, std::min (y0, y1), w * 0.56f, std::abs (y1 - y0)));
        g.setColour (col);
        g.fillRoundedRectangle (juce::Rectangle<float> (x - w * 0.36f, y1 - 3.0f, w * 0.72f, 6.0f), 2.0f);
        if (k == focusBand && hasKeyboardFocus (false))
        {
            g.setColour (c::highlight);
            g.drawRect (juce::Rectangle<float> (x - w * 0.45f, r.getY(), w * 0.9f, r.getHeight()), 1.0f);
        }
        if (active && (lay == 0 || k % 2 == 1 || lay == 1))
        {
            g.setColour (c::textMuted);
            g.drawText (isoLabel (k), juce::Rectangle<float> (x - w, r.getBottom() + 1.0f, 2.0f * w, 12.0f),
                        juce::Justification::centred);
        }
    }
    // Realised response (with the Accurate correction when it is on).
    dsp::GraphicEq eq;
    eq.prepare (48000.0);
    dsp::GraphicEq::Settings s;
    s.enabled = true;
    s.layout = lay;
    s.accurate = plainOf (vts, "geqAccurate") > 0.5f;
    for (int k = 0; k < dsp::GraphicEq::kBands; ++k)
        s.gainDb[(std::size_t) k] = gainOf (k);
    eq.configure (s);
    juce::Path curve;
    for (int px = 0; px <= (int) r.getWidth(); px += 2)
    {
        const double pos = (double) px / (double) w - 0.5; // band index units
        const double hz = 1000.0 * std::pow (10.0, (pos - 17.0) / 10.0);
        const float y = dbToY ((float) eq.responseDb (juce::jlimit (15.0, 22000.0, hz)));
        if (px == 0)
            curve.startNewSubPath (r.getX() + (float) px, y);
        else
            curve.lineTo (r.getX() + (float) px, y);
    }
    g.setColour (c::highlight.withAlpha (on ? 0.9f : 0.35f));
    g.strokePath (curve, juce::PathStrokeType (1.6f));
    if (! on)
    {
        g.setColour (c::textMuted);
        g.setFont (font (11.0f, true));
        g.drawText ("GRAPHIC EQ OFF", r, juce::Justification::centredTop);
    }
}

void GraphicEqView::mouseDown (const juce::MouseEvent& e)
{
    const int k = columnAt (e.position.x);
    if (! dsp::GraphicEq::inLayout (k, layout()))
        return;
    dragBand = focusBand = k;
    if (auto* p = vts.getParameter (geqId (k)))
        p->beginChangeGesture();
    mouseDrag (e);
}

void GraphicEqView::mouseDrag (const juce::MouseEvent& e)
{
    if (dragBand < 0)
        return;
    const auto r = plotArea();
    setGain (dragBand, juce::jmap (e.position.y, r.getBottom(), r.getY(), -12.0f, 12.0f));
    repaint();
}

void GraphicEqView::mouseUp (const juce::MouseEvent&)
{
    if (dragBand >= 0)
        if (auto* p = vts.getParameter (geqId (dragBand)))
            p->endChangeGesture();
    dragBand = -1;
}

void GraphicEqView::mouseDoubleClick (const juce::MouseEvent& e)
{
    const int k = columnAt (e.position.x);
    setPlain (vts, geqId (k), 0.0f);
    repaint();
}

bool GraphicEqView::keyPressed (const juce::KeyPress& key)
{
    const int lay = layout();
    auto step = [&] (int dir) {
        int k = focusBand;
        for (int n = 0; n < dsp::GraphicEq::kBands; ++n)
        {
            k = (k + dir + dsp::GraphicEq::kBands) % dsp::GraphicEq::kBands;
            if (dsp::GraphicEq::inLayout (k, lay))
                break;
        }
        focusBand = k;
    };
    const float inc = key.getModifiers().isShiftDown() ? 0.1f : 0.5f;
    if (key.getKeyCode() == juce::KeyPress::leftKey)
        step (-1);
    else if (key.getKeyCode() == juce::KeyPress::rightKey)
        step (1);
    else if (key.getKeyCode() == juce::KeyPress::upKey)
        setPlain (vts, geqId (focusBand), gainOf (focusBand) + inc);
    else if (key.getKeyCode() == juce::KeyPress::downKey)
        setPlain (vts, geqId (focusBand), gainOf (focusBand) - inc);
    else if (key.getKeyCode() == juce::KeyPress::deleteKey || key.getKeyCode() == juce::KeyPress::backspaceKey)
        setPlain (vts, geqId (focusBand), 0.0f);
    else
        return false;
    repaint();
    return true;
}

std::unique_ptr<juce::AccessibilityHandler> GraphicEqView::createAccessibilityHandler()
{
    struct Value final : public juce::AccessibilityValueInterface
    {
        explicit Value (GraphicEqView& v) : view (v) {}
        bool isReadOnly() const override { return true; }
        double getCurrentValue() const override { return view.gainOf (view.focusBand); }
        void setValue (double) override {}
        juce::String getCurrentValueAsString() const override
        {
            return isoLabel (view.focusBand) + " Hz: " + juce::String (view.gainOf (view.focusBand), 1) + " dB";
        }
        void setValueAsString (const juce::String&) override {}
        AccessibleValueRange getRange() const override { return { { -12.0, 12.0 }, 0.1 }; }
        GraphicEqView& view;
    };
    return std::make_unique<juce::AccessibilityHandler> (*this, juce::AccessibilityRole::group,
                                                         juce::AccessibilityActions(),
                                                         juce::AccessibilityHandler::Interfaces { std::make_unique<Value> (*this) });
}

//==================================================================================================
HistoryView::HistoryView()
{
    setTitle ("ZHIA history");
    setDescription ("Budget drive reduction, budget trim and the strongest conflict attenuation over the last ten seconds");
}

void HistoryView::push (float budgetReductionDb, float trimDb, float conflictDb)
{
    series[0][(std::size_t) write] = -std::abs (budgetReductionDb);
    series[1][(std::size_t) write] = -std::abs (trimDb);
    series[2][(std::size_t) write] = std::min (0.0f, conflictDb);
    write = (write + 1) % kFrames;
    repaint();
}

void HistoryView::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();
    drawPanel (g, bounds, 6.0f);
    auto r = bounds.reduced (10.0f, 8.0f);
    auto title = r.removeFromTop (14.0f);
    g.setFont (font (10.0f, true));
    g.setColour (c::textMuted);
    g.drawText ("ZHIA HISTORY  10 s", title, juce::Justification::left);
    static const juce::Colour cols[3] = { c::zhia, c::generated, c::accent };
    static const char* names[3] = { "BUDGET", "TRIM", "CONFLICT" };
    auto legend = title;
    for (int s = 2; s >= 0; --s)
    {
        g.setColour (cols[s]);
        g.drawText (names[s], legend.removeFromRight (62.0f), juce::Justification::right);
    }
    constexpr float kRange = 24.0f;
    auto dbToY = [r] (float db) { return juce::jmap (juce::jlimit (-kRange, 0.0f, db), -kRange, 0.0f, r.getBottom(), r.getY()); };
    g.setFont (font (9.0f));
    for (float db : { 0.0f, -6.0f, -12.0f, -18.0f })
    {
        g.setColour (c::panelEdge.withAlpha (0.5f));
        g.drawHorizontalLine ((int) dbToY (db), r.getX(), r.getRight());
        g.setColour (c::textMuted);
        g.drawText (juce::String ((int) db), juce::Rectangle<float> (r.getX(), dbToY (db) - 11.0f, 26.0f, 10.0f), juce::Justification::left);
    }
    for (int s = 0; s < 3; ++s)
    {
        juce::Path p;
        for (int k = 0; k < kFrames; ++k)
        {
            const int idx = (write + k) % kFrames;
            const float x = r.getX() + r.getWidth() * (float) k / (float) (kFrames - 1);
            const float y = dbToY (series[(std::size_t) s][(std::size_t) idx]);
            if (k == 0)
                p.startNewSubPath (x, y);
            else
                p.lineTo (x, y);
        }
        g.setColour (cols[s]);
        g.strokePath (p, juce::PathStrokeType (1.4f));
    }
}

//==================================================================================================
SuggestionBar::SuggestionBar (juce::AudioProcessorValueTreeState& state, juce::UndoManager& undo) : vts (state), undoManager (undo)
{
    setTitle ("Assisted suggestions");
    for (int k = 0; k < 2; ++k)
    {
        auto& b = applyButtons[(std::size_t) k];
        b.setButtonText ("APPLY");
        b.setTooltip ("Apply this suggestion (one undo step).");
        b.onClick = [this, k] { apply (k); };
        addChildComponent (b);
    }
}

void SuggestionBar::setState (const State& s)
{
    state = s;
    std::vector<std::pair<int, Suggestion>> found; // priority, suggestion
    auto add = [&] (int priority, juce::String text, std::vector<std::pair<juce::String, float>> changes) {
        found.push_back ({ priority, { std::move (text), std::move (changes) } });
    };
    if (s.assisted)
    {
        if (s.outPeak > 0.99f && ! s.ceilingOn)
            add (0, "The output reaches 0 dBFS: enable the ceiling at -1 dBFS.", { { "ceilingOn", 1.0f }, { "ceiling", -1.0f } });
        if (! s.budgetOn && s.budgetRatioDb > s.budgetDb + 3.0f && s.generatedDb > -60.0f)
            add (1, "Generated components " + juce::String (s.budgetRatioDb - s.budgetDb, 1) + " dB over the budget: enable the Harmonic Budget.",
                 { { "budgetOn", 1.0f } });
        if (s.crestIn - s.crestOut > 6.0f && s.transientMode == 0)
            add (2, "Crest factor down " + juce::String (s.crestIn - s.crestOut, 1) + " dB: keep the transients (Transient: Preserve).",
                 { { "transientMode", 1.0f }, { "transientAmount", 0.6f } });
        int worst = 0;
        for (int k = 1; k < 4; ++k)
            if (s.conflictExcessDb[(std::size_t) k] > s.conflictExcessDb[(std::size_t) worst])
                worst = k;
        if (s.conflictExcessDb[(std::size_t) worst] > 3.0f && s.conflictMode < 2)
        {
            static const char* regions[4] = { "the low end", "the low mids", "the presence range", "the top" };
            add (3, juce::String ("Generated build-up in ") + regions[worst] + ": let Conflict Guard attenuate it.", { { "conflictMode", 2.0f } });
        }
        if (s.conflictExcessDb[0] > 1.0f && s.lowPreserveHz < 20.0f)
            add (4, "Low-end harmonics compete with the bass: keep the lows clean below 120 Hz.", { { "lowPreserve", 120.0f } });
        if (! s.autoGainOn && std::abs (s.outLufs - s.inLufs) > 3.0f && s.inLufs > -60.0f)
            add (5, "The output is " + juce::String (s.outLufs - s.inLufs, 1) + " LU from the input: enable Auto Gain to compare fairly.",
                 { { "autoGain", 1.0f } });
    }
    std::sort (found.begin(), found.end(), [] (const auto& a, const auto& b) { return a.first < b.first; });
    current.clear();
    for (const auto& f : found)
        if (current.size() < 2)
            current.push_back (f.second);
    for (int k = 0; k < 2; ++k)
        applyButtons[(std::size_t) k].setVisible (k < (int) current.size());
    setVisible (s.assisted);
    repaint();
}

void SuggestionBar::apply (int index)
{
    if (index < 0 || index >= (int) current.size())
        return;
    undoManager.beginNewTransaction ("Assisted suggestion");
    for (const auto& [id, value] : current[(std::size_t) index].changes)
        setPlain (vts, id, value);
    undoManager.beginNewTransaction();
}

void SuggestionBar::resized()
{
    auto r = getLocalBounds().reduced (4, 2);
    const int h = r.getHeight() / 2;
    for (int k = 0; k < 2; ++k)
        applyButtons[(std::size_t) k].setBounds (r.removeFromTop (h).removeFromRight (64).reduced (2, 2));
}

void SuggestionBar::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();
    drawPanel (g, bounds, 5.0f);
    auto r = bounds.reduced (10.0f, 2.0f);
    r.removeFromRight (70.0f);
    g.setFont (font (10.5f));
    const float h = r.getHeight() / 2.0f;
    if (current.empty())
    {
        g.setColour (c::textMuted);
        g.drawText ("ASSISTED: nothing to suggest right now.", r, juce::Justification::centredLeft);
        return;
    }
    for (const auto& s : current)
    {
        g.setColour (c::textPrimary);
        g.drawText (s.text, r.removeFromTop (h), juce::Justification::centredLeft, true);
    }
}

//==================================================================================================
PresetBrowser::PresetBrowser (presets::PresetManager& manager) : presetManager (manager)
{
    setTitle ("Preset browser");
    setWantsKeyboardFocus (true);
    search.setTextToShowWhenEmpty ("Search names, descriptions, sources...", c::textMuted);
    search.setTitle ("Search presets");
    search.onTextChange = [this] { refilter(); };
    search.onReturnKey = [this] { loadRow (list.getSelectedRow()); };
    search.onEscapeKey = [this] {
        if (onClose)
            onClose();
    };
    category.setTitle ("Category filter");
    intensity.setTitle ("Intensity filter");
    category.onChange = [this] { refilter(); };
    intensity.onChange = [this] { refilter(); };
    list.setRowHeight (22);
    list.setColour (juce::ListBox::backgroundColourId, c::panel);
    list.setTitle ("Presets");
    close.onClick = [this] {
        if (onClose)
            onClose();
    };
    for (juce::Component* comp : { (juce::Component*) &search, (juce::Component*) &category, (juce::Component*) &intensity,
                                   (juce::Component*) &list, (juce::Component*) &close })
        addAndMakeVisible (comp);
}

void PresetBrowser::open()
{
    juce::StringArray cats, ints;
    for (const auto& p : presetManager.getPresets())
    {
        cats.addIfNotAlreadyThere (p.category);
        if (p.intensity.isNotEmpty())
            ints.addIfNotAlreadyThere (p.intensity);
    }
    cats.sort (true);
    category.clear (juce::dontSendNotification);
    category.addItem ("All categories", 1);
    for (int i = 0; i < cats.size(); ++i)
        category.addItem (cats[i], i + 2);
    category.setSelectedId (1, juce::dontSendNotification);
    intensity.clear (juce::dontSendNotification);
    intensity.addItem ("Any intensity", 1);
    for (int i = 0; i < ints.size(); ++i)
        intensity.addItem (ints[i], i + 2);
    intensity.setSelectedId (1, juce::dontSendNotification);
    refilter();
    const int cur = presetManager.getCurrentIndex();
    for (int r = 0; r < (int) shown.size(); ++r)
        if (shown[(std::size_t) r] == cur)
            list.selectRow (r);
    search.grabKeyboardFocus();
}

void PresetBrowser::refilter()
{
    const auto q = search.getText().trim().toLowerCase();
    const auto cat = category.getSelectedId() > 1 ? category.getText() : juce::String();
    const auto inten = intensity.getSelectedId() > 1 ? intensity.getText() : juce::String();
    shown.clear();
    const auto& all = presetManager.getPresets();
    for (int i = 0; i < (int) all.size(); ++i)
    {
        const auto& p = all[(std::size_t) i];
        if (cat.isNotEmpty() && p.category != cat)
            continue;
        if (inten.isNotEmpty() && p.intensity != inten)
            continue;
        if (q.isNotEmpty())
        {
            const auto hay = (p.name + " " + p.category + " " + p.description + " " + p.intendedSource + " " + p.intendedResult + " " + p.modules)
                                 .toLowerCase();
            bool all_ = true;
            for (const auto& word : juce::StringArray::fromTokens (q, " ", ""))
                if (word.isNotEmpty() && ! hay.contains (word))
                    all_ = false;
            if (! all_)
                continue;
        }
        shown.push_back (i);
    }
    list.updateContent();
    list.repaint();
    detail = juce::String ((int) shown.size()) + " presets";
    repaint();
}

void PresetBrowser::paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool selected)
{
    if (row < 0 || row >= (int) shown.size())
        return;
    const auto& p = presetManager.getPresets()[(std::size_t) shown[(std::size_t) row]];
    if (selected)
        g.fillAll (c::accent.withAlpha (0.35f));
    g.setColour (c::textPrimary);
    g.setFont (font (12.0f, true));
    g.drawText (p.name, 8, 0, width / 2, height, juce::Justification::centredLeft, true);
    g.setColour (c::textMuted);
    g.setFont (font (11.0f));
    g.drawText (p.category + (p.intensity.isNotEmpty() ? "  /  " + p.intensity : juce::String()), width / 2, 0, width / 2 - 8, height,
                juce::Justification::centredRight, true);
}

void PresetBrowser::selectedRowsChanged (int row)
{
    if (row >= 0 && row < (int) shown.size())
    {
        const auto& p = presetManager.getPresets()[(std::size_t) shown[(std::size_t) row]];
        detail = p.description + (p.intendedSource.isNotEmpty() ? "   Source: " + p.intendedSource : juce::String())
                 + (p.intendedResult.isNotEmpty() ? "   Result: " + p.intendedResult : juce::String());
    }
    repaint();
}

void PresetBrowser::listBoxItemDoubleClicked (int row, const juce::MouseEvent&) { loadRow (row); }
void PresetBrowser::returnKeyPressed (int row) { loadRow (row); }

void PresetBrowser::loadRow (int row)
{
    if (row < 0 || row >= (int) shown.size())
        return;
    presetManager.load (shown[(std::size_t) row]);
    if (onClose)
        onClose();
}

bool PresetBrowser::keyPressed (const juce::KeyPress& key)
{
    if (key == juce::KeyPress::escapeKey)
    {
        if (onClose)
            onClose();
        return true;
    }
    return false;
}

void PresetBrowser::resized()
{
    auto r = getLocalBounds().reduced (16);
    auto top = r.removeFromTop (28);
    close.setBounds (top.removeFromRight (70));
    top.removeFromRight (8);
    intensity.setBounds (top.removeFromRight (150));
    top.removeFromRight (8);
    category.setBounds (top.removeFromRight (190));
    top.removeFromRight (8);
    search.setBounds (top);
    r.removeFromTop (8);
    r.removeFromBottom (44);
    list.setBounds (r);
}

void PresetBrowser::paint (juce::Graphics& g)
{
    g.fillAll (c::background.withAlpha (0.96f));
    auto r = getLocalBounds().reduced (16);
    g.setColour (c::panelEdge);
    g.drawRect (getLocalBounds().toFloat().reduced (2.0f), 1.0f);
    g.setColour (c::textPrimary);
    g.setFont (font (11.5f));
    g.drawFittedText (detail, r.removeFromBottom (40), juce::Justification::centredLeft, 2);
}

} // namespace zygote::distort::ui
