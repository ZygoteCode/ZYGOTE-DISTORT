#include "UI/Views.h"

namespace zygote::distort::ui
{
namespace c = colours;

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
    setTitle ("Spectrum analyser");
    setDescription ("Input, output and generated-component spectra");
    setInterceptsMouseClicks (false, false);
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
    analyse (in, inDb);
    analyse (out, outDb);
    analyse (gen, genDb);
    repaint();
}

float SpectrumView::freqToX (float hz, juce::Rectangle<float> r) const
{
    const float t = std::log (juce::jlimit (20.0f, 20000.0f, hz) / 20.0f) / std::log (1000.0f);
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
    for (float hz : { 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f })
    {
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
            const float f0 = 20.0f * std::pow (1000.0f, (float) px / r.getWidth());
            const float f1 = 20.0f * std::pow (1000.0f, (float) (px + 2) / r.getWidth());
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
    curve (inDb, c::textMuted, 1.0f, false);
    curve (genDb, c::generated, 1.4f, true);
    curve (outDb, c::metalLight, 1.4f, false);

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
        setShowWithoutZhia (false);
    else if (toggleWithout.contains (e.position))
        setShowWithoutZhia (true);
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
        toggleWithout = t.removeFromRight (62.0f);
        t.removeFromRight (4.0f);
        toggleWith = t.removeFromRight (52.0f);
        auto drawToggle = [&] (juce::Rectangle<float> b, const juce::String& text, bool on) {
            g.setColour (on ? c::zhia.withAlpha (0.55f) : c::panelRaised);
            g.fillRoundedRectangle (b, 3.0f);
            g.setColour (on ? c::textPrimary : c::textMuted);
            g.drawText (text, b, juce::Justification::centred);
        };
        drawToggle (toggleWith, "ZHIA", ! showWithout);
        drawToggle (toggleWithout, "NO ZHIA", showWithout);
        title.removeFromRight (122.0f);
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
}

void RoutingGraph::mouseUp (const juce::MouseEvent& e)
{
    for (int m = 0; m < dsp::kNumModules; ++m)
        if (nodes[(std::size_t) m].contains (e.position) && onSelect)
            onSelect (m);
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
    if (state.transient != dsp::TransientMode::Off)
    {
        static const char* tn[] = { "Off", "Preserve", "Balanced", "Punch", "Aggressive", "Destroy" };
        lines.add (juce::String ("Transient integrity: ") + tn[juce::jlimit (0, 5, (int) state.transient)]);
    }
    if (state.exciterOn)
        lines.add ("Exciter adaptive excitation: " + juce::String (juce::roundToInt (100.0f * state.exciterAdaptive)) + " %");
    g.setColour (c::textPrimary);
    g.setFont (font (11.5f));
    for (const auto& l : lines)
        g.drawText (l, r.removeFromTop (15.0f), juce::Justification::centredLeft);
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
    items.add ("CREST " + juce::String (state.crestIn, 1) + " > " + juce::String (state.crestOut, 1) + " dB");
    items.add ("CORR " + juce::String (state.correlation, 2));
    items.add ("GENERATED " + fmtDb (state.harmonicRatioDb) + " dB");
    if (state.budgetReductionDb > 0.05f)
        items.add ("BUDGET -" + juce::String (state.budgetReductionDb, 1) + " dB");
    if (state.autoGainOn)
        items.add ("AUTO GAIN " + juce::String (state.autoGainDb, 1) + " dB");
    items.add ("CENTROID " + juce::String (juce::roundToInt (state.centroidHz)) + " Hz");
    items.add ("LATENCY " + juce::String (state.latency) + " smp (" + juce::String (1000.0 * state.latency / std::max (1.0, state.sampleRate), 1) + " ms)");
    g.setFont (font (11.5f, true));
    const float w = r.getWidth() / (float) items.size();
    for (int i = 0; i < items.size(); ++i)
    {
        g.setColour (i == 4 ? c::generated : c::textSecondary);
        g.drawFittedText (items[i], r.removeFromLeft (w).toNearestInt(), juce::Justification::centred, 1);
    }
}

} // namespace zygote::distort::ui
