#pragma once

#include "DSP/Core/MathUtils.h"
#include "DSP/Filters/Svf.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace zygote::distort::dsp
{
/** Four-band dynamic equaliser. Each band: a band-pass detector at its frequency (stereo-linked:
    the louder channel drives both), a peak envelope with attack and release, and a bell whose
    gain follows the level above the threshold:
        amount = clamp((level - threshold) / 12 dB, 0, 1),   gain = range * amount
    (negative range: cuts what gets loud, e.g. harshness or resonances; positive: lifts it). The
    bells are updated once per 32-sample segment from the envelope at its start, so the output
    does not depend on the host block size; with every band off the output is the input. */
class DynamicEq
{
public:
    static constexpr int kBands = 4;

    struct Band
    {
        bool on = false;
        double hz = 1000.0, q = 1.0, rangeDb = -6.0, thresholdDb = -24.0, attackMs = 5.0, releaseMs = 120.0;
    };
    struct Settings
    {
        bool enabled = false;
        std::array<Band, kBands> band {};
    };

    void prepare (double sampleRate) noexcept
    {
        fs = sampleRate;
        reset();
    }

    void reset() noexcept
    {
        for (auto& b : state)
        {
            for (auto& d : b.detector)
                d.reset();
            for (auto& e : b.bell)
                e.reset();
            b.env = 0.0;
            b.gainDb = 0.0;
            b.appliedGain = 1.0e9;
            b.appliedHz = b.appliedQ = -1.0;
        }
    }

    void setSettings (const Settings& s) noexcept { settings = s; }

    [[nodiscard]] bool isActive() const noexcept
    {
        if (! settings.enabled)
            return false;
        for (const auto& b : settings.band)
            if (b.on)
                return true;
        return false;
    }

    /** Called at the start of every 32-sample segment: bells follow the envelopes. */
    void controlTick() noexcept
    {
        for (int k = 0; k < kBands; ++k)
        {
            const auto& p = settings.band[(std::size_t) k];
            auto& st = state[(std::size_t) k];
            const double hz = std::clamp (p.hz, 20.0, 0.45 * fs), q = std::clamp (p.q, 0.2, 12.0);
            if (hz != st.appliedHz || q != st.appliedQ)
            {
                st.appliedHz = hz;
                st.appliedQ = q;
                for (auto& d : st.detector)
                    d.setup (FilterType::BandPass, hz, q, 0.0, fs);
                st.appliedGain = 1.0e9;
            }
            st.att = std::exp (-1.0 / (std::max (0.1, p.attackMs) * 0.001 * fs));
            st.rel = std::exp (-1.0 / (std::max (1.0, p.releaseMs) * 0.001 * fs));
            const double levelDb = amplitudeToDb (st.env);
            const double amount = std::clamp ((levelDb - p.thresholdDb) / 12.0, 0.0, 1.0);
            st.gainDb = settings.enabled && p.on ? std::clamp (p.rangeDb, -24.0, 24.0) * amount : 0.0;
            if (std::abs (st.gainDb - st.appliedGain) > 0.01)
            {
                st.appliedGain = st.gainDb;
                for (auto& e : st.bell)
                    e.setup (std::abs (st.gainDb) < 1.0e-3 ? FilterType::Off : FilterType::Bell, hz, q, st.gainDb, fs);
            }
        }
    }

    /** One stereo (or mono) sample in place. */
    void process (double* x, int numChannels) noexcept
    {
        for (int k = 0; k < kBands; ++k)
        {
            const auto& p = settings.band[(std::size_t) k];
            if (! p.on)
                continue;
            auto& st = state[(std::size_t) k];
            double level = 0.0;
            for (int c = 0; c < numChannels; ++c)
                level = std::max (level, std::abs (st.detector[(std::size_t) c].process (x[c])));
            const double a = level > st.env ? st.att : st.rel;
            st.env = level + a * (st.env - level);
            for (int c = 0; c < numChannels; ++c)
                x[c] = st.bell[(std::size_t) c].process (x[c]);
        }
    }

    /** Current gain of band k (dB), for the display. */
    [[nodiscard]] double bandGainDb (int k) const noexcept { return state[(std::size_t) std::clamp (k, 0, kBands - 1)].gainDb; }

private:
    struct State
    {
        std::array<Svf, 2> detector {}, bell {};
        double env = 0.0, gainDb = 0.0, appliedGain = 1.0e9, appliedHz = -1.0, appliedQ = -1.0, att = 0.0, rel = 0.0;
    };
    double fs = 48000.0;
    Settings settings {};
    std::array<State, kBands> state {};
};

} // namespace zygote::distort::dsp
