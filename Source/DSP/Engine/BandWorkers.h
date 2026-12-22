#pragma once

#include <atomic>
#include <cstdint>
#include <thread>
#include <vector>

#if defined(_MSC_VER)
 #pragma warning(push)
 #pragma warning(disable : 4324) // the cache-line alignment of the shared words pads the class: intended
#endif

namespace zygote::distort::dsp
{
/** Worker threads that share out the bands of a sub-block (docs/ARCHITECTURE.md, "Threads").

    The audio thread publishes a job word (generation, job count, next index) and takes jobs
    itself; workers claim jobs with compare-and-swap on that single word, so a job can never be
    claimed twice or under a stale generation, and only read the job function after a successful
    claim. run() returns once every job has finished. Every job writes only its own band's state
    and buffers and the caller sums the bands in a fixed order: the output is bit-identical with
    or without workers. Inside a host call (between beginCall() and endCall()) a worker without
    work spins with a pause instruction for about 20 us (kSpinTicks of the time-stamp counter),
    then sleeps on an atomic wait of the job word until the caller publishes new jobs (the caller
    notifies only when a worker sleeps): the serial parts of the engine and the gaps between
    sub-blocks no longer keep the workers' cores busy. Outside host calls they sleep on the mode.
    They run with flush-to-zero and denormals-are-zero, like the audio thread.

    Back-off: the caller times its own jobs and its wait for the workers' jobs (time-stamp counter).
    When it keeps waiting longer than it works (shouldBackOff: 16 calls in a row), the workers are
    losing their cores to other processes and only add spinning; they then stay asleep for 512
    host calls (the caller runs every band, as without workers: identical output) and are tried
    again afterwards. */
class BandWorkers
{
public:
    using JobFn = void (*) (void* context, int job) noexcept;

    BandWorkers() = default;
    ~BandWorkers() { stop(); }
    BandWorkers (const BandWorkers&) = delete;
    BandWorkers& operator= (const BandWorkers&) = delete;

    /** Starts `count` workers (0 = none); not on the audio thread. */
    void start (int count);
    void stop();
    [[nodiscard]] int size() const noexcept { return (int) threads.size(); }

    /** Audio thread: wakes the workers for the duration of a host call. */
    void beginCall() noexcept;
    void endCall() noexcept;
    [[nodiscard]] bool awake() const noexcept { return mode.load (std::memory_order_relaxed) == kSpin; }
    /** Jobs run by the workers and by the calling thread since start() (statistics, tests). */
    [[nodiscard]] long long jobsOnWorkers() const noexcept { return onWorkers.load (std::memory_order_relaxed); }
    [[nodiscard]] long long jobsOnCaller() const noexcept { return onCaller; }
    /** True while the workers are kept asleep after unprofitable calls (see the class comment). */
    [[nodiscard]] bool backedOff() const noexcept { return backoff > 0; }
    /** One host call was unprofitable: the caller waited for the workers more than 1.5 times as
        long as it worked itself. */
    static bool unprofitable (std::uint64_t callerWork, std::uint64_t callerWait) noexcept
    {
        return callerWork + callerWait > 0 && callerWait > callerWork + callerWork / 2;
    }
    static constexpr int kBadCallsToBackOff = 16, kBackOffCalls = 512;
    static constexpr std::uint64_t kSpinTicks = 60000; // about 20 us at a 3 GHz time-stamp counter
    /** Test hook: judges one host call as if the caller had worked and waited these times. */
    void judgeCall (std::uint64_t callerWork, std::uint64_t callerWait) noexcept;

    /** Audio thread: runs jobs 0 .. jobs - 1 (at most 255) on the workers and on the calling
        thread; returns when all have finished. Without awake workers it runs them in order here. */
    void run (int jobs, JobFn fn, void* context) noexcept;

private:
    static constexpr int kSleep = 0, kSpin = 1, kQuit = 2;
    void workerLoop() noexcept;
    bool claim (std::uint64_t& word, std::uint64_t gen) noexcept;
    static std::uint64_t pack (std::uint32_t gen, std::uint32_t count, std::uint32_t index) noexcept
    {
        return ((std::uint64_t) gen << 40) | ((std::uint64_t) (count & 0xFFu) << 32) | (std::uint64_t) index;
    }

    std::vector<std::thread> threads;
    std::atomic<int> mode { kSleep };
    alignas (64) std::atomic<std::uint64_t> work { 0 };
    alignas (64) std::atomic<int> done { 0 };
    alignas (64) std::atomic<int> sleepers { 0 }; // workers blocked on the job word
    int workerPriority = 0x7fffffff; // the caller's priority the workers were last given
    std::atomic<long long> onWorkers { 0 };
    long long onCaller = 0;
    JobFn jobFn = nullptr;
    void* jobContext = nullptr;
    std::uint32_t generation = 0;
    std::uint64_t callWork = 0, callWait = 0; // time-stamp counter ticks of the current host call
    int badCalls = 0, backoff = 0;
};

} // namespace zygote::distort::dsp

#if defined(_MSC_VER)
 #pragma warning(pop)
#endif
