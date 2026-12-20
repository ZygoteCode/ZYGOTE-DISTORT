// AVX2 + FMA kernel. This file alone is compiled with AVX2 code generation; it is only called
// after a run-time check (fir::avx2Kernels()).
#include "DSP/Oversampling/FirKernels.h"

#include <immintrin.h>

namespace zygote::distort::dsp::fir
{
namespace
{
    void firBlockAvx2 (const double* x, const double* taps, int len, double* y, int n) noexcept
    {
        // Sixteen outputs per pass (four registers of four); each lane is one fused multiply-add
        // chain in k order, whatever the output's position in the block.
        int i = 0;
        for (; i < n; i += 16)
        {
            __m256d a0 = _mm256_setzero_pd(), a1 = _mm256_setzero_pd(), a2 = _mm256_setzero_pd(), a3 = _mm256_setzero_pd();
            const double* xi = x + i;
            for (int k = 0; k < len; ++k)
            {
                const __m256d t = _mm256_broadcast_sd (taps + k);
                a0 = _mm256_fmadd_pd (t, _mm256_loadu_pd (xi + k), a0);
                a1 = _mm256_fmadd_pd (t, _mm256_loadu_pd (xi + k + 4), a1);
                a2 = _mm256_fmadd_pd (t, _mm256_loadu_pd (xi + k + 8), a2);
                a3 = _mm256_fmadd_pd (t, _mm256_loadu_pd (xi + k + 12), a3);
            }
            if (n - i >= 16)
            {
                _mm256_storeu_pd (y + i, a0);
                _mm256_storeu_pd (y + i + 4, a1);
                _mm256_storeu_pd (y + i + 8, a2);
                _mm256_storeu_pd (y + i + 12, a3);
            }
            else
            {
                alignas (32) double r[16];
                _mm256_store_pd (r, a0);
                _mm256_store_pd (r + 4, a1);
                _mm256_store_pd (r + 8, a2);
                _mm256_store_pd (r + 12, a3);
                for (int j = 0; j < n - i; ++j)
                    y[i + j] = r[j];
            }
        }
        _mm256_zeroupper();
    }
} // namespace

const Kernels& avx2KernelTable() noexcept
{
    static const Kernels k { &firBlockAvx2, "AVX2+FMA" };
    return k;
}

} // namespace zygote::distort::dsp::fir
