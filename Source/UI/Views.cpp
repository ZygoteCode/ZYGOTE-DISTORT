#include "UI/Views.h"

#include "DSP/Filters/Svf.h"

namespace zygote::distort::ui
{
namespace c = colours;
using dsp::FilterType;
using dsp::Svf;

namespace
{
    constexpr float kSpecMinDb = -96.0f, kSpecMaxDb = 6.0f;

    juce::Colour moduleColour (int m)
    {
        switch ((dsp::ModuleId) m)
        {
            case dsp::ModuleId::Distortion: return c::distortion;
            case dsp::ModuleId::Driver:     return c::driver;
            case dsp::ModuleId::Exciter:    return c::exciter;
            default:                        return c::saturator;
        }
    }

    juce::String fmtDb (float v, int decimals = 1)
    {
        if (v <= -119.0f)
            return "-inf";
        return juce::String (v, decimals);
    }
} // namespace

//==================================================================================================
SpectrumView::SpectrumView()
{
    window.resize ((std::size_t) kFftSize);
    for (int i = 0; i < kFftSize; ++i)
        window[(std::size_t) i] = 0.5f - 0.5f * std::cos (2.0f * juce::MathConstants<float>::pi * (float) i / (float) (kFftSize - 1));
    work.assign ((std::size_t) (2 * kFftSize), 0.0f);
    power.assign ((std::size_t) (kFftSize / 2 + 1), 0.0f);
    inDb.assign ((std::size_t) (kFftSize / 2 + 1), kSpecMinDb);
    outDb = inDb;
    genDb = inDb;
    inPk = outPk = genPk = inDb;
    setTitle ("Spectrum analyser");
    setDescription ("Input, output and generated-component spectra. F freezes, P holds peaks, Z changes the zoom, B shows the bands; "
                    "drag the crossover lines and the post-EQ handles.");
    setWantsKeyboardFocus (true);
}

void SpectrumView::toggleFreeze() { frozen = ! frozen; repaint(); }

void SpectrumView::togglePeakHold()
{
    peakHold = ! peakHold;
    inPk = inDb;
    outPk = outDb;
    genPk = genDb;
    repaint();
}

void SpectrumView::cycleZoom()
{
    static constexpr float ranges[4][2] = { { 20.0f, 20000.0f }, { 20.0f, 1000.0f }, { 100.0f, 5000.0f }, { 1000.0f, 20000.0f } };
    zoom = (zoom + 1) % 4;
    fLo = ranges[zoom][0];
    fHi = ranges[zoom][1];
    repaint();
}

juce::Rectangle<float> SpectrumView::plotArea() const
{
    auto r = getLocalBounds().toFloat().reduced (8.0f, 8.0f);
    r.removeFromBottom (14.0f);
    return r;
}

float SpectrumView::plain (const char* id) const
{
    if (vts != nullptr)
        if (auto* v = vts->getRawParameterValue (id))
            return v->load();
    return 0.0f;
}

void SpectrumView::setPlain (const juce::String& id, float v)
{
    if (vts != nullptr)
        if (auto* p = vts->getParameter (id))
            p->setValueNotifyingHost (p->convertTo0to1 (v));
}

float SpectrumView::xToFreq (float x, juce::Rectangle<float> r) const
{
    return fLo * std::pow (fHi / fLo, juce::jlimit (0.0f, 1.0f, (x - r.getX()) / r.getWidth()));
}

juce::Point<float> SpectrumView::handlePos (int h) const
{
    const auto r = plotArea();
    if (h < 7)
        return { freqToX (plain (("xover" + juce::String (h + 1)).toRawUTF8()), r), r.getY() + 8.0f };
    const juce::String p = h == 10 ? "postB1" : "postB2";
    const float db = plain ((p + "Gain").toRawUTF8());
    return { freqToX (plain ((p + "Freq").toRawUTF8()), r), juce::jmap (juce::jlimit (-18.0f, 18.0f, db), -18.0f, 18.0f, r.getBottom(), r.getY()) };
}

int SpectrumView::handleAt (juce::Point<float> p) const
{
    if (vts == nullptr)
        return -1;
    if (plain ("postEqOn") > 0.5f)
        for (int h : { 10, 11 })
            if (handlePos (h).getDistanceFrom (p) < 9.0f)
                return h;
    const int bands = juce::roundToInt (plain ("bands"));
    const auto r = plotArea();
    for (int k = 0; k < bands - 1; ++k)
        if (std::abs (handlePos (k).x - p.x) < 6.0f && p.y >= r.getY() && p.y <= r.getBottom())
            return k;
    return -1;
}

void SpectrumView::mouseDown (const juce::MouseEvent& e)
{
    if (buttons[0].contains (e.position)) { toggleFreeze(); return; }
    if (buttons[1].contains (e.position)) { togglePeakHold(); return; }
    if (buttons[2].contains (e.position)) { cycleZoom(); return; }
    if (buttons[3].contains (e.position)) { showBands = ! showBands; repaint(); return; }
    dragHandle = handleAt (e.position);
    if (dragHandle >= 0 && vts != nullptr)
    {
        const juce::String p = dragHandle == 10 ? "postB1" : "postB2";
        for (const juce::String& id : dragHandle < 7 ? juce::StringArray { "xover" + juce::String (dragHandle + 1) }
                                                     : juce::StringArray { p + "Freq", p + "Gain" })
            if (auto* prm = vts->getParameter (id))
                prm->beginChangeGesture();
    }
}

void SpectrumView::mouseDrag (const juce::MouseEvent& e)
{
    if (dragHandle < 0)
        return;
    const auto r = plotArea();
    const float hz = xToFreq (e.position.x, r);
    if (dragHandle < 7)
        setPlain ("xover" + juce::String (dragHandle + 1), hz);
    else
    {
        const juce::String p = dragHandle == 10 ? "postB1" : "postB2";
        setPlain (p + "Freq", hz);
        setPlain (p + "Gain", juce::jmap (e.position.y, r.getBottom(), r.getY(), -18.0f, 18.0f));
    }
    repaint();
}

void SpectrumView::mouseUp (const juce::MouseEvent&)
{
    if (dragHandle >= 0 && vts != nullptr)
    {
        const juce::String p = dragHandle == 10 ? "postB1" : "postB2";
        for (const juce::String& id : dragHandle < 7 ? juce::StringArray { "xover" + juce::String (dragHandle + 1) }
                                                     : juce::StringArray { p + "Freq", p + "Gain" })
            if (auto* prm = vts->getParameter (id))
                prm->endChangeGesture();
    }
    dragHandle = -1;
}

void SpectrumView::mouseDoubleClick (const juce::MouseEvent&)
{
    zoom = 3;
    cycleZoom(); // back to the full range
}

void SpectrumView::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    const int h = handleAt (e.position);
    if (h >= 10)
    {
        const juce::String id = h == 10 ? "postB1Q" : "postB2Q";
        setPlain (id, juce::jlimit (0.1f, 12.0f, plain (id.toRawUTF8()) * (w.deltaY > 0.0f ? 1.15f : 1.0f / 1.15f)));
        return;
    }
    // Zoom around the frequency under the cursor.
    const auto r = plotArea();
    const float centre = xToFreq (e.position.x, r);
    const float span = std::log (fHi / fLo) * (w.deltaY > 0.0f ? 0.8f : 1.25f);
    const float t = (e.position.x - r.getX()) / r.getWidth();
    fLo = juce::jlimit (10.0f, 20000.0f, centre / std::exp (span * t));
    fHi = juce::jlimit (fLo * 4.0f, 24000.0f, centre * std::exp (span * (1.0f - t)));
    repaint();
}

