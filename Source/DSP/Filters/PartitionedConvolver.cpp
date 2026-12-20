#include "DSP/Filters/PartitionedConvolver.h"

#include <algorithm>

namespace zygote::distort::dsp
{
void PartitionedConvolver::prepare (int maxTaps, int maxFilterCount)
{
    fft.prepare (kFftSize);
    maxParts = std::max (1, (maxTaps + kBlock - 1) / kBlock);
    maxFilters = std::max (1, maxFilterCount);
    parts.assign ((std::size_t) maxFilters, 0);
    input.assign (kBlock, 0.0);
    previous.assign (kBlock, 0.0);
    frame.assign (kFftSize, 0.0);
    timeScratch.assign (kFftSize, 0.0);
    output.assign ((std::size_t) (maxFilters * kBlock), 0.0);
    fdlRe.assign ((std::size_t) (maxParts * kBins), 0.0);
    fdlIm.assign ((std::size_t) (maxParts * kBins), 0.0);
    hRe.assign ((std::size_t) (maxFilters * maxParts * kBins), 0.0);
    hIm.assign ((std::size_t) (maxFilters * maxParts * kBins), 0.0);
    accRe.assign (kBins, 0.0);
    accIm.assign (kBins, 0.0);
    spec.assign (kBins, Fft::Complex());
    scratch.assign (kFftSize / 2, Fft::Complex());
    filters = std::min (filters, maxFilters);
    reset();
}

void PartitionedConvolver::reset() noexcept
{
    std::fill (input.begin(), input.end(), 0.0);
    std::fill (previous.begin(), previous.end(), 0.0);
    std::fill (output.begin(), output.end(), 0.0);
    std::fill (fdlRe.begin(), fdlRe.end(), 0.0);
    std::fill (fdlIm.begin(), fdlIm.end(), 0.0);
    pos = 0;
    current = 0;
}

void PartitionedConvolver::setNumFilters (int count) noexcept { filters = std::clamp (count, 0, maxFilters); }

void PartitionedConvolver::setFilter (int index, const double* taps, int numTaps) noexcept
{
    if (index < 0 || index >= maxFilters)
        return;
    const int n = std::clamp (numTaps, 0, maxParts * kBlock);
    const int p = (n + kBlock - 1) / kBlock;
    parts[(std::size_t) index] = p;
    double* re = hRe.data() + (std::size_t) index * (std::size_t) (maxParts * kBins);
    double* im = hIm.data() + (std::size_t) index * (std::size_t) (maxParts * kBins);
    std::fill (re, re + maxParts * kBins, 0.0);
    std::fill (im, im + maxParts * kBins, 0.0);
    for (int q = 0; q < p; ++q)
    {
        // Partition q, zero-padded to the FFT size (overlap-save).
        std::fill (timeScratch.begin(), timeScratch.end(), 0.0);
        for (int i = 0; i < kBlock; ++i)
        {
            const int t = q * kBlock + i;
            if (t < n)
                timeScratch[(std::size_t) i] = taps[t];
        }
        fft.forwardReal (timeScratch.data(), spec.data(), scratch.data());
        for (int k = 0; k < kBins; ++k)
        {
            re[q * kBins + k] = spec[(std::size_t) k].real();
            im[q * kBins + k] = spec[(std::size_t) k].imag();
        }
    }
}

void PartitionedConvolver::computeBlock() noexcept
{
    // Frame = [previous block | this block]; its spectrum enters the frequency-domain delay line.
    std::copy (previous.begin(), previous.end(), frame.begin());
    std::copy (input.begin(), input.end(), frame.begin() + kBlock);
    std::copy (input.begin(), input.end(), previous.begin());
    fft.forwardReal (frame.data(), spec.data(), scratch.data());
    current = (current + 1) % maxParts;
    double* xr = fdlRe.data() + current * kBins;
    double* xi = fdlIm.data() + current * kBins;
    for (int k = 0; k < kBins; ++k)
    {
        xr[k] = spec[(std::size_t) k].real();
        xi[k] = spec[(std::size_t) k].imag();
    }
    for (int f = 0; f < filters; ++f)
    {
        const int p = parts[(std::size_t) f];
        double* out = output.data() + f * kBlock;
        if (p == 0)
        {
            std::fill (out, out + kBlock, 0.0);
            continue;
        }
        std::fill (accRe.begin(), accRe.end(), 0.0);
        std::fill (accIm.begin(), accIm.end(), 0.0);
        const double* hr0 = hRe.data() + (std::size_t) f * (std::size_t) (maxParts * kBins);
        const double* hi0 = hIm.data() + (std::size_t) f * (std::size_t) (maxParts * kBins);
        double* ar = accRe.data();
        double* ai = accIm.data();
        for (int q = 0; q < p; ++q)
        {
            const int slot = (current - q + maxParts) % maxParts; // input spectrum q blocks ago
            const double* sr = fdlRe.data() + slot * kBins;
            const double* si = fdlIm.data() + slot * kBins;
            const double* hr = hr0 + q * kBins;
            const double* hi = hi0 + q * kBins;
            for (int k = 0; k < kBins; ++k)
            {
                ar[k] += sr[k] * hr[k] - si[k] * hi[k];
                ai[k] += sr[k] * hi[k] + si[k] * hr[k];
            }
        }
        for (int k = 0; k < kBins; ++k)
            spec[(std::size_t) k] = Fft::Complex (ar[k], ai[k]);
        fft.inverseReal (spec.data(), timeScratch.data(), scratch.data());
        std::copy (timeScratch.begin() + kBlock, timeScratch.end(), out); // the valid half
    }
}

} // namespace zygote::distort::dsp
