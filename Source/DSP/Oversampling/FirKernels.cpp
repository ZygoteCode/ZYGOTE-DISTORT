// SSE2 kernel (the x86-64 baseline; scalar elsewhere) and the run-time selection.
#include "DSP/Oversampling/FirKernels.h"

#if defined(_M_X64) || defined(_M_AMD64) || defined(__SSE2__)
 #include <emmintrin.h>
 #define ZD_FIR_SSE2 1
#else
 #define ZD_FIR_SSE2 0
#endif
#if defined(_MSC_VER) && (defined(_M_X64) || defined(_M_AMD64))
 #include <intrin.h>
#endif

namespace zygote::distort::dsp::fir
{
#if ZD_HAVE_AVX2_KERNELS
const Kernels& avx2KernelTable() noexcept; // FirKernelsAvx2.cpp
#endif

namespace
{
    void firBlockSse2 (const double* x, const double* taps, int len, double* y, int n) noexcept
    {
#if ZD_FIR_SSE2
        // Eight outputs per pass (four registers of two); each lane is acc = acc + t * x in k order.
        int i = 0;
        for (; i < n; i += 8)
        {
            __m128d a0 = _mm_setzero_pd(), a1 = _mm_setzero_pd(), a2 = _mm_setzero_pd(), a3 = _mm_setzero_pd();
            const double* xi = x + i;
            for (int k = 0; k < len; ++k)
            {
                const __m128d t = _mm_set1_pd (taps[k]);
                a0 = _mm_add_pd (a0, _mm_mul_pd (t, _mm_loadu_pd (xi + k)));
                a1 = _mm_add_pd (a1, _mm_mul_pd (t, _mm_loadu_pd (xi + k + 2)));
                a2 = _mm_add_pd (a2, _mm_mul_pd (t, _mm_loadu_pd (xi + k + 4)));
                a3 = _mm_add_pd (a3, _mm_mul_pd (t, _mm_loadu_pd (xi + k + 6)));
            }
            alignas (16) double r[8];
            _mm_store_pd (r, a0);
            _mm_store_pd (r + 2, a1);
            _mm_store_pd (r + 4, a2);
            _mm_store_pd (r + 6, a3);
            const int m = n - i < 8 ? n - i : 8;
            for (int j = 0; j < m; ++j)
                y[i + j] = r[j];
        }
#else
        for (int i = 0; i < n; ++i)
        {
            double acc = 0.0;
            for (int k = 0; k < len; ++k)
                acc = acc + taps[k] * x[i + k];
            y[i] = acc;
        }
#endif
    }

    bool cpuHasAvx2Fma() noexcept
    {
#if ZD_HAVE_AVX2_KERNELS && defined(_MSC_VER)
        int r[4] {};
        __cpuid (r, 0);
        if (r[0] < 7)
            return false;
        __cpuid (r, 1);
        const bool fma = (r[2] >> 12) & 1, osxsave = (r[2] >> 27) & 1, avx = (r[2] >> 28) & 1;
        if (! (fma && osxsave && avx))
            return false;
        if ((_xgetbv (0) & 6) != 6) // the OS saves the XMM and YMM state
            return false;
        __cpuidex (r, 7, 0);
        return (r[1] >> 5) & 1;
#elif ZD_HAVE_AVX2_KERNELS && (defined(__GNUC__) || defined(__clang__))
        return __builtin_cpu_supports ("avx2") && __builtin_cpu_supports ("fma");
#else
        return false;
#endif
    }
} // namespace

const Kernels& sse2Kernels() noexcept
{
    static const Kernels k { &firBlockSse2, "SSE2" };
    return k;
}

const Kernels* avx2Kernels() noexcept
{
#if ZD_HAVE_AVX2_KERNELS
    static const bool ok = cpuHasAvx2Fma();
    return ok ? &avx2KernelTable() : nullptr;
#else
    return nullptr;
#endif
}

const Kernels& kernels() noexcept
{
    static const Kernels& k = avx2Kernels() != nullptr ? *avx2Kernels() : sse2Kernels();
    return k;
}

} // namespace zygote::distort::dsp::fir
