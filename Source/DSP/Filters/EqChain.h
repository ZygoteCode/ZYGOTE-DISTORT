#pragma once

#include "DSP/Engine/EngineParams.h"
#include "DSP/Filters/Svf.h"

#include <cstring>

namespace zygote::distort::dsp
{
/** Parametric equaliser of one channel (pre-distortion and post-distortion EQ): high-pass and
    low-pass (12/24/48 dB/octave Butterworth), low shelf, two bells, high shelf and tilt, all TPT
    state-variable sections (modulation-safe). Coefficients are recomputed only when the
    parameters change. With the EQ disabled or flat, the output equals the input exactly. */
class EqChain
{
public:
    void prepare (double sampleRate) noexcept
    {
        fs = sampleRate;
        configure (params, true);
        reset();
    }

    void reset() noexcept
    {
        hp.reset(); lp.reset(); lowShelf.reset(); bell1.reset(); bell2.reset(); highShelf.reset(); tilt.reset();
    }

    void configure (const EqParams& p, bool force = false) noexcept
    {
        if (! force && std::memcmp (&p, &params, sizeof (EqParams)) == 0)
            return;
        params = p;
        static constexpr int orders[4] = { 0, 2, 4, 8 };
        hpOn = p.enabled && p.hpSlope > 0;
        lpOn = p.enabled && p.lpSlope > 0;
        if (hpOn)
            hp.setup (true, orders[std::clamp (p.hpSlope, 0, 3)], std::clamp (p.hpHz, 10.0, 0.45 * fs), fs);
        if (lpOn)
            lp.setup (false, orders[std::clamp (p.lpSlope, 0, 3)], std::clamp (p.lpHz, 20.0, 0.45 * fs), fs);
        auto gainOn = [&] (double db) { return p.enabled && std::abs (db) > 1.0e-4; };
        lsOn = gainOn (p.lowShelfDb);
        b1On = gainOn (p.bell1Db);
        b2On = gainOn (p.bell2Db);
        hsOn = gainOn (p.highShelfDb);
        tiltOn = gainOn (p.tiltDb);
        lowShelf.setup (FilterType::LowShelf, std::clamp (p.lowShelfHz, 20.0, 0.45 * fs), 0.7, p.lowShelfDb, fs);
        bell1.setup (FilterType::Bell, std::clamp (p.bell1Hz, 20.0, 0.45 * fs), std::clamp (p.bell1Q, 0.1, 18.0), p.bell1Db, fs);
        bell2.setup (FilterType::Bell, std::clamp (p.bell2Hz, 20.0, 0.45 * fs), std::clamp (p.bell2Q, 0.1, 18.0), p.bell2Db, fs);
        highShelf.setup (FilterType::HighShelf, std::clamp (p.highShelfHz, 200.0, 0.45 * fs), 0.7, p.highShelfDb, fs);
        tilt.setup (1000.0, p.tiltDb, fs);
        active = hpOn || lpOn || lsOn || b1On || b2On || hsOn || tiltOn;
    }

    double process (double x) noexcept
    {
        if (! active)
            return x;
        if (hpOn) x = hp.process (x);
        if (lpOn) x = lp.process (x);
        if (lsOn) x = lowShelf.process (x);
        if (b1On) x = bell1.process (x);
        if (b2On) x = bell2.process (x);
        if (hsOn) x = highShelf.process (x);
        if (tiltOn) x = tilt.process (x);
        return x;
    }

    [[nodiscard]] bool isActive() const noexcept { return active; }

private:
    double fs = 48000.0;
    EqParams params {};
    ButterworthFilter hp, lp;
    Svf lowShelf, bell1, bell2, highShelf;
    TiltFilter tilt;
    bool hpOn = false, lpOn = false, lsOn = false, b1On = false, b2On = false, hsOn = false, tiltOn = false, active = false;
};

} // namespace zygote::distort::dsp
