#include "UI/Meters.h"

namespace zygote::distort::ui
{
namespace
{
    constexpr float kLevelMinDb = -60.0f, kLevelMaxDb = 6.0f, kGrMaxDb = 24.0f;
    constexpr float kFallDbPerSecond = 24.0f, kHoldSeconds = 1.5f;
} // namespace

//==================================================================================================
LevelMeter::LevelMeter (const juce::String& t, Kind k) : title (t), kind (k)
{
    setTitle (t);
    setDescription (k == Kind::Level ? "Peak level meter in dBFS" : "Total gain reduction meter in dB");
    setInterceptsMouseClicks (false, false);
}

void LevelMeter::push (float left, float right, int numChannels, float dt)
{
    channels = juce::jlimit (1, 2, numChannels);
    for (int c = 0; c < 2; ++c)
    {
        const float target = (kind == Kind::Level) ? gainToDb (c == 0 ? left : right) : (c == 0 ? left : 0.0f);
        float& d = display[(std::size_t) c];
        if (kind == Kind::Level)
            d = (target > d) ? target : juce::jmax (target, d - kFallDbPerSecond * dt);
        else
            d = (target > d) ? target : juce::jmax (target, d - kFallDbPerSecond * dt);
        float& h = hold[(std::size_t) c];
        float& ht = holdTimer[(std::size_t) c];
        if (d >= h)
        {
            h = d;
            ht = kHoldSeconds;
        }
        else if ((ht -= dt) <= 0.0f)
        {
            h = juce::jmax (d, h - kFallDbPerSecond * dt);
        }
    }
    repaint();
}

float LevelMeter::dbToY (float db, juce::Rectangle<float> r) const
{
    if (kind == Kind::Level)
        return juce::jmap (juce::jlimit (kLevelMinDb, kLevelMaxDb, db), kLevelMinDb, kLevelMaxDb, r.getBottom(), r.getY());
    return juce::jmap (juce::jlimit (0.0f, kGrMaxDb, db), 0.0f, kGrMaxDb, r.getY(), r.getBottom());
}

void LevelMeter::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    g.setColour (colours::textSecondary);
    g.setFont (font (12.0f, true));
    g.drawText (title, r.removeFromTop (18.0f), juce::Justification::centred);

    auto scale = r.removeFromLeft (24.0f);
    auto bars = r.reduced (2.0f, 4.0f);
    drawPanel (g, bars.expanded (2.0f, 4.0f), 4.0f);

    // Scale ticks.
    g.setFont (font (10.0f));
    const float ticksLevel[] = { 6, 0, -6, -12, -18, -24, -36, -48, -60 };
    const float ticksGr[] = { 0, 3, 6, 9, 12, 18, 24 };
    auto drawTick = [&] (float db) {
        const float y = dbToY (db, bars);
        g.setColour (colours::panelEdge);
        g.drawHorizontalLine ((int) y, bars.getX(), bars.getRight());
        g.setColour (colours::textMuted);
        g.drawText (juce::String ((int) db), scale.withY (y - 6.0f).withHeight (12.0f), juce::Justification::centredRight);
    };
    if (kind == Kind::Level)
        for (float t : ticksLevel) drawTick (t);
    else
        for (float t : ticksGr) drawTick (t);

    const int n = (kind == Kind::Level) ? channels : 1;
    const float gap = 3.0f;
    const float w = (bars.getWidth() - gap * (float) (n - 1)) / (float) n;
    for (int c = 0; c < n; ++c)
    {
        auto bar = juce::Rectangle<float> (bars.getX() + (float) c * (w + gap), bars.getY(), w, bars.getHeight());
        if (kind == Kind::Level)
        {
            const float y = dbToY (display[(std::size_t) c], bar);
            juce::ColourGradient grad (colours::meterHigh, bar.getX(), dbToY (0.0f, bar), colours::meterLow, bar.getX(),
                                       bar.getBottom(), false);
            grad.addColour (0.25, colours::meterMid);
            g.setGradientFill (grad);
            g.fillRect (bar.withTop (y));
            g.setColour (colours::textPrimary.withAlpha (0.8f));
            g.fillRect (bar.withY (dbToY (hold[(std::size_t) c], bar) - 1.0f).withHeight (2.0f));
        }
        else
        {
            const float y = dbToY (display[0], bar);
            g.setColour (colours::driver.withAlpha (0.9f));
            g.fillRect (bar.withBottom (y));
            g.setColour (colours::textPrimary.withAlpha (0.8f));
            g.fillRect (bar.withY (dbToY (hold[0], bar) - 1.0f).withHeight (2.0f));
        }
    }
}

} // namespace zygote::distort::ui