bool SpectrumView::keyPressed (const juce::KeyPress& key)
{
    const auto ch = juce::CharacterFunctions::toLowerCase (key.getTextCharacter());
    if (ch == 'f') { toggleFreeze(); return true; }
    if (ch == 'p') { togglePeakHold(); return true; }
    if (ch == 'z') { cycleZoom(); return true; }
    if (ch == 'b') { showBands = ! showBands; repaint(); return true; }
    return false;
}

void SpectrumView::analyse (const std::array<const float*, 2>& x, std::vector<float>& display)
{
    // Mean power of the two channels (Hann window, coherent gain 0.5: a full-scale sine reads 0 dBFS).
    const float norm = 4.0f / (float) kFftSize;
    std::fill (power.begin(), power.end(), 0.0f);
    for (int c = 0; c < 2; ++c)
    {
        std::fill (work.begin(), work.end(), 0.0f);
        for (int i = 0; i < kFftSize; ++i)
            work[(std::size_t) i] = x[(std::size_t) c][i] * window[(std::size_t) i];
        fft.performFrequencyOnlyForwardTransform (work.data(), true);
        for (int b = 0; b <= kFftSize / 2; ++b)
        {
            const float a = work[(std::size_t) b] * norm;
            power[(std::size_t) b] += 0.5f * a * a;
        }
    }
    for (int b = 0; b <= kFftSize / 2; ++b)
    {
        const float db = 10.0f * std::log10 (std::max (power[(std::size_t) b], 1.0e-14f));
        float& d = display[(std::size_t) b];
        d = db > d ? db : d - 1.5f; // fast rise, ~45 dB/s fall at 30 Hz refresh
        d = juce::jlimit (kSpecMinDb - 10.0f, kSpecMaxDb + 6.0f, d);
    }
}

void SpectrumView::push (const std::array<const float*, 2>& in, const std::array<const float*, 2>& out,
                         const std::array<const float*, 2>& gen, double sampleRate)
{
    rate = sampleRate > 0.0 ? sampleRate : 48000.0;
    if (! frozen)
    {
        analyse (in, inDb);
        analyse (out, outDb);
        analyse (gen, genDb);
        for (std::size_t b = 0; b < inDb.size(); ++b)
        {
            inPk[b] = std::max (inPk[b], inDb[b]);
            outPk[b] = std::max (outPk[b], outDb[b]);
            genPk[b] = std::max (genPk[b], genDb[b]);
        }
    }
    repaint();
}

float SpectrumView::freqToX (float hz, juce::Rectangle<float> r) const
{
    const float t = std::log (juce::jlimit (fLo, fHi, hz) / fLo) / std::log (fHi / fLo);
    return r.getX() + t * r.getWidth();
}

