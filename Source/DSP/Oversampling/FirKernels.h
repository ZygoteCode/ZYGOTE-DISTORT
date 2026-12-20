#pragma once

namespace zygote::distort::dsp::fir
{
/** Block FIR kernel of the oversampling stages:
        y[i] = sum_{k < len} taps[k] x[i + k],   i < n
    (correlation form: the taps are ordered oldest sample first). x must hold len + n + 15
    readable values (the tail may be anything). Outputs are vectorised across i (several outputs
    per register), so no horizontal sums are needed and every output is the same sequential
    sum over k whatever its position in the block: the result does not depend on how the stream
    is partitioned, and the processed path and its linear reference stay bit-identical.

    Two implementations: SSE2 (the x86-64 baseline; scalar elsewhere) and AVX2 + FMA, chosen at
    run time when the CPU and the OS support it. */
struct Kernels
{
    void (*firBlock) (const double* x, const double* taps, int len, double* y, int n) noexcept;
    const char* name;
};

const Kernels& sse2Kernels() noexcept;
/** The AVX2 + FMA kernels, or nullptr when this build or this CPU does not have them. */
const Kernels* avx2Kernels() noexcept;
/** The kernels used by the oversamplers (AVX2 when available). */
const Kernels& kernels() noexcept;

/** Extra readable values the kernels may touch past len + n (scratch buffers must have them). */
inline constexpr int kPadding = 16;

} // namespace zygote::distort::dsp::fir
