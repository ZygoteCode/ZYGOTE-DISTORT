#pragma once

#include "DSP/Filters/PartitionedConvolver.h"
#include "DSP/Filters/Svf.h"

#include <array>
#include <vector>

namespace zygote::distort::dsp
{
/** Speaker cabinet by convolution (partitioned FFT, 32 samples of latency; none in Zero Latency
    mode, where the first 32 taps run in direct form and the partitions convolve the rest, whose
    block latency is exactly the head's length), applied identically
    to the processed path and to its linear reference, so the generated components keep their
    meaning. Built-in responses are synthetic (rendered at the engine rate from a minimum-phase
    filter cascade: resonance, cone break-up, mic notch, steep top roll-off; no third-party IR is
    shipped); a user impulse response can be loaded (the plugin reads and resamples the file).
    All responses are normalised to 0 dB at 800 Hz. */
class Cabinet
{
public:
    enum Model : int
    {
        Off = 0,
        Open1x12,
        Closed2x12,
        Vintage4x12,
        Bright1x10,
        DarkRoom,
        User,
        ModelCount
    };

    static const char* modelName (int m) noexcept;

    /** Taps kept (about 85 ms at 48 kHz; at most 8192 at high rates). */
    static int maxTapsFor (double sampleRate) noexcept;

    void prepare (double sampleRate);
    void reset() noexcept;

    /** Selects the response (rebuilds the convolution spectra only when it changes). */
    void setModel (int model) noexcept;
    [[nodiscard]] int getModel() const noexcept { return model; }
    /** Copies a user response at the engine rate (taps beyond maxTaps are dropped; no allocation). */
    void setUserResponse (const double* taps, int numTaps) noexcept;
    [[nodiscard]] bool hasUserResponse() const noexcept { return userTaps > 0; }

    /** Zero Latency mode (rebuilds the filters when it changes; the caller resets the state). */
    void setZeroLatency (bool on) noexcept;

    /** One sample of the processed path (y) and of the reference (r), per channel. */
    void process (int channel, double& y, double& r) noexcept
    {
        double o[1];
        auto& c = conv[(std::size_t) channel];
        if (zero)
        {
            c[0].process (y, o);
            const double ty = o[0];
            c[1].process (r, o);
            y = ty + headSample (lines[(std::size_t) channel][0], y);
            r = o[0] + headSample (lines[(std::size_t) channel][1], r);
            return;
        }
        c[0].process (y, o);
        y = o[0];
        c[1].process (r, o);
        r = o[0];
    }

    [[nodiscard]] static constexpr int latency() noexcept { return PartitionedConvolver::latency(); }
    [[nodiscard]] static constexpr int latencyFor (bool zeroLatency) noexcept { return zeroLatency ? 0 : latency(); }

    /** Renders a built-in response at `sampleRate` into `out` (length n). */
    static void renderBuiltIn (int model, double sampleRate, double* out, int n) noexcept;

private:
    static constexpr int kHead = PartitionedConvolver::kBlock;
    /** Last kHead inputs, written twice so that line[pos .. pos + kHead) is always contiguous. */
    struct HeadLine
    {
        std::array<double, 2 * kHead> x {};
        int pos = 0;
    };
    double headSample (HeadLine& h, double x) noexcept
    {
        h.pos = (h.pos == 0 ? kHead : h.pos) - 1;
        h.x[(std::size_t) h.pos] = h.x[(std::size_t) (h.pos + kHead)] = x;
        const double* v = h.x.data() + h.pos; // v[k] = x[n - k]
        double acc = 0.0;
        for (int k = 0; k < kHead; ++k)
            acc += head[(std::size_t) k] * v[k];
        return acc;
    }

    void apply (const double* taps, int n) noexcept;
    bool zero = false;
    const double* appliedTaps = nullptr;
    int appliedCount = 0;
    std::array<double, kHead> head {};
    std::array<std::array<HeadLine, 2>, 2> lines {}; // [channel][y, r]
    static constexpr double kUnitTap[1] = { 1.0 };

    double fs = 48000.0;
    int model = Off, maxTaps = 4096, userTaps = 0;
    std::array<std::array<PartitionedConvolver, 2>, 2> conv {}; // [channel][y, r]
    std::vector<double> scratch, user;
};

} // namespace zygote::distort::dsp
