#include "DSP/Engine/BandWorkers.h"

#include "DSP/Core/Denormals.h"

#if defined(_M_X64) || defined(_M_IX86) || defined(__x86_64__) || defined(__i386__)
 #include <immintrin.h>
 #define ZD_PAUSE() _mm_pause()
#else
 #define ZD_PAUSE() std::this_thread::yield()
#endif
#if defined(_WIN32)
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #include <windows.h>
#endif

namespace zygote::distort::dsp
{
void BandWorkers::start (int count)
{
    stop();
    mode.store (kSleep);
    for (int k = 0; k < count; ++k)
        threads.emplace_back ([this] { workerLoop(); });
}

void BandWorkers::stop()
{
    if (threads.empty())
        return;
    mode.store (kQuit);
    mode.notify_all();
    for (auto& t : threads)
        if (t.joinable())
            t.join();
    threads.clear();
    mode.store (kSleep);
}

void BandWorkers::beginCall() noexcept
{
    if (threads.empty())
        return;
#if defined(_WIN32)
    // The workers run at the caller's priority (the host's audio thread): a worker preempted
    // while it holds a band would hold up the whole sub-block.
    const int prio = GetThreadPriority (GetCurrentThread());
    if (prio != THREAD_PRIORITY_ERROR_RETURN && prio != workerPriority)
    {
        for (auto& t : threads)
            SetThreadPriority ((HANDLE) t.native_handle(), prio);
        workerPriority = prio;
    }
#endif
    mode.store (kSpin, std::memory_order_release);
    mode.notify_all();
}

void BandWorkers::endCall() noexcept
{
    if (! threads.empty())
        mode.store (kSleep, std::memory_order_release);
}

bool BandWorkers::claim (std::uint64_t& word, std::uint64_t gen) noexcept
{
    // word: the job word this thread saw. Claims its index if the word still belongs to `gen`
    // and the index is below its count; on success word holds the claimed (unchanged) value.
    for (;;)
    {
        if ((word >> 40) != gen)
            return false;
        const auto count = (std::uint32_t) ((word >> 32) & 0xFFu), index = (std::uint32_t) (word & 0xFFFFFFFFu);
        if (index >= count)
            return false;
        if (work.compare_exchange_weak (word, word + 1, std::memory_order_acq_rel, std::memory_order_acquire))
            return true;
        // word now holds the current value: another generation means nothing left for us.
    }
}

void BandWorkers::workerLoop() noexcept
{
    ScopedFlushDenormals ftz; // the same floating-point environment as the audio thread
    std::uint64_t seen = 0;
    for (;;)
    {
        const int m = mode.load (std::memory_order_acquire);
        if (m == kQuit)
            return;
        if (m == kSleep)
        {
            mode.wait (kSleep, std::memory_order_acquire);
            continue;
        }
        std::uint64_t w = work.load (std::memory_order_acquire);
        if ((w >> 40) == (seen >> 40) || ((w >> 32) & 0xFFu) == 0)
        {
            ZD_PAUSE();
            continue;
        }
        const auto gen = w >> 40;
        while (claim (w, gen))
        {
            jobFn (jobContext, (int) (w & 0xFFFFFFFFu));
            onWorkers.fetch_add (1, std::memory_order_relaxed);
            done.fetch_add (1, std::memory_order_acq_rel);
            w = work.load (std::memory_order_acquire);
        }
        seen = (std::uint64_t) gen << 40;
    }
}

void BandWorkers::run (int jobs, JobFn fn, void* context) noexcept
{
    if (jobs <= 0)
        return;
    if (threads.empty() || mode.load (std::memory_order_relaxed) != kSpin || jobs == 1)
    {
        for (int j = 0; j < jobs; ++j)
            fn (context, j);
        return;
    }
    jobFn = fn;
    jobContext = context;
    done.store (0, std::memory_order_relaxed);
    generation = (generation + 1) & 0xFFFFFFu;
    if (generation == 0)
        generation = 1;
    // Publishing the job word releases the function, the context and the reset counter.
    work.store (pack (generation, (std::uint32_t) jobs, 0), std::memory_order_release);
    std::uint64_t w = work.load (std::memory_order_acquire);
    while (claim (w, generation))
    {
        fn (context, (int) (w & 0xFFFFFFFFu));
        ++onCaller;
        done.fetch_add (1, std::memory_order_acq_rel);
        w = work.load (std::memory_order_acquire);
    }
    while (done.load (std::memory_order_acquire) < jobs)
        ZD_PAUSE();
}

} // namespace zygote::distort::dsp