void SpectrumView::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();
    drawPanel (g, bounds, 6.0f);
    auto r = bounds.reduced (8.0f, 8.0f);
    r.removeFromBottom (14.0f);
    auto dbToY = [r] (float db) { return juce::jmap (juce::jlimit (kSpecMinDb, kSpecMaxDb, db), kSpecMinDb, kSpecMaxDb, r.getBottom(), r.getY()); };

    g.setFont (font (10.0f));
    for (float hz : { 20.0f, 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f, 20000.0f })
    {
        if (hz <= fLo * 1.01f || hz >= fHi * 0.99f)
            continue;
        const float x = freqToX (hz, r);
        g.setColour (c::panelEdge.withAlpha (0.6f));
        g.drawVerticalLine ((int) x, r.getY(), r.getBottom());
        g.setColour (c::textMuted);
        g.drawText (hz >= 1000.0f ? juce::String ((int) (hz / 1000.0f)) + "k" : juce::String ((int) hz),
                    juce::Rectangle<float> (x - 16.0f, r.getBottom() + 1.0f, 32.0f, 12.0f), juce::Justification::centred);
    }
    for (float db : { 0.0f, -24.0f, -48.0f, -72.0f })
    {
        const float y = dbToY (db);
        g.setColour (c::panelEdge.withAlpha (0.6f));
        g.drawHorizontalLine ((int) y, r.getX(), r.getRight());
        g.setColour (c::textMuted);
        g.drawText (juce::String ((int) db), juce::Rectangle<float> (r.getX() + 2.0f, y - 12.0f, 30.0f, 11.0f), juce::Justification::left);
    }

    auto curve = [&] (const std::vector<float>& d, juce::Colour col, float thickness, bool fill) {
        juce::Path p;
        bool started = false;
        const int bins = kFftSize / 2;
        const float binsPerHz = (float) kFftSize / (float) rate;
        for (int px = 0; px <= (int) r.getWidth(); px += 2)
        {
            // Each pixel covers [f0, f1): below one bin per pixel the curve is interpolated between
            // bins (smooth low end); above, the pixel shows the largest bin in its own span (peaks
            // of harmonics stay visible without widening them).
            const float f0 = fLo * std::pow (fHi / fLo, (float) px / r.getWidth());
            const float f1 = fLo * std::pow (fHi / fLo, (float) (px + 2) / r.getWidth());
            const float pos0 = f0 * binsPerHz, pos1 = f1 * binsPerHz;
            float v;
            if (pos1 - pos0 < 1.0f)
            {
                const int b = juce::jlimit (1, bins - 1, (int) pos0);
                const float frac = juce::jlimit (0.0f, 1.0f, pos0 - (float) b);
                v = d[(std::size_t) b] + frac * (d[(std::size_t) b + 1] - d[(std::size_t) b]);
            }
            else
            {
                const int b0 = juce::jlimit (1, bins, (int) std::ceil (pos0));
                const int b1 = juce::jlimit (b0, bins, (int) std::floor (pos1));
                v = kSpecMinDb - 10.0f;
                for (int b = b0; b <= b1; ++b)
                    v = std::max (v, d[(std::size_t) b]);
            }
            const float x = r.getX() + (float) px, y = dbToY (v);
            if (! started)
            {
                p.startNewSubPath (x, y);
                started = true;
            }
            else
                p.lineTo (x, y);
        }
        if (fill)
        {
            juce::Path f (p);
            f.lineTo (r.getRight(), r.getBottom());
            f.lineTo (r.getX(), r.getBottom());
            f.closeSubPath();
            g.setColour (col.withAlpha (0.12f));
            g.fillPath (f);
        }
        g.setColour (col);
        g.strokePath (p, juce::PathStrokeType (thickness));
    };
    // Bands (shaded between the crossover lines).
    const int bands = vts != nullptr ? juce::roundToInt (plain ("bands")) : 1;
    if (showBands && bands > 1)
    {
        float prev = r.getX();
        for (int k = 0; k < bands; ++k)
        {
            const float next = k < bands - 1 ? handlePos (k).x : r.getRight();
            if (k % 2 == 1)
            {
                g.setColour (c::accent.withAlpha (0.06f));
                g.fillRect (juce::Rectangle<float> (prev, r.getY(), next - prev, r.getHeight()));
            }
            g.setColour (c::textMuted.withAlpha (0.8f));
            g.setFont (font (9.5f, true));
            g.drawText ("B" + juce::String (k + 1), juce::Rectangle<float> (prev, r.getBottom() - 13.0f, next - prev, 12.0f),
                        juce::Justification::centred);
            prev = next;
        }
    }
    if (peakHold)
    {
        curve (outPk, c::metalLight.withAlpha (0.35f), 1.0f, false);
        curve (genPk, c::generated.withAlpha (0.35f), 1.0f, false);
    }
    curve (inDb, c::textMuted, 1.0f, false);
    curve (genDb, c::generated, 1.4f, true);
    curve (outDb, c::metalLight, 1.4f, false);
    // Crossover lines (draggable).
    for (int k = 0; k < bands - 1; ++k)
    {
        const auto hp = handlePos (k);
        g.setColour (c::accent.withAlpha (k == dragHandle ? 1.0f : 0.7f));
        const float dash[2] = { 4.0f, 3.0f };
        g.drawDashedLine (juce::Line<float> (hp.x, r.getY(), hp.x, r.getBottom()), dash, 2, 1.0f);
        g.fillEllipse (juce::Rectangle<float> (7.0f, 7.0f).withCentre (hp));
    }
    // Post-EQ response and its two bell handles (drag: frequency and gain; wheel: Q).
    if (vts != nullptr && plain ("postEqOn") > 0.5f)
    {
        auto setup = [this] (Svf& f, FilterType t, const char* hz, const char* db, const char* q) {
            f.setup (t, plain (hz), q != nullptr ? plain (q) : 0.7, plain (db), 48000.0);
        };
        Svf ls, b1, b2, hs;
        setup (ls, FilterType::LowShelf, "postLsFreq", "postLsGain", nullptr);
        setup (b1, FilterType::Bell, "postB1Freq", "postB1Gain", "postB1Q");
        setup (b2, FilterType::Bell, "postB2Freq", "postB2Gain", "postB2Q");
        setup (hs, FilterType::HighShelf, "postHsFreq", "postHsGain", nullptr);
        juce::Path eqp;
        for (int px = 0; px <= (int) r.getWidth(); px += 2)
        {
            const double hz = (double) xToFreq (r.getX() + (float) px, r);
            const double db = ls.magnitudeDb (hz, 48000.0) + b1.magnitudeDb (hz, 48000.0) + b2.magnitudeDb (hz, 48000.0) + hs.magnitudeDb (hz, 48000.0);
            const float y = juce::jmap ((float) juce::jlimit (-18.0, 18.0, db), -18.0f, 18.0f, r.getBottom(), r.getY());
            if (px == 0)
                eqp.startNewSubPath (r.getX(), y);
            else
                eqp.lineTo (r.getX() + (float) px, y);
        }
        g.setColour (c::highlight.withAlpha (0.8f));
        g.strokePath (eqp, juce::PathStrokeType (1.3f));
        for (int h : { 10, 11 })
        {
            g.setColour (h == dragHandle ? c::highlight : c::highlight.withAlpha (0.75f));
            g.drawEllipse (juce::Rectangle<float> (11.0f, 11.0f).withCentre (handlePos (h)), 1.6f);
            g.drawText (h == 10 ? "1" : "2", juce::Rectangle<float> (11.0f, 11.0f).withCentre (handlePos (h)), juce::Justification::centred);
        }
    }
    // Tool buttons and the monitor label.
    {
        g.setFont (font (9.5f, true));
        auto row = r.withHeight (14.0f).withTrimmedTop (2.0f).withWidth (232.0f);
        static const char* names[4] = { "FREEZE", "PEAK", "ZOOM", "BANDS" };
        const bool states[4] = { frozen, peakHold, zoom != 0, showBands };
        for (int k = 0; k < 4; ++k)
        {
            buttons[(std::size_t) k] = row.removeFromLeft (56.0f).reduced (1.0f, 0.0f);
            g.setColour (states[k] ? c::accent.withAlpha (0.6f) : c::panelRaised);
            g.fillRoundedRectangle (buttons[(std::size_t) k], 2.0f);
            g.setColour (states[k] ? c::textPrimary : c::textMuted);
            g.drawText (names[k], buttons[(std::size_t) k], juce::Justification::centred);
        }
        if (monitorLabel.isNotEmpty())
        {
            g.setColour (c::highlight);
            g.drawText (monitorLabel, r.withTrimmedTop (18.0f).withHeight (14.0f), juce::Justification::left);
        }
    }

    auto legend = bounds.reduced (12.0f, 10.0f).removeFromTop (14.0f);
    g.setFont (font (11.0f, true));
    auto item = [&] (const juce::String& text, juce::Colour col) {
        auto box = legend.removeFromRight (juce::GlyphArrangement::getStringWidth (font (11.0f, true), text) + 22.0f);
        g.setColour (col);
        g.fillRect (box.removeFromLeft (10.0f).withSizeKeepingCentre (10.0f, 3.0f));
        g.setColour (c::textSecondary);
        g.drawText (text, box.withTrimmedLeft (4.0f), juce::Justification::centredLeft);
    };
    item ("GENERATED", c::generated);
    item ("OUTPUT", c::metalLight);
    item ("INPUT", c::textMuted);
}

