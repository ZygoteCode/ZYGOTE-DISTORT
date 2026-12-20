#pragma once

#include "DSP/Oversampling/FirKernels.h"

#include <algorithm>
#include <array>
#include <vector>

namespace zygote::distort::dsp
{
/** Oversampling filter quality. */
enum class OversamplingQuality : int
{
    High = 0,      // linear phase: first stage 100 dB stopband, passband to 0.45 fs, 64 samples at 2x
    LowLatency,    // linear phase: first stage 70 dB stopband, passband to 0.41 fs, 24 samples at 2x
    MinimumPhase,  // polyphase IIR half-bands (elliptic): 108 dB, passband to 0.45 fs, about 3 samples
                   // at 2x; the phase is not linear, so dry/wet mixes line up at low frequencies only
    Ultra,         // linear phase: the first stage is a full low-pass whose stopband starts at fs/2
                   // (120 dB): nothing between fs/2 and 0.55 fs folds back; 164 samples at 2x
    Count
};

/** Kaiser-windowed half-band low-pass of length N = 4p + 1 (centre c = 2p):
        h[n] = 0.5 sinc((n - c) / 2) w(n),   w = Kaiser(beta(A)),   beta = 0.1102 (A - 8.7)
    Even offsets from the centre are exactly zero and h[c] = 0.5 (half-band property); the odd
    taps are renormalised to sum to 0.5 so the DC gain is exactly 1. */
std::vector<double> designHalfBand (int p, double attenuationDb);

/** Kaiser-windowed sinc low-pass of odd length (centre (N - 1) / 2), cutoff in cycles per sample,
    DC gain exactly 1. */
std::vector<double> designLowPass (int length, double cutoff, double attenuationDb);

/** Polyphase IIR half-band: two paths of first-order all-pass sections in z^2,
        H(z) = 0.5 (A0(z^2) + z^-1 A1(z^2)),   A(z) = prod (c_k + z^-1) / (1 + c_k z^-1),
    elliptic design (Valenzuela and Constantinides; the closed-form coefficient formulas follow
    L. de Soras' HIIR). `transition` is the half-width of the transition band around a quarter of
    the sample rate, as a fraction of the sample rate: passband to 0.25 - t, stopband from 0.25 + t.
    Coefficients alternate between path 0 (even indices) and path 1 (odd indices). */
void designPolyphaseIir (double* coefs, int numCoefs, double transition) noexcept;
/** Stopband attenuation (dB) of that design. */
double polyphaseIirAttenuation (int numCoefs, double transition) noexcept;

/** Scratch memory shared by the stages of one oversampler (they run one after the other). */
struct OversamplingScratch
{
    std::vector<double> x, o, y1, y2;
    void prepare (int maxSamples, int maxHistory);
};

/** One 2x stage (interpolator and decimator) for up to two streams that share the filters (the
    processed path and its linear reference). Each stream has its own states. FIR stages copy
    their history and the new block into a linear buffer and run the block kernel (fir::Kernels:
    SSE2, or AVX2 + FMA when available); the IIR kernel runs both streams and both all-pass
    paths as four independent recursions. */
class OversamplingStage
{
public:
    static constexpr int kMaxIirCoefs = 16;

    void prepareHalfBand (int p, double attenuationDb);
    void prepareLowPass (int length, double cutoff, double attenuationDb);
    void preparePolyphaseIir (int numCoefs, double transition);
    void reset() noexcept;

    /** n low-rate samples in, 2n high-rate samples out, for stream A and (if inB) stream B. */
    void up (const double* inA, const double* inB, double* outA, double* outB, int n, OversamplingScratch& s) noexcept;
    /** 2n high-rate samples in, n low-rate samples out (outputs may alias the inputs). */
    void down (const double* inA, const double* inB, double* outA, double* outB, int n, OversamplingScratch& s) noexcept;

