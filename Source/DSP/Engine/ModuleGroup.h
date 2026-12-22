#pragma once

#include "DSP/Filters/Svf.h"
#include "DSP/Modules/ModuleBase.h"

#include <array>

namespace zygote::distort::dsp
{
/** Runs modules at one oversampled rate (docs/ARCHITECTURE.md 2.5): one upsample at the group
    input and one downsample at its output for all members, for the processed signal (w) and for
    its linear reference (t). Serial groups chain their members; parallel groups feed every member
    with the same input and sum the aligned outputs.

    Latency (base samples) = L_os(S) + (D + P) / F, with D = the members' depths in samples at the
    group rate (sum, or maximum in parallel), P the pad that makes D + P a multiple of F.

    Per member: Harmonics (scale of the member's own generated part), Low Preserve (no generated
    part below a frequency) and the solo monitor of the member's generated part. They need the
    member's linear response to its actual input (ModuleBase kOwnPath): computed only when used.

    When every member is quiet (bypassed or at mix 0, faded out) the group is not processed: its
    output is its input delayed by the group latency (bit-exact, no oversampling filters, no CPU).
    Leaving and entering that state is crossfaded over one sub-block; on leaving it, the
    oversampled path first runs for the group latency so that its filters hold real signal. */
class ModuleGroup
{
public:
    static constexpr int kMaxMembers = kNumModules;

    struct MemberControl
    {
        double harmonics = 1.0;      // 0..2
        double lowPreserveHz = 0.0;  // 0 = off
        bool monitor = false;        // write this member's generated part to the monitor output
    };

    void prepare (double baseRate);
    void reset() noexcept;

    /** Members in processing order, the group rate (stages) and the filter quality. Sets every
        member's rate and resets the states; never allocates. */
    void configure (ModuleBase* const* members, const ModuleId* ids, int count, int stages, OversamplingQuality quality,
                    bool parallel, bool zeroLatency = false) noexcept;

    [[nodiscard]] int getLatency() const noexcept { return latency; }
    [[nodiscard]] int getCount() const noexcept { return count; }
    [[nodiscard]] int getStages() const noexcept { return stages; }
    [[nodiscard]] bool isParallel() const noexcept { return parallel; }
    [[nodiscard]] ModuleId memberId (int k) const noexcept { return ids[(std::size_t) k]; }
    [[nodiscard]] bool contains (ModuleId id) const noexcept;
    /** Latency of a group with these members' depths, without configuring it. Zero Latency: the
        (minimum-phase) filters' group delay is not compensated, only the cores' depth counts. */
    static int latencyFor (const int* depths, int count, int stages, OversamplingQuality quality, bool parallel,
                           bool zeroLatency = false) noexcept;

    void setMemberControl (int k, const MemberControl& mc) noexcept { control[(std::size_t) k] = mc; }

    /** n base-rate samples of w and t in place; monitor (if not null) receives the monitored
        member's generated part, aligned with the group output (zeros when none is monitored). */
    void process (double* const* w, double* const* t, int numChannels, int n, const ModuleControl& ctl,
                  double* const* monitor) noexcept;

private:
    void runMember (int k, double* const* upW, double* const* upT, int C, int n, const ModuleControl& ctl, double* const* monAcc) noexcept;
    void processActive (double* const* w, double* const* t, int C, int n, const ModuleControl& ctl, double* const* monitor) noexcept;

    enum class QuietState
    {
        Unknown,
        Active,
        FadingOut,
        Quiet,
        Warming,
        FadingIn
    };
    QuietState quietState = QuietState::Unknown;
    int quietCount = 0;
    std::array<DelayLine, kMaxChannels> quietW {}, quietT {};

    double fs = 48000.0;
    int count = 0, stages = 0, factor = 1, latency = 0, depth = 0, pad = 0;
    bool parallel = false;
    OversamplingQuality quality = OversamplingQuality::High;
    std::array<ModuleBase*, kMaxMembers> members {};
    std::array<ModuleId, kMaxMembers> ids {};
    std::array<MemberControl, kMaxMembers> control {};

    std::array<Oversampler, kMaxChannels> os {}, osMon {}; // os: processed path and linear reference together
    std::array<DelayLine, kMaxChannels> padW {}, padT {}, padMon {};
    // Parallel members: aligned to the deepest member.
    std::array<std::array<DelayLine, kMaxChannels>, kMaxMembers> alignW {}, alignT {}, alignMon {};
    std::array<std::array<ButterworthFilter, kMaxChannels>, kMaxMembers> lowKeep {};
    std::array<double, kMaxMembers> appliedLowKeep {};

    using RateBuffer = std::array<double, kSubBlock * kMaxFactor>;
    std::array<RateBuffer, kMaxChannels> ownBuf {}, monBuf {}, inW {}, inT {}, sumW {}, sumT {}, sumMon {};
};

} // namespace zygote::distort::dsp