//==================================================================================================
HarmonicPanel::HarmonicPanel()
{
    setTitle ("Harmonics of these settings");
    setDescription ("Measured harmonics, THD, intermodulation and aliasing of the current settings");
}

void HarmonicPanel::setResult (const HarmonicResult& r)
{
    if (r.version != result.version || r.valid != result.valid)
    {
        result = r;
        repaint();
    }
}

void HarmonicPanel::setShowWithoutZhia (bool without)
{
    if (without != showWithout)
    {
        showWithout = without;
        repaint();
    }
}

void HarmonicPanel::mouseUp (const juce::MouseEvent& e)
{
    if (toggleWith.contains (e.position))
    {
        showMap = false;
        setShowWithoutZhia (false);
        repaint();
    }
    else if (toggleWithout.contains (e.position))
    {
        showMap = false;
        setShowWithoutZhia (true);
        repaint();
    }
    else if (toggleMap.contains (e.position))
    {
        showMap = true;
        repaint();
    }
    else if (showMap && mapGrid.contains (e.position) && hoverRow >= 0)
    {
        mapLevel = hoverRow;
        repaint();
    }
}

void HarmonicPanel::mouseMove (const juce::MouseEvent& e)
{
    if (! showMap || ! mapGrid.contains (e.position))
    {
        if (hoverRow >= 0)
        {
            hoverRow = hoverCol = -1;
            repaint();
        }
        return;
    }
    const int rows = HarmonicMap::kLevels, cols = 10;
    const int row = rows - 1 - juce::jlimit (0, rows - 1, (int) ((e.position.y - mapGrid.getY()) / (mapGrid.getHeight() / (float) rows)));
    const int col = juce::jlimit (0, cols - 1, (int) ((e.position.x - mapGrid.getX()) / (mapGrid.getWidth() / (float) cols)));
    if (row != hoverRow || col != hoverCol)
    {
        hoverRow = row;
        hoverCol = col;
        repaint();
    }
}

void HarmonicPanel::mouseExit (const juce::MouseEvent&)
{
    hoverRow = hoverCol = -1;
    repaint();
}

void HarmonicPanel::paintMap (juce::Graphics& g, juce::Rectangle<float> r)
{
    // Rows: input level (-36 .. 0 dBFS, loudest on top); columns: H2..H10 and THD, relative to the
    // fundamental. Click a row to read it out below; hover a cell for its value.
    const int rows = HarmonicMap::kLevels, cols = 10;
    auto footer = r.removeFromBottom (28.0f);
    auto labels = r.removeFromLeft (34.0f);
    auto heads = r.removeFromTop (12.0f);
    mapGrid = r;
    const float cw = r.getWidth() / (float) cols, rh = r.getHeight() / (float) rows;
    g.setFont (font (9.0f, true));
    for (int k = 0; k < cols; ++k)
    {
        g.setColour (c::textMuted);
        g.drawText (k < 9 ? "H" + juce::String (k + 2) : juce::String ("THD"), juce::Rectangle<float> (r.getX() + cw * (float) k, heads.getY(), cw, 12.0f),
                    juce::Justification::centred);
    }
    for (int lv = 0; lv < rows; ++lv)
    {
        const float y = r.getY() + rh * (float) (rows - 1 - lv);
        g.setColour (lv == mapLevel ? c::highlight : c::textMuted);
        g.drawText (juce::String ((int) HarmonicMap::levelsDb[(std::size_t) lv]), juce::Rectangle<float> (labels.getX(), y, labels.getWidth() - 4.0f, rh),
                    juce::Justification::centredRight);
        for (int k = 0; k < cols; ++k)
        {
            const float db = k < 9 ? result.map.harmonicDb[(std::size_t) lv][(std::size_t) (k + 2)] : result.map.thdDb[(std::size_t) lv];
            const float t = juce::jlimit (0.0f, 1.0f, (db + 100.0f) / 100.0f);
            g.setColour (c::panel.interpolatedWith (k < 9 ? c::generated : c::zhia, t));
            auto cell = juce::Rectangle<float> (r.getX() + cw * (float) k, y, cw, rh).reduced (1.0f);
            g.fillRect (cell);
            if (lv == hoverRow && k == hoverCol)
            {
                g.setColour (c::textPrimary);
                g.drawRect (cell, 1.0f);
            }
        }
        if (lv == mapLevel)
        {
            g.setColour (c::highlight.withAlpha (0.7f));
            g.drawRect (juce::Rectangle<float> (r.getX(), y, r.getWidth(), rh), 1.0f);
        }
    }
    g.setFont (font (10.5f));
    g.setColour (c::textSecondary);
    juce::String text;
    if (hoverRow >= 0 && hoverCol >= 0)
    {
        const float db = hoverCol < 9 ? result.map.harmonicDb[(std::size_t) hoverRow][(std::size_t) (hoverCol + 2)] : result.map.thdDb[(std::size_t) hoverRow];
        text = juce::String ((int) HarmonicMap::levelsDb[(std::size_t) hoverRow]) + " dBFS in: " + (hoverCol < 9 ? "H" + juce::String (hoverCol + 2) : juce::String ("THD"))
               + " " + juce::String (db, 1) + " dB";
    }
    else
    {
        const auto& m = result.map;
        text = juce::String ((int) HarmonicMap::levelsDb[(std::size_t) mapLevel]) + " dBFS in: H2 " + juce::String (m.harmonicDb[(std::size_t) mapLevel][2], 1)
               + ", H3 " + juce::String (m.harmonicDb[(std::size_t) mapLevel][3], 1) + ", THD " + juce::String (m.thdDb[(std::size_t) mapLevel], 1) + " dB";
    }
    g.drawText (text, footer, juce::Justification::centredLeft, true);
}