    /** Delay of up + down at low frequencies, in low-rate samples (exact for the FIR kinds). */
    [[nodiscard]] double roundTripDelay() const noexcept { return roundTrip; }
    /** Longest history a FIR stage keeps (scratch sizing). */
    [[nodiscard]] int maxHistory() const noexcept { return std::max (upLen, std::max (evenLen, oddLen)); }

private:
    enum class Kind
    {
        HalfBand,
        LowPass,
        PolyphaseIir
    };
    struct StreamState
    {
        std::vector<double> upHist, evenHist, oddHist; // oldest first
        std::array<double, kMaxIirCoefs> upX {}, upY {}, downX {}, downY {};
    };

    void upFir (StreamState& st, const double* in, double* out, int n, OversamplingScratch& s) noexcept;
    void downFir (StreamState& st, const double* in, double* out, int n, OversamplingScratch& s) noexcept;
    void allocateHistories();

    Kind kind = Kind::HalfBand;
    double roundTrip = 0.0;
    // Half-band FIR: the 2p odd taps h[1], h[3], ... (symmetric). Low-pass FIR: the even and odd
    // polyphase branches in oldest-first order (`branch` taps each; the odd one has a leading zero).
    int p = 1, branch = 1;
    int upLen = 0, evenLen = 0, oddLen = 0; // history lengths
    std::vector<double> tapsA, tapsB;
    std::array<StreamState, 2> stream {};
    // Polyphase IIR
    int numCoefs = 0;
    std::array<double, kMaxIirCoefs> coef {};
};

/** Oversampler for one channel: a cascade of S 2x stages (factor 2^S, S = 0..5, i.e. 1x..32x).
    Later stages see a signal already band-limited by the earlier ones and use wider transition
    bands, hence much shorter filters. For the linear-phase qualities the total up+down latency is
    an integer number of base-rate samples.

    The dual-stream calls run two signals (the processed path and its linear reference) through
    identical filters. */
class Oversampler
{
public:
    static constexpr int kMaxStages = 5;

    void prepare (int maxBlockSize);
    void reset() noexcept;

    /** Selects factor 2^stages and quality; resets the filter states (no allocation). */
    void configure (int stages, OversamplingQuality quality) noexcept;

    [[nodiscard]] int getStages() const noexcept { return stages; }
    [[nodiscard]] int getFactor() const noexcept { return 1 << stages; }
    /** Total latency of upsample + downsample, in base-rate samples (rounded for MinimumPhase). */
    [[nodiscard]] int getLatency() const noexcept;
    static int latencyFor (int stages, OversamplingQuality quality) noexcept;

    /** One stream: returns a pointer to n * factor oversampled samples (valid until the next call). */
    double* upsample (const double* in, int n) noexcept;
    /** Decimates n * factor samples (may be the buffer returned by upsample) to n samples. */
    void downsample (const double* in, double* out, int n) noexcept;

    /** Two streams: outA / outB receive pointers to n * factor samples each (internal buffers,
        valid until the next call; they may be processed in place and given to downsample2). */
    void upsample2 (const double* inA, const double* inB, int n, double*& outA, double*& outB) noexcept;
    void downsample2 (const double* inA, const double* inB, double* outA, double* outB, int n) noexcept;

private:
    struct StageSpec
    {
        int kind;          // 0 half-band FIR, 1 low-pass FIR, 2 polyphase IIR
        int size;          // p, length, or number of coefficients
        double parameter;  // attenuation (FIR) or transition (IIR)
        double cutoff;     // low-pass FIR only
    };
    static StageSpec specFor (int stageIndex, OversamplingQuality quality) noexcept;
    static double stageRoundTrip (const StageSpec& s) noexcept;

    std::array<std::array<OversamplingStage, kMaxStages>, (int) OversamplingQuality::Count> stage {};
    std::array<std::vector<double>, 2> bufA, bufB; // ping-pong buffers per stream
    OversamplingScratch scratch;
    int maxBlock = 0, stages = 0;
    OversamplingQuality quality = OversamplingQuality::High;
};

} // namespace zygote::distort::dsp
