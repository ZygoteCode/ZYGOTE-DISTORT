// SSE2 kernel (the x86-64 baseline; plain C++ elsewhere) and the run-time selection.
#include "DSP/Chords/ResonatorKernel.h"

#include "DSP/Oversampling/FirKernels.h"

#if defined(_M_X64) || defined(_M_AMD64) || defined(__SSE2__)
 #include <emmintrin.h>
 #define ZD_RESONATOR_SSE2 1
#else
 #define ZD_RESONATOR_SSE2 0
#endif

namespace zygote::distort::dsp
{
#if ZD_HAVE_AVX2_KERNELS
double resonatorsAvx2 (double*, double*, const double*, const double*, const double*, double*, const double*, const double*, int, double, double&,
                       double&) noexcept; // ResonatorKernelAvx2.cpp
#endif

namespace
{
    double resonatorsSse2 (double* re, double* im, const double* cosw, const double* sinw, const double* gain, double* lock, const double* maskSecond,
                           const double* maskThird, int count, double in, double& second, double& third) noexcept
    {
#if ZD_RESONATOR_SSE2
        auto total = [] (__m128d lanes01, __m128d lanes23) {
            alignas (16) double t[2];
            _mm_store_pd (t, _mm_add_pd (lanes01, lanes23));
            return t[0] + t[1];
        };
        __m128d s0 = _mm_setzero_pd(), s1 = _mm_setzero_pd();
        for (int q = 0; q < count; q += 4)
        {
            const __m128d r0 = _mm_load_pd (re + q), r1 = _mm_load_pd (re + q + 2), i0 = _mm_load_pd (im + q), i1 = _mm_load_pd (im + q + 2);
            const __m128d c0 = _mm_load_pd (cosw + q), c1 = _mm_load_pd (cosw + q + 2), w0 = _mm_load_pd (sinw + q), w1 = _mm_load_pd (sinw + q + 2);
            const __m128d a0 = _mm_sub_pd (_mm_mul_pd (c0, r0), _mm_mul_pd (w0, i0)), a1 = _mm_sub_pd (_mm_mul_pd (c1, r1), _mm_mul_pd (w1, i1));
            _mm_store_pd (re + q, a0);
            _mm_store_pd (re + q + 2, a1);
            _mm_store_pd (im + q, _mm_add_pd (_mm_mul_pd (c0, i0), _mm_mul_pd (w0, r0)));
            _mm_store_pd (im + q + 2, _mm_add_pd (_mm_mul_pd (c1, i1), _mm_mul_pd (w1, r1)));
            s0 = _mm_add_pd (s0, a0);
            s1 = _mm_add_pd (s1, a1);
        }
        const double e = in - total (s0, s1);
        const __m128d ee = _mm_set1_pd (e);
        __m128d u0 = _mm_setzero_pd(), u1 = _mm_setzero_pd(), v0 = _mm_setzero_pd(), v1 = _mm_setzero_pd();
        for (int q = 0; q < count; q += 4)
        {
            const __m128d r0 = _mm_add_pd (_mm_load_pd (re + q), _mm_mul_pd (_mm_load_pd (gain + q), ee));
            const __m128d r1 = _mm_add_pd (_mm_load_pd (re + q + 2), _mm_mul_pd (_mm_load_pd (gain + q + 2), ee));
            _mm_store_pd (re + q, r0);
            _mm_store_pd (re + q + 2, r1);
            _mm_store_pd (lock + q, _mm_add_pd (_mm_load_pd (lock + q), _mm_mul_pd (_mm_load_pd (im + q), ee)));
            _mm_store_pd (lock + q + 2, _mm_add_pd (_mm_load_pd (lock + q + 2), _mm_mul_pd (_mm_load_pd (im + q + 2), ee)));
            u0 = _mm_add_pd (u0, _mm_mul_pd (_mm_load_pd (maskSecond + q), r0));
            u1 = _mm_add_pd (u1, _mm_mul_pd (_mm_load_pd (maskSecond + q + 2), r1));
            v0 = _mm_add_pd (v0, _mm_mul_pd (_mm_load_pd (maskThird + q), r0));
            v1 = _mm_add_pd (v1, _mm_mul_pd (_mm_load_pd (maskThird + q + 2), r1));
        }
        second = total (u0, u1);
        third = total (v0, v1);
        return e;
#else
        double s[4] {}, u[4] {}, v[4] {};
        for (int q = 0; q < count; ++q)
        {
            const double a = cosw[q] * re[q] - sinw[q] * im[q];
            im[q] = cosw[q] * im[q] + sinw[q] * re[q];
            re[q] = a;
            s[q & 3] += a;
        }
        const double e = in - ((s[0] + s[2]) + (s[1] + s[3]));
        for (int q = 0; q < count; ++q)
        {
            re[q] += gain[q] * e;
            lock[q] += im[q] * e;
            u[q & 3] += maskSecond[q] * re[q];
            v[q & 3] += maskThird[q] * re[q];
        }
        second = (u[0] + u[2]) + (u[1] + u[3]);
        third = (v[0] + v[2]) + (v[1] + v[3]);
        return e;
#endif
    }
} // namespace

ResonatorKernel resonatorKernelSse2() noexcept { return &resonatorsSse2; }

ResonatorKernel resonatorKernelAvx2() noexcept
{
#if ZD_HAVE_AVX2_KERNELS
    return fir::avx2Kernels() != nullptr ? &resonatorsAvx2 : nullptr; // the same run-time check
#else
    return nullptr;
#endif
}

ResonatorKernel resonatorKernel() noexcept
{
    static const ResonatorKernel k = resonatorKernelAvx2() != nullptr ? resonatorKernelAvx2() : resonatorKernelSse2();
    return k;
}

} // namespace zygote::distort::dsp