void HarmonicPanel::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();
    drawPanel (g, bounds, 6.0f);
    auto r = bounds.reduced (10.0f, 8.0f);
    auto title = r.removeFromTop (16.0f);
    // View selector: settings as they are / without ZHIA's automatic and dynamic actions.
    {
        g.setFont (font (10.0f, true));
        auto t = title;
        toggleMap = t.removeFromRight (42.0f);
        t.removeFromRight (4.0f);
        toggleWithout = t.removeFromRight (62.0f);
        t.removeFromRight (4.0f);
        toggleWith = t.removeFromRight (52.0f);
        auto drawToggle = [&] (juce::Rectangle<float> b, const juce::String& text, bool on) {
            g.setColour (on ? c::zhia.withAlpha (0.55f) : c::panelRaised);
            g.fillRoundedRectangle (b, 3.0f);
            g.setColour (on ? c::textPrimary : c::textMuted);
            g.drawText (text, b, juce::Justification::centred);
        };
        drawToggle (toggleWith, "ZHIA", ! showWithout && ! showMap);
        drawToggle (toggleWithout, "NO ZHIA", showWithout && ! showMap);
        drawToggle (toggleMap, "MAP", showMap);
        title.removeFromRight (168.0f);
    }
    g.setColour (c::textSecondary);
    g.setFont (font (12.0f, true));
    g.drawText ("HARMONICS OF THESE SETTINGS", title, juce::Justification::centredLeft);
    if (! result.valid)
    {
        g.setColour (c::textMuted);
        g.setFont (font (12.0f));
        g.drawText ("Measuring...", r, juce::Justification::centred);
        return;
    }
    if (showMap)
    {
        paintMap (g, r);
        return;
    }
    const auto& m = showWithout ? result.withoutZhia : result.withZhia;
    const auto& other = showWithout ? result.withZhia : result.withoutZhia;
    auto text = r.removeFromBottom (78.0f);
    auto bars = r.reduced (0.0f, 4.0f);
    const float w = bars.getWidth() / 9.0f;
    auto dbToY = [bars] (float db) { return juce::jmap (juce::jlimit (-100.0f, 0.0f, db), -100.0f, 0.0f, bars.getBottom() - 12.0f, bars.getY()); };
    g.setFont (font (10.0f));
    for (int k = 2; k <= 10; ++k)
    {
        const float db = m.harmonicDb[(std::size_t) k];
        auto col = juce::Rectangle<float> (bars.getX() + (float) (k - 2) * w, bars.getY(), w, bars.getHeight());
        const auto bar = col.reduced (w * 0.18f, 0.0f).withTop (dbToY (db)).withBottom (bars.getBottom() - 12.0f);
        g.setColour ((k % 2 == 0 ? c::saturator : c::distortion).withAlpha (db > -100.0f ? 0.85f : 0.2f));
        g.fillRect (bar);
        if (result.zhiaMatters)
        {
            // The other variant as a thin marker, so the effect of ZHIA is visible at a glance.
            g.setColour (c::textPrimary.withAlpha (0.7f));
            g.fillRect (col.reduced (w * 0.12f, 0.0f).withY (dbToY (other.harmonicDb[(std::size_t) k]) - 1.0f).withHeight (2.0f));
        }
        g.setColour (c::textMuted);
        g.drawText ("H" + juce::String (k), col.removeFromBottom (12.0f), juce::Justification::centred);
    }
    g.setColour (c::panelEdge);
    for (float db : { -20.0f, -40.0f, -60.0f, -80.0f })
        g.drawHorizontalLine ((int) dbToY (db), bars.getX(), bars.getRight());

    g.setFont (font (11.5f));
    g.setColour (c::textPrimary);
    const double fs = result.sampleRate > 0.0 ? result.sampleRate : 48000.0;
    juce::StringArray lines;
    lines.add ("Tone " + juce::String (m.toneHz / 1000.0f, 2) + " kHz at -12 dBFS -> " + fmtDb (m.fundamentalDb) + " dBFS");
    juce::String thd = "THD " + fmtDb (m.thdDb) + " dB";
    if (result.zhiaMatters)
        thd << " (" << (showWithout ? "with ZHIA " : "no ZHIA ") << fmtDb (other.thdDb) << ")";
    lines.add (thd + "   Inharm. " + fmtDb (m.inharmonicDb) + " dB");
    lines.add ("IMD (60 Hz + 7 kHz) " + fmtDb (m.imdDb) + " dB");
    lines.add ("Alias + noise (5 kHz tone) " + fmtDb (m.aliasDb) + " dB");
    lines.add ("Latency " + juce::String (result.latency) + " samples (" + juce::String (1000.0 * result.latency / fs, 2) + " ms)");
    for (int i = 0; i < lines.size(); ++i)
        g.drawText (lines[i], text.removeFromTop (15.0f), juce::Justification::centredLeft);
}

//==================================================================================================
void RoutingGraph::setState (const State& s)
{
    state = s;
    repaint();
}

juce::Rectangle<float> RoutingGraph::nodeBounds (int module) const { return nodes[(std::size_t) module]; }

