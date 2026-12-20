#include "DSP/Core/Fft.h"

#include "DSP/Core/MathUtils.h"

#include <algorithm>
#include <cmath>

namespace zygote::distort::dsp
{
namespace
{
    std::vector<int> bitReversal (int size)
    {
        std::vector<int> r ((std::size_t) std::max (1, size), 0);
        int bits = 0;
        while ((1 << bits) < size)
            ++bits;
        for (int i = 0; i < size; ++i)
        {
            int v = 0;
            for (int b = 0; b < bits; ++b)
                if (i & (1 << b))
                    v |= 1 << (bits - 1 - b);
            r[(std::size_t) i] = v;
        }
        return r;
    }
} // namespace

void Fft::prepare (int size)
{
    n = 1;
    while (n < size)
        n <<= 1;
    twiddle.resize ((std::size_t) std::max (1, n / 2));
    for (int k = 0; k < n / 2; ++k)
        twiddle[(std::size_t) k] = std::polar (1.0, -kTwoPi * (double) k / (double) n);
    bitReverse = bitReversal (n);
    bitReverseHalf = bitReversal (std::max (1, n / 2));
}

void Fft::transform (Complex* x, bool inv) const noexcept
{
    for (int i = 0; i < n; ++i)
    {
        const int j = bitReverse[(std::size_t) i];
        if (j > i)
            std::swap (x[i], x[j]);
    }
    for (int len = 2; len <= n; len <<= 1)
    {
        const int half = len >> 1, step = n / len;
        for (int i = 0; i < n; i += len)
            for (int k = 0; k < half; ++k)
            {
                const Complex w = inv ? std::conj (twiddle[(std::size_t) (k * step)]) : twiddle[(std::size_t) (k * step)];
                const Complex t = w * x[i + k + half];
                x[i + k + half] = x[i + k] - t;
                x[i + k] += t;
            }
    }
}

void Fft::transformHalf (Complex* x, bool inv) const noexcept
{
    // Size m = n / 2, twiddles e^(-2 pi i k / m) = twiddle[2k].
    const int m = n / 2;
    for (int i = 0; i < m; ++i)
    {
        const int j = bitReverseHalf[(std::size_t) i];
        if (j > i)
            std::swap (x[i], x[j]);
    }
    for (int len = 2; len <= m; len <<= 1)
    {
        const int half = len >> 1, step = n / len; // = 2 * (m / len)
        for (int i = 0; i < m; i += len)
            for (int k = 0; k < half; ++k)
            {
                const Complex w = inv ? std::conj (twiddle[(std::size_t) (k * step)]) : twiddle[(std::size_t) (k * step)];
                const Complex t = w * x[i + k + half];
                x[i + k + half] = x[i + k] - t;
                x[i + k] += t;
            }
    }
}

void Fft::inverse (Complex* x) const noexcept
{
    transform (x, true);
    const double s = 1.0 / (double) n;
    for (int i = 0; i < n; ++i)
        x[i] *= s;
}

void Fft::forwardReal (const double* in, Complex* out, Complex* z) const noexcept
{
    // z[m] = x[2m] + i x[2m+1];  Z = FFT_{n/2}(z);  E[k] = (Z[k] + Z*[M-k]) / 2,
    // O[k] = (Z[k] - Z*[M-k]) / 2i;  X[k] = E[k] + W^k O[k],  W = e^(-2 pi i / n).
    const int m = n / 2;
    for (int i = 0; i < m; ++i)
        z[i] = Complex (in[2 * i], in[2 * i + 1]);
    transformHalf (z, false);
    for (int k = 0; k <= m; ++k)
    {
        const Complex zk = z[k % m];
        const Complex zc = std::conj (z[(m - k) % m]);
        const Complex e = 0.5 * (zk + zc);
        const Complex o = Complex (0.0, -0.5) * (zk - zc);
        const Complex w = k < m ? twiddle[(std::size_t) k] : Complex (-1.0, 0.0);
        out[k] = e + w * o;
    }
}

void Fft::inverseReal (const Complex* in, double* out, Complex* z) const noexcept
{
    // E[k] = (X[k] + X*[M-k]) / 2,  O[k] = (X[k] - X*[M-k]) / (2 W^k);  z = IFFT_{n/2}(E + i O):
    // z[m] = x[2m] + i x[2m+1].
    const int m = n / 2;
    for (int k = 0; k < m; ++k)
    {
        const Complex xk = in[k];
        const Complex xc = std::conj (in[m - k]);
        const Complex e = 0.5 * (xk + xc);
        const Complex o = 0.5 * (xk - xc) * std::conj (twiddle[(std::size_t) k]); // / W^k = * conj(W^k)
        z[k] = e + Complex (0.0, 1.0) * o;
    }
    transformHalf (z, true);
    const double s = 1.0 / (double) m;
    for (int i = 0; i < m; ++i)
    {
        out[2 * i] = z[i].real() * s;
        out[2 * i + 1] = z[i].imag() * s;
    }
}

} // namespace zygote::distort::dsp
