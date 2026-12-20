#pragma once

#include <array>
#include <vector>

namespace zygote::distort::dsp
{
/** Oversampling filter quality. Both are linear phase (pure delay in the passband), so the dry
    path and parallel branches are aligned by an integer delay. */
enum class OversamplingQuality : int
{
    High = 0,     // first stage: 100 dB stopband, passband to 0.45 fs, latency 64 samples at 2x
    LowLatency,   // first stage: 70 dB stopband, passband to 0.41 fs, latency 24 samples at 2x
    Count
};

/** Kaiser-windowed half-band low-pass of length N = 4p + 1 (centre c = 2p):
        h[n] = 0.5 sinc((n - c) / 2) w(n),   w = Kaiser(beta(A)),   beta = 0.1102 (A - 8.7)
    Even offsets from the centre are exactly zero and h[c] = 0.5 (half-band property); the odd
    taps are renormalised to sum to 0.5 so the DC gain is exactly 1. */
std::vector<double> designHalfBand (int p, double attenuationDb);

/** Polyphase 2x interpolator / decimator pair for one half-band filter. Only the p distinct
    odd-tap pairs are multiplied (symmetry), so one stage costs p multiplies per low-rate sample
    in each direction. Group delay: c = 2p samples at the high rate in each direction, i.e. c
    samples at the low rate for an up/down pair. */
class HalfBandStage
{
public:
    void prepare (int p, double attenuationDb);
    void reset() noexcept;

    /** n low-rate samples in, 2n high-rate samples out. */
    void upsample (const double* in, double* out, int n) noexcept;
    /** 2n high-rate samples in, n low-rate samples out. */
    void downsample (const double* in, double* out, int n) noexcept;

    [[nodiscard]] int centre() const noexcept { return 2 * p; }

private:
    struct History
    {
        std::vector<double> buf;
        int length = 1, pos = 0;
        void prepare (int len)
        {
            length = len;
            buf.assign ((std::size_t) (2 * len), 0.0);
            pos = 0;
        }
        void reset() noexcept
        {
            std::fill (buf.begin(), buf.end(), 0.0);
            pos = 0;
        }
        void push (double x) noexcept
        {
            buf[(std::size_t) pos] = x;
            buf[(std::size_t) (pos + length)] = x;
            pos = (pos + 1 == length) ? 0 : pos + 1;
        }
        /** Last `length` samples, oldest first. */
        [[nodiscard]] const double* window() const noexcept { return buf.data() + pos; }
    };

    int p = 1;
    std::vector<double> pairTaps; // pairTaps[k] = h[2k + 1], k = 0..p-1
    History upHist, downEven, downOdd;
};

/** Oversampler for one channel: a cascade of S half-band stages (factor 2^S, S = 0..5, i.e.
    1x..32x). Later stages see a signal already band-limited by the earlier ones and use wider
    transition bands, hence much shorter filters. Filter lengths are chosen so the total up+down
    latency is an integer number of base-rate samples (stage s contributes c_s / 2^(s-1)). */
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
    /** Total latency of upsample + downsample, in base-rate samples. */
    [[nodiscard]] int getLatency() const noexcept;
    static int latencyFor (int stages, OversamplingQuality quality) noexcept;

    /** Returns a pointer to n * factor oversampled samples (valid until the next call). */
    double* upsample (const double* in, int n) noexcept;
    /** Decimates n * factor samples (may be the buffer returned by upsample) to n samples. */
    void downsample (const double* in, double* out, int n) noexcept;

private:
    struct StageSpec
    {
        int p;
        double attenuationDb;
    };
    static StageSpec specFor (int stageIndex, OversamplingQuality quality) noexcept;

    std::array<std::array<HalfBandStage, kMaxStages>, (int) OversamplingQuality::Count> up {}, down {};
    std::vector<double> bufA, bufB, bufDown;
    int maxBlock = 0, stages = 0;
    OversamplingQuality quality = OversamplingQuality::High;
};

} // namespace zygote::distort::dsp