void RoutingGraph::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();
    drawPanel (g, bounds, 6.0f);
    auto r = bounds.reduced (12.0f, 8.0f);
    g.setFont (font (11.0f, true));
    g.setColour (c::textSecondary);
    juce::String title = "ROUTING  -  ";
    title << (state.topology == dsp::Topology::Serial ? "SERIAL" : state.topology == dsp::Topology::Parallel ? "PARALLEL" : "SPLIT (A / B)");
    if (state.bands > 1)
        title << "  -  " << state.bands << " BANDS (each band runs this graph)";
    g.drawText (title, r.removeFromTop (14.0f), juce::Justification::centredLeft);
    r.removeFromTop (4.0f);

    const float ioW = 52.0f;
    auto inBox = r.removeFromLeft (ioW).withSizeKeepingCentre (ioW, 28.0f);
    auto outBox = r.removeFromRight (ioW).withSizeKeepingCentre (ioW, 28.0f);
    auto drawIo = [&] (juce::Rectangle<float> b, const juce::String& t) {
        g.setColour (c::panelRaised);
        g.fillRoundedRectangle (b, 5.0f);
        g.setColour (c::panelEdge);
        g.drawRoundedRectangle (b, 5.0f, 1.0f);
        g.setColour (c::textSecondary);
        g.drawText (t, b, juce::Justification::centred);
    };
    drawIo (inBox, "IN");
    drawIo (outBox, "OUT");
    r.reduce (14.0f, 0.0f);

    auto drawNode = [&] (int m, juce::Rectangle<float> b) {
        nodes[(std::size_t) m] = b;
        const auto col = moduleColour (m);
        const bool on = state.enabled[(std::size_t) m];
        g.setColour (on ? col.withAlpha (state.bypassed[(std::size_t) m] ? 0.25f : 0.55f) : c::panelRaised);
        g.fillRoundedRectangle (b, 6.0f);
        g.setColour (state.selected == m ? c::textPrimary : (on ? col : c::panelEdge));
        g.drawRoundedRectangle (b, 6.0f, state.selected == m ? 2.0f : 1.0f);
        g.setColour (on ? c::textPrimary : c::textMuted);
        g.setFont (font (11.5f, true));
        auto t = b.reduced (4.0f, 2.0f);
        g.drawText (juce::String (dsp::moduleName ((dsp::ModuleId) m)).toUpperCase(), t.removeFromTop (t.getHeight() * 0.55f),
                    juce::Justification::centred);
        g.setFont (font (10.0f));
        const float act = state.activityDb[(std::size_t) m];
        juce::String sub = ! on ? "OFF"
                                : (state.bypassed[(std::size_t) m] ? "BYPASS"
                                                                   : (act >= 0.0f ? "+" : "") + juce::String (act, 1) + " dB");
        g.drawText (sub, t, juce::Justification::centred);
    };
    auto arrow = [&] (juce::Point<float> a, juce::Point<float> b) {
        g.setColour (c::metalDark);
        juce::Path p;
        p.addArrow ({ a, b }, 1.4f, 7.0f, 6.0f);
        g.fillPath (p);
    };

    const float nodeH = 34.0f;
    if (state.topology == dsp::Topology::Serial)
    {
        const float gap = 14.0f;
        const float w = (r.getWidth() - gap * 3.0f) / 4.0f;
        auto prev = inBox.getCentre().withX (inBox.getRight());
        for (int k = 0; k < dsp::kNumModules; ++k)
        {
            const int m = (int) state.order[(std::size_t) k];
            auto b = juce::Rectangle<float> (r.getX() + (float) k * (w + gap), r.getCentreY() - nodeH * 0.5f, w, nodeH);
            arrow (prev, b.getCentre().withX (b.getX()));
            drawNode (m, b);
            prev = b.getCentre().withX (b.getRight());
        }
        arrow (prev, outBox.getCentre().withX (outBox.getX()));
    }
    else if (state.topology == dsp::Topology::Parallel)
    {
        const float h = (r.getHeight() - 6.0f) / 4.0f;
        const float w = juce::jmin (180.0f, r.getWidth() * 0.5f);
        for (int k = 0; k < dsp::kNumModules; ++k)
        {
            const int m = (int) state.order[(std::size_t) k];
            auto b = juce::Rectangle<float> (r.getCentreX() - w * 0.5f, r.getY() + (float) k * (h + 2.0f), w, h);
            arrow (inBox.getCentre().withX (inBox.getRight()), b.getCentre().withX (b.getX()));
            arrow (b.getCentre().withX (b.getRight()), outBox.getCentre().withX (outBox.getX()));
            drawNode (m, b);
        }
    }
    else
    {
        // Two lanes: modules in order within each lane.
        for (int lane = 0; lane < 2; ++lane)
        {
            auto row = juce::Rectangle<float> (r.getX(), r.getY() + (float) lane * r.getHeight() * 0.5f, r.getWidth(), r.getHeight() * 0.5f);
            std::vector<int> mods;
            for (auto m : state.order)
                if (state.lanes[(std::size_t) m] == lane)
                    mods.push_back ((int) m);
            g.setColour (c::textMuted);
            g.setFont (font (10.0f, true));
            g.drawText (lane == 0 ? "A" : "B", row.removeFromLeft (14.0f), juce::Justification::centred);
            const float gap = 12.0f;
            const int n = juce::jmax (1, (int) mods.size());
            const float w = juce::jmin (150.0f, (row.getWidth() - gap * (float) (n - 1)) / (float) n);
            auto prev = inBox.getCentre().withX (inBox.getRight());
            float x = row.getX();
            for (int m : mods)
            {
                auto b = juce::Rectangle<float> (x, row.getCentreY() - nodeH * 0.45f, w, nodeH * 0.9f);
                arrow (prev, b.getCentre().withX (b.getX()));
                drawNode (m, b);
                prev = b.getCentre().withX (b.getRight());
                x += w + gap;
            }
            arrow (prev, outBox.getCentre().withX (outBox.getX()));
        }
    }
    if (dragging && dragModule >= 0)
    {
        // Drop marker: where the dragged module will land.
        const int target = dropIndex (dragPos.x, dragModule);
        float x = r.getX();
        int k = 0;
        for (auto id : state.order)
        {
            if ((int) id == dragModule)
                continue;
            if (k == target)
                break;
            x = nodes[(std::size_t) id].getRight() + 4.0f;
            ++k;
        }
        g.setColour (c::highlight);
        g.fillRect (juce::Rectangle<float> (x - 1.5f, r.getY(), 3.0f, r.getHeight()));
        g.setColour (moduleColour (dragModule).withAlpha (0.6f));
        g.fillRoundedRectangle (juce::Rectangle<float> (70.0f, 22.0f).withCentre (dragPos), 4.0f);
        g.setColour (c::textPrimary);
        g.setFont (font (10.0f, true));
        g.drawText (dsp::moduleName ((dsp::ModuleId) dragModule), juce::Rectangle<float> (70.0f, 22.0f).withCentre (dragPos), juce::Justification::centred);
    }
}

