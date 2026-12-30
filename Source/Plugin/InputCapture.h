#pragma once

#include "DSP/Assist/Probe.h"

#include <atomic>
#include <cmath>
#include <cstdint>
#include <mutex>
#include <vector>

namespace zygote::distort
{
/** The last seconds of what was really played: a ring of the plug-in input in which silence is
    skipped (the recording pauses 0.25 s after the signal falls below -60 dBFS). Written by the
    audio thread without locks; copied from any other thread. The ring is larger than any copy, so
    the writer cannot reach what is being read; a copy that was overtaken is repeated. */
class InputCapture
{
public:
    static constexpr double kSeconds = 8.0;

    /** Not while the audio thread runs. */
    void prepare (double sampleRate)
    {
        const std::lock_guard<std::mutex> lock (resizing); // a copy may be under way on another thread
        rate = sampleRate;
        const auto size = (std::size_t) std::ceil ((kSeconds + 3.0) * sampleRate);
        for (auto& r : ring)
            r.assign (size, 0.0f);
        written.store (0);
        origin.store (0);
        hold = 0;
        channels.store (1);
    }

    /** Audio thread. */
    void push (const float* const* x, int numChannels, int n) noexcept
    {
        const auto size = ring[0].size();
        if (size == 0)
            return;
        std::uint64_t w = written.load (std::memory_order_relaxed);
        if (restartRequest.exchange (false, std::memory_order_acq_rel))
            origin.store (w, std::memory_order_release);
        const int C = numChannels > 1 ? 2 : 1;
        channels.store (C, std::memory_order_relaxed);
        for (int off = 0; off < n; off += 32)
        {
            const int m = n - off < 32 ? n - off : 32;
            float e = 0.0f;
            for (int c = 0; c < C; ++c)
                for (int i = 0; i < m; ++i)
                    e += x[c][off + i] * x[c][off + i];
            if (std::isfinite (e) && e > 1.0e-6f * (float) (m * C)) // -60 dBFS
                hold = (int) (0.25 * rate);
            else
                hold -= m;
            if (hold <= 0 || ! std::isfinite (e))
            {
                hold = 0;
                continue;
            }
            for (int i = 0; i < m; ++i, ++w)
                for (int c = 0; c < 2; ++c)
                    ring[(std::size_t) c][(std::size_t) (w % size)] = x[c < C ? c : 0][off + i];
        }
        written.store (w, std::memory_order_release);
        hearing.store (hold > 0, std::memory_order_relaxed);
    }

    /** Any thread: counts from now on. */
    void restart() noexcept { restartRequest.store (true, std::memory_order_release); }
    /** Seconds of signal since the restart (at most kSeconds). */
    [[nodiscard]] double seconds() const noexcept
    {
        if (restartRequest.load (std::memory_order_acquire))
            return 0.0;
        const double s = (double) (written.load (std::memory_order_acquire) - origin.load (std::memory_order_acquire)) / rate;
        return s < kSeconds ? s : kSeconds;
    }
    [[nodiscard]] bool isHearing() const noexcept { return hearing.load (std::memory_order_relaxed); }

    /** The most recent `wanted` seconds since the restart (fewer if there are not as many). */
    dsp::assist::Excerpt copy (double wanted) const
    {
        const std::lock_guard<std::mutex> lock (resizing);
        dsp::assist::Excerpt e;
        e.sampleRate = rate;
        e.channels = channels.load (std::memory_order_relaxed);
        const auto size = (std::uint64_t) ring[0].size();
        for (int attempt = 0; attempt < 4 && size > 0; ++attempt)
        {
            const auto end = written.load (std::memory_order_acquire), from = origin.load (std::memory_order_acquire);
            const auto n = std::min<std::uint64_t> (end - from, (std::uint64_t) (std::min (wanted, kSeconds) * rate));
            for (int c = 0; c < e.channels; ++c)
            {
                auto& d = e.data[(std::size_t) c];
                d.resize ((std::size_t) n);
                for (std::uint64_t i = 0; i < n; ++i)
                    d[(std::size_t) i] = ring[(std::size_t) c][(std::size_t) ((end - n + i) % size)];
            }
            if (written.load (std::memory_order_acquire) - (end - n) <= size)
                break; // the writer did not get there meanwhile
        }
        return e;
    }

private:
    mutable std::mutex resizing; // prepare() against copy(); never taken by the audio thread
    double rate = 48000.0;
    std::array<std::vector<float>, 2> ring;
    std::atomic<std::uint64_t> written { 0 }, origin { 0 };
    std::atomic<bool> restartRequest { false }, hearing { false };
    std::atomic<int> channels { 1 };
    int hold = 0;
};

} // namespace zygote::distort
