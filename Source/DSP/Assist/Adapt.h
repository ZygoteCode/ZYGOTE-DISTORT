#pragma once

#include "DSP/Assist/Probe.h"

#include <functional>

namespace zygote::distort::dsp::assist
{
/** Finds v in [lo, hi] with f(v) = target for a function that grows with v most of the time (level
    generated against drive): secant steps inside a bracket, at most `evaluations` calls. Returns
    the best value seen; plateaus and dips only cost accuracy. f returns NaN to stop. maxStep limits
    the steps taken before the target is bracketed (at most half the range). */
struct Solution
{
    double value = 0.0, reached = 0.0;
    int evaluations = 0;
    bool ok = false;
};
Solution solveLevel (const std::function<double (double)>& f, double lo, double hi, double start, double target, double tolerance, int evaluations,
                     double maxStep = 1.0e9);

/** ADAPT (docs/DSP_MATHEMATICS.md 12): the preset distorts the user's sound as much as it distorted
    the material it was made on. Two numbers: the gain into the chain (its inverse follows the
    chain, so the linear part stays what it was) at which the generated level is the preset's own,
    and the output trim that keeps the loudness of the input. Both are measured with the engine. */
struct AdaptResult
{
    bool ok = false;
    double adaptDb = 0.0, trimDb = 0.0;
    double generatedDb = -120.0; // reached
    int renders = 0;
};
/** targetDb: calibration.generatedDb of the preset (its setting without ADAPT). */
AdaptResult solveAdapt (Probe& probe, const Setting& setting, const Excerpt& x, double targetDb, const std::atomic<bool>* cancel = nullptr);

/** First guess without rendering: the gain that brings the signal to the loudness the factory
    presets were calibrated at. */
double guessAdaptDb (double inputLufs) noexcept;
inline constexpr double kCalibrationLufs = -20.0;

/** The most energetic stretch of at most `seconds` (start sample, length). */
struct Range
{
    int start = 0, length = 0;
};
Range loudestStretch (const Excerpt& x, double seconds);

} // namespace zygote::distort::dsp::assist
