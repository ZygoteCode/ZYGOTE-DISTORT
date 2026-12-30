#pragma once

namespace zygote::distort::dsp
{
/** One sample of the resonator bank of ChordSplitter. count is a multiple of four, every array is
    aligned to 32 bytes. Rotates every state, takes the error of their sum from `in`, corrects the
    states with it, adds e Im z to the phase detectors and sums the partials of the second and third
    streams. Returns the error. */
using ResonatorKernel = double (*) (double* re, double* im, const double* cosw, const double* sinw, const double* gain, double* lock,
                                    const double* maskSecond, const double* maskThird, int count, double in, double& second, double& third) noexcept;

/** The fastest kernel this processor runs. The SSE2 and AVX2 versions do the same operations in the
    same order (no fused multiply-add): the result is identical to the bit. */
ResonatorKernel resonatorKernel() noexcept;
ResonatorKernel resonatorKernelSse2() noexcept;
ResonatorKernel resonatorKernelAvx2() noexcept; // nullptr when not available

} // namespace zygote::distort::dsp
