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
    or without workers. Workers spin (with a pause instruction) only between beginCall() and
    endCall(), i.e. while the engine is inside a host call, and otherwise sleep on an atomic wait.
    They run with flush-to-zero and denormals-are-zero, like the audio thread. */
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
    int workerPriority = 0x7fffffff; // the caller's priority the workers were last given
    std::atomic<long long> onWorkers { 0 };
    long long onCaller = 0;
    JobFn jobFn = nullptr;
    void* jobContext = nullptr;
    std::uint32_t generation = 0;
};

} // namespace zygote::distort::dsp

#if defined(_MSC_VER)
 #pragma warning(pop)
#endif
