#pragma once

#include <complex>
#include <vector>

namespace zygote::distort::dsp
{
/** Radix-2 FFT (iterative, in place), size a power of two fixed in prepare() (the only
    allocation). forward: X[k] = sum x[n] e^(-2 pi i k n / N); inverse includes the 1/N factor.
    The real transforms use the half-size complex transform:
        forwardReal: N real samples -> N/2 + 1 bins (k = 0 .. N/2)
        inverseReal: N/2 + 1 bins (Hermitian spectrum) -> N real samples. */
class Fft
{
public:
    using Complex = std::complex<double>;

    void prepare (int size);
    [[nodiscard]] int size() const noexcept { return n; }

    void forward (Complex* data) const noexcept { transform (data, false); }
    void inverse (Complex* data) const noexcept;

    /** in: n real samples; out: n/2 + 1 bins. scratch: n/2 complex values. */
    void forwardReal (const double* in, Complex* out, Complex* scratch) const noexcept;
    /** in: n/2 + 1 bins; out: n real samples. scratch: n/2 complex values. */
    void inverseReal (const Complex* in, double* out, Complex* scratch) const noexcept;

private:
    void transform (Complex* data, bool inverseDirection) const noexcept;
    void transformHalf (Complex* data, bool inverseDirection) const noexcept;

    int n = 0;
    std::vector<Complex> twiddle;      // e^(-2 pi i k / n), k < n / 2
    std::vector<int> bitReverse;       // size n
    std::vector<int> bitReverseHalf;   // size n / 2
};

} // namespace zygote::distort::dsp
