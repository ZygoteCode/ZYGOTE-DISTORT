#include "Plugin/AssistService.h"

#include "DSP/Core/Denormals.h"

#include <utility>

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #include <windows.h>
#endif

namespace zygote::distort
{
using namespace dsp::assist;

namespace
{
    constexpr double kCompareSeconds = 3.0; // of the signal, for the user's own setting

    /** The helper threads of a search stay behind the host's, like the service's own one. */
    void lowerThreadPriority()
    {
       #if JUCE_WINDOWS
        ::SetThreadPriority (::GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
       #endif
    }
}

AssistService::AssistService() : juce::Thread ("ZYGOTE DISTORT assistant") {}

AssistService::~AssistService()
{
    signalThreadShouldExit();
    stopJob.store (true);
    wake.signal();
    stopThread (8000);
}

void AssistService::submit (std::unique_ptr<Job> job)
{
    {
        const juce::ScopedLock sl (lock);
        pending = std::move (job);
        adapted.reset();
        found.reset();
        stopJob.store (true); // whatever runs now is out of date
        busy.store (true, std::memory_order_release);
        done.store (0.0f);
    }
    if (! isThreadRunning())
        startThread (juce::Thread::Priority::low);
    wake.signal();
}

void AssistService::adapt (Setting setting, Excerpt excerpt, double targetDb)
{
    auto j = std::make_unique<Job>();
    j->setting = std::move (setting);
    j->excerpt = std::move (excerpt);
    j->targetDb = targetDb;
    submit (std::move (j));
}

void AssistService::listen (ListenJob job, std::shared_ptr<const Excerpt> recording)
{
    auto j = std::make_unique<Job>();
    j->recording = std::move (recording);
    j->listen = std::make_unique<ListenJob> (std::move (job));
    submit (std::move (j));
}

void AssistService::cancel()
{
    const juce::ScopedLock sl (lock);
    pending.reset();
    adapted.reset();
    found.reset();
    stopJob.store (true);
    busy.store (false, std::memory_order_release);
}

std::optional<AdaptResult> AssistService::takeAdapt()
{
    const juce::ScopedLock sl (lock);
    return std::exchange (adapted, std::nullopt);
}

std::optional<AssistService::Proposals> AssistService::takeProposals()
{
    const juce::ScopedLock sl (lock);
    return std::exchange (found, std::nullopt);
}

void AssistService::run()
{
    const dsp::ScopedFlushDenormals ftz;
    while (! threadShouldExit())
    {
        std::unique_ptr<Job> job;
        {
            const juce::ScopedLock sl (lock);
            job = std::move (pending);
            if (job != nullptr)
                stopJob.store (false);
        }
        if (job == nullptr)
        {
            wake.wait (-1); // submit() and the destructor signal it
            continue;
        }
        if (job->listen != nullptr)
        {
            auto& l = *job->listen;
            l.enterThread = lowerThreadPriority;
            if (job->recording != nullptr)
            {
                if (profiled != job->recording)
                {
                    profile = referenceProfile (*job->recording);
                    profiled = job->recording;
                }
                l.reference = profile;
            }
            // Two threads where the computer has room for them; the host keeps the rest.
            const int threads = juce::SystemStats::getNumCpus() >= 8 ? 2 : 1;
            auto list = dsp::assist::listen (l, threads, [this] (float p) { done.store (0.97f * p); }, &stopJob);
            Proposals p;
            p.list = std::move (list);
            if (! stopJob.load())
            {
                Probe probe;
                const auto r = loudestStretch (l.excerpt, kCompareSeconds);
                p.current = probe.run (l.current, l.excerpt, r.start, r.length, true, &stopJob);
            }
            const juce::ScopedLock sl (lock);
            if (! stopJob.load() && pending == nullptr)
            {
                found = std::move (p);
                done.store (1.0f);
                busy.store (false, std::memory_order_release);
            }
        }
        else
        {
            Probe probe;
            const auto r = solveAdapt (probe, job->setting, job->excerpt, job->targetDb, &stopJob);
            const juce::ScopedLock sl (lock);
            if (! stopJob.load() && pending == nullptr)
            {
                adapted = r;
                done.store (1.0f);
                busy.store (false, std::memory_order_release);
            }
        }
    }
}

} // namespace zygote::distort
