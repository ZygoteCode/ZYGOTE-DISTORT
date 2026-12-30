// AVX2 kernel: the operations of the SSE2 one, four lanes per register and no fused
// multiply-add, so that both give the same bits. Compiled alone with AVX2 code generation and
// called only after the run-time check (resonatorKernelAvx2()).
#include "DSP/Chords/ResonatorKernel.h"

#include <immintrin.h>

namespace zygote::distort::dsp
{
double resonatorsAvx2 (double* re, double* im, const double* cosw, const double* sinw, const double* gain, double* lock, const double* maskSecond,
                       const double* maskThird, int count, double in, double& second, double& third) noexcept
{
    // Lanes 0 .. 3 summed as (0 + 2) + (1 + 3), like the two SSE2 pairs.
    auto total = [] (__m256d lanes) {
        const __m128d pair = _mm_add_pd (_mm256_castpd256_pd128 (lanes), _mm256_extractf128_pd (lanes, 1));
        return _mm_cvtsd_f64 (pair) + _mm_cvtsd_f64 (_mm_unpackhi_pd (pair, pair));
    };
    __m256d s = _mm256_setzero_pd();
    for (int q = 0; q < count; q += 4)
    {
        const __m256d r = _mm256_load_pd (re + q), i = _mm256_load_pd (im + q), c = _mm256_load_pd (cosw + q), w = _mm256_load_pd (sinw + q);
        const __m256d a = _mm256_sub_pd (_mm256_mul_pd (c, r), _mm256_mul_pd (w, i));
        _mm256_store_pd (re + q, a);
        _mm256_store_pd (im + q, _mm256_add_pd (_mm256_mul_pd (c, i), _mm256_mul_pd (w, r)));
        s = _mm256_add_pd (s, a);
    }
    const double e = in - total (s);
    const __m256d ee = _mm256_set1_pd (e);
    __m256d u = _mm256_setzero_pd(), v = _mm256_setzero_pd();
    for (int q = 0; q < count; q += 4)
    {
        const __m256d r = _mm256_add_pd (_mm256_load_pd (re + q), _mm256_mul_pd (_mm256_load_pd (gain + q), ee));
        _mm256_store_pd (re + q, r);
        _mm256_store_pd (lock + q, _mm256_add_pd (_mm256_load_pd (lock + q), _mm256_mul_pd (_mm256_load_pd (im + q), ee)));
        u = _mm256_add_pd (u, _mm256_mul_pd (_mm256_load_pd (maskSecond + q), r));
        v = _mm256_add_pd (v, _mm256_mul_pd (_mm256_load_pd (maskThird + q), r));
    }
    second = total (u);
    third = total (v);
    _mm256_zeroupper();
    return e;
}

} // namespace zygote::distort::dsp
