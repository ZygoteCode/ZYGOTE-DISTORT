#pragma once

#include "DSP/Core/MathUtils.h"

namespace zygote::distort::dsp
{
/** One-pole coefficient for time constant tau (seconds): a = exp(-1 / (tau fs)); the step
    response reaches 63.2 % after tau. tau <= 0 means instantaneous (a = 0). */
[[nodiscard]] inline double onePoleCoefficient (double tauSeconds, double sampleRate) noexcept
{
    if (! (tauSeconds > 0.0) || ! (sampleRate > 0.0))
        return 0.0;
    return std::exp (-1.0 / (tauSeconds * sampleRate));
}

/** y[n] = u[n] + a (y[n-1] - u[n]): unity DC gain, output between previous output and input. */
class OnePole
{
public:
    void setTimeConstant (double tauSeconds, double sampleRate) noexcept { a = onePoleCoefficient (tauSeconds, sampleRate); }
    void setCoefficient (double coefficient) noexcept { a = coefficient; }
    void reset (double value = 0.0) noexcept { y = value; }
    double process (double u) noexcept { return y = u + a * (y - u); }
    [[nodiscard]] double value() const noexcept { return y; }

private:
    double a = 0.0, y = 0.0;
};

/** Attack/release envelope follower on a non-negative detector signal. */
class EnvelopeFollower
{
public:
    void setTimes (double attackS, double releaseS, double sampleRate) noexcept
    {
        aA = onePoleCoefficient (attackS, sampleRate);
        aR = onePoleCoefficient (releaseS, sampleRate);
    }
    void reset (double value = 0.0) noexcept { y = value; }
    double process (double u) noexcept
    {
        const double a = (u > y) ? aA : aR;
        return y = u + a * (y - u);
    }
    [[nodiscard]] double value() const noexcept { return y; }

private:
    double aA = 0.0, aR = 0.0, y = 0.0;
};

/** Parameter smoother: exponential approach to the target that lands exactly on it (|delta| <
    1e-9), so "off" values become bit-exact again after a transition. */
struct SmoothedValue
{
    double current = 0.0, target = 0.0, a = 0.0;

    void setTimeConstant (double tauSeconds, double rate) noexcept { a = onePoleCoefficient (tauSeconds, rate); }
    void snap() noexcept { current = target; }
    double step() noexcept
    {
        current = target + a * (current - target);
        if (std::abs (current - target) < 1.0e-9)
            current = target;
        return current;
    }
    [[nodiscard]] bool settled() const noexcept { return current == target; }
};

} // namespace zygote::distort::dsp
