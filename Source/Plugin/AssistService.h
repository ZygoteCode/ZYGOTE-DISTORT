#pragma once

#include <juce_core/juce_core.h>

#include "DSP/Assist/Listen.h"

#include <atomic>
#include <memory>
#include <optional>
#include <vector>

namespace zygote::distort
{
/** The background thread of ADAPT and LISTEN: one job at a time, the latest request replaces the
    running one. The audio thread is never involved; the engines used for the measurements live only
    while there is work. All public functions are for the message thread. */
class AssistService final : private juce::Thread
{
public:
    AssistService();
    ~AssistService() override;

    void adapt (dsp::assist::Setting setting, dsp::assist::Excerpt excerpt, double targetDb);
    /** recording: what Goal::Reference compares with (its loudest seconds; profiled here, once). */
    void listen (dsp::assist::ListenJob job, std::shared_ptr<const dsp::assist::Excerpt> recording = nullptr);
    void cancel();

    [[nodiscard]] bool isBusy() const noexcept { return busy.load (std::memory_order_acquire); }
    [[nodiscard]] float progress() const noexcept { return done.load (std::memory_order_relaxed); }

    /** Results, handed over once. */
    std::optional<dsp::assist::AdaptResult> takeAdapt();
    struct Proposals
    {
        std::vector<dsp::assist::Proposal> list;
        dsp::assist::Measure current; // the user's own setting on the same signal
    };
    std::optional<Proposals> takeProposals();

private:
    struct Job
    {
        std::unique_ptr<dsp::assist::ListenJob> listen;
        std::shared_ptr<const dsp::assist::Excerpt> recording;
        dsp::assist::Setting setting;
        dsp::assist::Excerpt excerpt;
        double targetDb = 0.0;
    };
    void submit (std::unique_ptr<Job> job);
    void run() override;

    juce::CriticalSection lock;
    juce::WaitableEvent wake;
    std::unique_ptr<Job> pending;
    std::optional<dsp::assist::AdaptResult> adapted;
    std::optional<Proposals> found;
    std::atomic<bool> stopJob { false }, busy { false };
    std::atomic<float> done { 0.0f };

    // The service's own thread only: the profile of the last recording.
    std::shared_ptr<const dsp::assist::Excerpt> profiled;
    dsp::assist::Measure profile;
};

} // namespace zygote::distort