int RoutingGraph::dropIndex (float x, int module) const
{
    // Position among the other modules (by their centres, in the current order).
    int index = 0;
    for (auto id : state.order)
        if ((int) id != module && nodes[(std::size_t) id].getCentreX() < x)
            ++index;
    return index;
}

void RoutingGraph::mouseDown (const juce::MouseEvent& e)
{
    dragModule = -1;
    dragging = false;
    for (int m = 0; m < dsp::kNumModules; ++m)
        if (nodes[(std::size_t) m].contains (e.position))
            dragModule = m;
}

void RoutingGraph::mouseDrag (const juce::MouseEvent& e)
{
    if (dragModule < 0 || state.topology == dsp::Topology::Parallel)
        return;
    if (! dragging && e.getDistanceFromDragStart() > 6)
        dragging = true;
    dragPos = e.position;
    if (dragging)
        repaint();
}

void RoutingGraph::mouseUp (const juce::MouseEvent& e)
{
    if (dragging && dragModule >= 0)
    {
        const bool twoLanes = state.topology == dsp::Topology::Split || state.topology == dsp::Topology::SendReturn;
        const int lane = twoLanes ? (e.position.y > getHeight() * 0.5f ? 1 : 0) : state.lanes[(std::size_t) dragModule];
        if (onMove)
            onMove (dragModule, dropIndex (e.position.x, dragModule), lane);
    }
    else
    {
        for (int m = 0; m < dsp::kNumModules; ++m)
            if (nodes[(std::size_t) m].contains (e.position) && onSelect)
                onSelect (m);
    }
    dragging = false;
    dragModule = -1;
    repaint();
}

bool RoutingGraph::keyPressed (const juce::KeyPress& key)
{
    // Left / Right select the neighbour in the chain; with Ctrl they move the selected module;
    // L switches its lane.
    int pos = 0;
    for (int k = 0; k < dsp::kNumModules; ++k)
        if ((int) state.order[(std::size_t) k] == state.selected)
            pos = k;
    const int dir = key.getKeyCode() == juce::KeyPress::leftKey ? -1 : (key.getKeyCode() == juce::KeyPress::rightKey ? 1 : 0);
    if (dir != 0)
    {
        const int next = juce::jlimit (0, dsp::kNumModules - 1, pos + dir);
        if (key.getModifiers().isCommandDown())
        {
            if (onMove && next != pos)
                onMove (state.selected, next, state.lanes[(std::size_t) state.selected]);
        }
        else if (onSelect)
            onSelect ((int) state.order[(std::size_t) next]);
        return true;
    }
    if (juce::CharacterFunctions::toLowerCase (key.getTextCharacter()) == 'l' && onMove)
    {
        onMove (state.selected, pos, 1 - state.lanes[(std::size_t) state.selected]);
        return true;
    }
    return false;
}

//==================================================================================================
void ZhiaStatusView::setState (const State& s)
{
    state = s;
    repaint();
}

