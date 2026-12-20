#pragma once

// Spectral helpers shared by the C++ tests: radix-2 FFT and coherent tone analysis.
#include "DSP/Core/MathUtils.h"

#include <complex>
#include <vector>

namespace zygote::test
{
using Complex = std::complex<double>;

/** In-place iterative radix-2 FFT (size must be a power of two). */
inline void fft (std::vector<Complex>& a)
{
    const std::size_t n = a.size();
    for (std::size_t i = 1, j = 0; i < n; ++i)
    {
        std::size_t bit = n >> 1;
        for (; j & bit; bit >>= 1)
            j ^= bit;
        j ^= bit;
        if (i < j)
            std::swap (a[i], a[j]);
    }
    for (std::size_t len = 2; len <= n; len <<= 1)
    {
        const double ang = -2.0 * zygote::distort::dsp::kPi / (double) len;
        const Complex wl (std::cos (ang), std::sin (ang));
        for (std::size_t i = 0; i < n; i += len)
        {
            Complex w (1.0, 0.0);
            for (std::size_t k = 0; k < len / 2; ++k)
            {
                const Complex u = a[i + k], v = a[i + k + len / 2] * w;
                a[i + k] = u + v;
                a[i + k + len / 2] = u - v;
                w *= wl;
            }
        }
    }
}

/** Analysis of a steady tone sampled coherently (frequency = binK fs / N, rectangular window):
    every harmonic below Nyquist falls exactly on bin m k, every alias on another integer bin. */
struct ToneAnalysis
{
    double fundamental = 0.0;            // amplitude
    std::vector<double> harmonic;        // harmonic[m] = amplitude of harmonic m (m >= 2), 0 if above Nyquist
    double harmonicPower = 0.0;          // sum of harmonic amplitudes^2 / 2 (m >= 2, below Nyquist)
    double inharmonicPower = 0.0;        // everything except DC, fundamental and true harmonics
    double dc = 0.0;

    [[nodiscard]] double harmonicDb (int m) const
    {
        return 20.0 * std::log10 (std::max (harmonic[(std::size_t) m], 1.0e-15) / std::max (fundamental, 1.0e-15));
    }
    /** Inharmonic (alias + noise) power relative to the fundamental, dB. */
    [[nodiscard]] double inharmonicDb() const
    {
        return 10.0 * std::log10 (std::max (inharmonicPower, 1.0e-30) / std::max (0.5 * fundamental * fundamental, 1.0e-30));
    }
    /** THD (harmonics below Nyquist only), dB. */
    [[nodiscard]] double thdDb() const
    {
        return 10.0 * std::log10 (std::max (harmonicPower, 1.0e-30) / std::max (0.5 * fundamental * fundamental, 1.0e-30));
    }
};

inline ToneAnalysis analyseTone (const double* x, std::size_t n, std::size_t binK, int maxHarmonic = 20)
{
    std::vector<Complex> a (n);
    for (std::size_t i = 0; i < n; ++i)
        a[i] = Complex (x[i], 0.0);
    fft (a);
    std::vector<double> amp (n / 2 + 1);
    for (std::size_t b = 0; b <= n / 2; ++b)
        amp[b] = std::abs (a[b]) * (b == 0 || b == n / 2 ? 1.0 : 2.0) / (double) n;

    ToneAnalysis t;
    t.harmonic.assign ((std::size_t) maxHarmonic + 1, 0.0);
    t.dc = amp[0];
    t.fundamental = amp[binK];
    std::vector<bool> used (n / 2 + 1, false);
    used[0] = used[binK] = true;
    for (int m = 2; m <= maxHarmonic; ++m)
    {
        const std::size_t b = binK * (std::size_t) m;
        if (b >= n / 2)
            break;
        t.harmonic[(std::size_t) m] = amp[b];
        t.harmonicPower += 0.5 * amp[b] * amp[b];
        used[b] = true;
    }
    for (std::size_t b = 1; b < n / 2; ++b)
        if (! used[b])
            t.inharmonicPower += 0.5 * amp[b] * amp[b];
    return t;
}

} // namespace zygote::test
