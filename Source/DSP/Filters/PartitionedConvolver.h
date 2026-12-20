#pragma once

#include "DSP/Core/Fft.h"

#include <vector>

namespace zygote::distort::dsp
{
/** Uniformly partitioned overlap-save convolution (one input, up to K filters sharing the input
    spectra): blocks of B = 32 samples, FFT size 64, P = ceil(taps / B) partitions per filter.
    Latency: exactly B samples (the output of a block is computed when the block is complete).
    Blocks start at the convolver's own position counter, which is reset with reset(): when the
    caller resets it on a 32-sample boundary of its stream, the output is independent of how the
    stream is partitioned. Per block: one forward FFT, then per filter P complex multiply-adds of
    33 bins (split re/im arrays, vectorised by the compiler) and one inverse FFT.
    prepare() allocates; setFilter() does not (taps <= maxTaps). */
class PartitionedConvolver
{
public:
    static constexpr int kBlock = 32;
    static constexpr int kFftSize = 2 * kBlock;
    static constexpr int kBins = kBlock + 1;

    void prepare (int maxTaps, int maxFilters);
    void reset() noexcept;

    /** Replaces filter `index` (taps beyond maxTaps are ignored). */
    void setFilter (int index, const double* taps, int numTaps) noexcept;
    void setNumFilters (int count) noexcept;
    [[nodiscard]] int numFilters() const noexcept { return filters; }

    /** One input sample; out[f] receives filter f's output, kBlock samples late. */
    void process (double x, double* out) noexcept
    {
        input[(std::size_t) pos] = x;
        for (int f = 0; f < filters; ++f)
            out[f] = output[(std::size_t) (f * kBlock + pos)];
        if (++pos == kBlock)
        {
            computeBlock();
            pos = 0;
        }
    }

    /** True at a block boundary (the next process() call starts a new block). */
    [[nodiscard]] bool atBlockStart() const noexcept { return pos == 0; }
    [[nodiscard]] static constexpr int latency() noexcept { return kBlock; }

private:
    void computeBlock() noexcept;

    Fft fft;
    int maxParts = 0, maxFilters = 0, filters = 0, pos = 0, current = 0;
    std::vector<int> parts;                       // partitions per filter
    std::vector<double> input, previous, frame, output, timeScratch;
    std::vector<double> fdlRe, fdlIm;             // [maxParts][kBins] input spectra (ring)
    std::vector<double> hRe, hIm;                 // [maxFilters][maxParts][kBins]
    std::vector<double> accRe, accIm;
    std::vector<Fft::Complex> spec, scratch;
};

} // namespace zygote::distort::dsp