void ZhiaStatusView::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();
    drawPanel (g, bounds, 6.0f);
    auto r = bounds.reduced (10.0f, 8.0f);
    g.setColour (c::zhia);
    g.setFont (font (12.0f, true));
    g.drawText ("ZHIA STATUS", r.removeFromTop (16.0f), juce::Justification::centredLeft);

    // Region bars.
    auto bars = r.removeFromRight (juce::jmin (200.0f, r.getWidth() * 0.4f));
    static const char* names[4] = { "<250", "250-2k", "2-6k", ">6k" };
    const float w = bars.getWidth() / 4.0f;
    for (int k = 0; k < 4; ++k)
    {
        auto col = juce::Rectangle<float> (bars.getX() + (float) k * w, bars.getY(), w, bars.getHeight()).reduced (4.0f, 0.0f);
        auto label = col.removeFromBottom (12.0f);
        g.setColour (c::panelRaised);
        g.fillRect (col);
        const float ex = juce::jlimit (-24.0f, 24.0f, state.excessDb[(std::size_t) k]);
        const float y0 = col.getCentreY();
        const float y = juce::jmap (ex, -24.0f, 24.0f, col.getBottom(), col.getY());
        g.setColour ((ex > 0.0f ? c::distortion : c::saturator).withAlpha (0.8f));
        g.fillRect (juce::Rectangle<float>::leftTopRightBottom (col.getX(), juce::jmin (y, y0), col.getRight(), juce::jmax (y, y0)));
        if (state.gainDb[(std::size_t) k] < -0.05f)
        {
            g.setColour (c::textPrimary);
            g.drawText (juce::String (state.gainDb[(std::size_t) k], 1), col.removeFromTop (12.0f), juce::Justification::centred);
        }
        g.setColour (c::textMuted);
        g.setFont (font (9.5f));
        g.drawText (names[k], label, juce::Justification::centred);
    }

    // Plain-language status.
    juce::StringArray lines;
    const bool acts = state.mode == dsp::IntelligenceMode::Adaptive || state.mode == dsp::IntelligenceMode::Conservative
                      || state.mode == dsp::IntelligenceMode::Creative;
    static const char* modeNames[] = { "Manual: no automatic change", "Assisted: measuring and reporting only",
                                       "Adaptive", "Conservative (tighter limits)", "Creative (wider limits)" };
    lines.add (juce::String ("Mode: ") + modeNames[juce::jlimit (0, 4, (int) state.mode)]);
    lines.add ("Generated: " + fmtDb (state.harmonicRatioDb) + " dB vs linear reference (200 ms)");
    if (state.budgetOn)
    {
        if (acts && (state.budgetReductionDb > 0.05f || state.budgetTrimDb < -0.05f))
        {
            static const char* const profiles[] = { "flat", "presence", "harshness", "low end", "air" };
            juce::String line = "Budget " + juce::String (state.budgetDb, 1) + " dB (" + profiles[juce::jlimit (0, 4, (int) state.budgetProfile)]
                                + " " + fmtDb (state.budgetRatioDb) + "): drive -" + juce::String (state.budgetReductionDb, 1) + " dB";
            if (state.budgetTrimDb < -0.05f)
                line << ", trim " << juce::String (state.budgetTrimDb, 1) << " dB";
            lines.add (line);
        }
        else
            lines.add ("Budget " + juce::String (state.budgetDb, 1) + " dB: at " + fmtDb (state.budgetRatioDb) + " dB"
                       + (acts ? ", within" : ", not acting in this mode"));
    }
    if (state.conflict != dsp::ConflictMode::Off)
    {
        int worst = 0;
        for (int k = 1; k < 4; ++k)
            if (state.excessDb[(std::size_t) k] > state.excessDb[(std::size_t) worst])
                worst = k;
        const float ex = state.excessDb[(std::size_t) worst];
        juce::String line = "Conflict: " + juce::String (names[worst]) + " Hz " + (ex >= 0.0f ? "+" : "") + juce::String (ex, 1) + " dB vs threshold";
        if (state.gainDb[(std::size_t) worst] < -0.05f)
            line << ", trim " << juce::String (state.gainDb[(std::size_t) worst], 1) << " dB";
        lines.add (line);
    }
    {
        juce::StringArray parts; // one line for both
        if (state.transient != dsp::TransientMode::Off)
        {
            static const char* tn[] = { "Off", "Preserve", "Balanced", "Punch", "Aggressive", "Destroy" };
            parts.add (juce::String ("Transient integrity: ") + tn[juce::jlimit (0, 5, (int) state.transient)]);
        }
        if (state.exciterOn)
            parts.add ("Exciter adaptive: " + juce::String (juce::roundToInt (100.0f * state.exciterAdaptive)) + " %");
        if (! parts.isEmpty())
            lines.add (parts.joinIntoString ("   "));
    }
    {
        static const char* const sources[] = { "Vocal", "Drums", "Bass", "Instrument", "Mix" };
        juce::String line = state.source >= 0 && state.source < 5
                                ? juce::String ("Source: ") + sources[state.source] + " (" + juce::String (juce::roundToInt (100.0f * state.sourceConfidence)) + " %)"
                                : juce::String ("Source: listening...");
        if (state.maskingOn && state.maskedShare >= 0.0f)
            line << "   Masked: " << juce::roundToInt (100.0f * state.maskedShare) << " % of the generated energy";
        lines.add (line);
    }
    if (state.chordsOn)
    {
        // Notes by stream, lowest first: "C3 G3 | E4".
        juce::StringArray streams;
        for (int k = 0; k < dsp::ChordSplitter::kStreams; ++k)
        {
            std::vector<float> f;
            for (const auto& n : state.chord)
                if (n.stream == k)
                    f.push_back (n.hz);
            std::sort (f.begin(), f.end());
            juce::StringArray notes;
            for (float hz : f)
            {
                static const char* const letters[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
                const int midi = juce::roundToInt (69.0f + 12.0f * std::log2 (hz / 440.0f));
                notes.add (juce::String (letters[((midi % 12) + 12) % 12]) + juce::String (midi / 12 - 1));
            }
            if (! notes.isEmpty())
                streams.add (notes.joinIntoString (" "));
        }
        lines.add ("Clean Chords: " + (streams.isEmpty() ? juce::String ("listening...") : streams.joinIntoString ("  |  "))
                   + (streams.size() > 1 ? "   " + juce::String (juce::roundToInt (100.0f * state.chordTrust)) + " %" : juce::String()));
    }
    g.setColour (c::textPrimary);
    // As many lines as there are: they share the height (at most 15 px each).
    const float lineH = juce::jmin (15.0f, r.getHeight() / (float) juce::jmax (1, lines.size()));
    g.setFont (font (juce::jmin (11.5f, lineH * 0.8f)));
    for (const auto& l : lines)
        g.drawText (l, r.removeFromTop (lineH), juce::Justification::centredLeft);
}

//==================================================================================================
void ReadoutStrip::setState (const State& s)
{
    state = s;
    repaint();
}

void ReadoutStrip::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    drawPanel (g, r, 5.0f);
    r.reduce (10.0f, 0.0f);
    juce::StringArray items;
    items.add ("IN " + fmtDb (state.inLufs) + " LUFS");
    items.add ("OUT " + fmtDb (state.outLufs) + " LUFS");
    items.add ("LUFS-I " + fmtDb (state.inLufsI) + " > " + fmtDb (state.outLufsI));
    items.add ("TP " + fmtDb (state.outTruePeakDb) + " dBTP");
    items.add ("CREST " + juce::String (state.crestIn, 1) + " > " + juce::String (state.crestOut, 1) + " dB");
    items.add ("CORR " + juce::String (state.correlation, 2));
    items.add ("GENERATED " + fmtDb (state.harmonicRatioDb) + " dB");
    if (state.budgetReductionDb > 0.05f)
        items.add ("BUDGET -" + juce::String (state.budgetReductionDb, 1) + " dB");
    if (state.autoGainOn)
        items.add ("AUTO GAIN " + juce::String (state.autoGainDb, 1) + " dB");
    items.add ("CENTROID " + juce::String (juce::roundToInt (state.centroidHz)) + " Hz");
    items.add ("LATENCY " + juce::String (state.latency) + " smp (" + juce::String (1000.0 * state.latency / std::max (1.0, state.sampleRate), 1) + " ms)");
    g.setFont (font (items.size() > 9 ? 10.5f : 11.5f, true));
    const float w = r.getWidth() / (float) items.size();
    for (int i = 0; i < items.size(); ++i)
    {
        g.setColour (items[i].startsWith ("GENERATED") ? c::generated
                                                       : (items[i].startsWith ("TP") && state.outTruePeakDb > -0.1f ? c::meterHigh : c::textSecondary));
        g.drawFittedText (items[i], r.removeFromLeft (w).toNearestInt(), juce::Justification::centred, 1);
    }
}

} // namespace zygote::distort::ui
