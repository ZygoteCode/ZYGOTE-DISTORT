#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

namespace zygote::distort::dsp
{
/** Integer-sample delay with a capacity fixed in prepare() (the only allocation). Used to align
    every signal path to the same latency (dry path, disabled modules, parallel branches). */
class DelayLine
{
public:
    void prepare (int maxDelaySamples)
    {
        buffer.assign ((std::size_t) std::max (1, maxDelaySamples + 1), 0.0);
        write = 0;
        delay = std::min (delay, maxDelaySamples);
    }

    void reset() noexcept
    {
        std::fill (buffer.begin(), buffer.end(), 0.0);
        write = 0;
    }

    void setDelay (int samples) noexcept { delay = std::clamp (samples, 0, (int) buffer.size() - 1); }
    [[nodiscard]] int getDelay() const noexcept { return delay; }

    double process (double x) noexcept
    {
        if (delay == 0)
            return x;
        const std::size_t size = buffer.size();
        write = (write + 1 == size) ? 0 : write + 1;
        buffer[write] = x;
        const std::size_t d = (std::size_t) delay;
        return buffer[write >= d ? write - d : write + size - d];
    }

    void process (double* data, int n) noexcept
    {
        if (delay == 0)
            return;
        for (int i = 0; i < n; ++i)
            data[i] = process (data[i]);
    }

private:
    std::vector<double> buffer { 0.0 };
    std::size_t write = 0;
    int delay = 0;
};

/** First-order DC blocker, y[n] = x[n] - x[n-1] + R y[n-1], R = exp(-2 pi fc / fs). Removes the
    DC that asymmetric shaping and rectification generate (-3 dB at fc, default 5 Hz). */
class DcBlocker
{
public:
    void prepare (double sampleRate, double cutoffHz = 5.0) noexcept
    {
        R = std::exp (-2.0 * 3.14159265358979323846 * cutoffHz / sampleRate);
        reset();
    }
    void reset() noexcept { x1 = y1 = 0.0; }
    double process (double x) noexcept
    {
        const double y = x - x1 + R * y1;
        x1 = x;
        y1 = y;
        return y;
    }

private:
    double R = 0.9993, x1 = 0.0, y1 = 0.0;
};

} // namespace zygote::distort::dsp
