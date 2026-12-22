#include "DSP/Engine/BandWorkers.h"

#include "DSP/Core/Denormals.h"

#include <chrono>

#if defined(_M_X64) || defined(_M_IX86) || defined(__x86_64__) || defined(__i386__)
 #include <immintrin.h>
 #if defined(_MSC_VER)
  #include <intrin.h> // __rdtsc
 #else
  #include <x86intrin.h>
 #endif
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
namespace
{
    std::uint64_t ticks() noexcept
    {
#if defined(_M_X64) || defined(_M_IX86) || defined(__x86_64__) || defined(__i386__)
        return __rdtsc();
#else
        return (std::uint64_t) std::chrono::steady_clock::now().time_since_epoch().count();
#endif
    }
} // namespace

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
    // Workers asleep on the job word: a new generation with no jobs wakes them to see kQuit.
    work.fetch_add (1ull << 40);
    work.notify_all();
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
    callWork = callWait = 0;
    if (backoff > 0)
    {
        --backoff; // the workers stay asleep: the caller runs every band this call
        return;
    }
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
    if (threads.empty() || mode.load (std::memory_order_relaxed) != kSpin)
        return;
    mode.store (kSleep, std::memory_order_release);
    // Workers asleep on the job word stay asleep: the next publication (or stop) wakes them.
    if (callWork + callWait > 0)
        judgeCall (callWork, callWait);
}

void BandWorkers::judgeCall (std::uint64_t callerWork, std::uint64_t callerWait) noexcept
{
    if (! unprofitable (callerWork, callerWait))
    {
        badCalls = 0;
        return;
    }
    if (++badCalls >= kBadCallsToBackOff)
    {
        badCalls = 0;
        backoff = kBackOffCalls;
    }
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
    std::uint64_t seen = 0, spinStart = 0;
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
        std::uint64_t w = work.load();
        if ((w >> 40) == (seen >> 40) || ((w >> 32) & 0xFFu) == 0)
        {
            if (spinStart == 0)
                spinStart = ticks();
            if (ticks() - spinStart < kSpinTicks)
            {
                ZD_PAUSE();
                continue;
            }
            // Nothing for a while (a serial part of the engine, or the end of the call): sleep
            // until the job word changes. The caller notifies after publishing when sleepers > 0;
            // the word is re-read after announcing, so a publication in between is not missed.
            sleepers.fetch_add (1);
            if (work.load() == w && mode.load() == kSpin)
                work.wait (w);
            sleepers.fetch_sub (1);
            spinStart = 0;
            continue;
        }
        spinStart = 0;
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
    work.store (pack (generation, (std::uint32_t) jobs, 0));
    if (sleepers.load() > 0)
        work.notify_all();
    const auto t0 = ticks();
    std::uint64_t w = work.load (std::memory_order_acquire);
    while (claim (w, generation))
    {
        fn (context, (int) (w & 0xFFFFFFFFu));
        ++onCaller;
        done.fetch_add (1, std::memory_order_acq_rel);
        w = work.load (std::memory_order_acquire);
    }
    const auto t1 = ticks();
    while (done.load (std::memory_order_acquire) < jobs)
        ZD_PAUSE();
    callWork += t1 - t0;
    callWait += ticks() - t1;
}

} // namespace zygote::distort::dsp
