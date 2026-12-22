#include "DSP/Engine/ModuleGroup.h"

namespace zygote::distort::dsp
{
namespace
{
    constexpr int kMaxPad = kMaxFactor + 64;
} // namespace

void ModuleGroup::prepare (double baseRate)
{
    fs = baseRate > 0.0 ? baseRate : 48000.0;
    for (int c = 0; c < kMaxChannels; ++c)
    {
        os[(std::size_t) c].prepare (kSubBlock);
        osMon[(std::size_t) c].prepare (kSubBlock);
        padW[(std::size_t) c].prepare (kMaxPad);
        padT[(std::size_t) c].prepare (kMaxPad);
        padMon[(std::size_t) c].prepare (kMaxPad);
        quietW[(std::size_t) c].prepare (512);
        quietT[(std::size_t) c].prepare (512);
        for (int k = 0; k < kMaxMembers; ++k)
        {
            alignW[(std::size_t) k][(std::size_t) c].prepare (32);
            alignT[(std::size_t) k][(std::size_t) c].prepare (32);
            alignMon[(std::size_t) k][(std::size_t) c].prepare (32);
        }
    }
    configure (members.data(), ids.data(), count, stages, quality, parallel);
}

void ModuleGroup::reset() noexcept
{
    for (int c = 0; c < kMaxChannels; ++c)
    {
        os[(std::size_t) c].reset();
        osMon[(std::size_t) c].reset();
        padW[(std::size_t) c].reset();
        padT[(std::size_t) c].reset();
        padMon[(std::size_t) c].reset();
        quietW[(std::size_t) c].reset();
        quietT[(std::size_t) c].reset();
        for (int k = 0; k < kMaxMembers; ++k)
        {
            alignW[(std::size_t) k][(std::size_t) c].reset();
            alignT[(std::size_t) k][(std::size_t) c].reset();
            alignMon[(std::size_t) k][(std::size_t) c].reset();
            lowKeep[(std::size_t) k][(std::size_t) c].reset();
        }
    }
}

int ModuleGroup::latencyFor (const int* depths, int n, int st, OversamplingQuality q, bool par, bool zero) noexcept
{
    int d = 0;
    for (int k = 0; k < n; ++k)
        d = par ? std::max (d, depths[k]) : d + depths[k];
    const int f = 1 << std::clamp (st, 0, Oversampler::kMaxStages);
    const int padded = (d + f - 1) / f * f;
    return (zero ? 0 : Oversampler::latencyFor (st, q)) + padded / f;
}

bool ModuleGroup::contains (ModuleId id) const noexcept
{
    for (int k = 0; k < count; ++k)
        if (ids[(std::size_t) k] == id)
            return true;
    return false;
}

void ModuleGroup::configure (ModuleBase* const* m, const ModuleId* id, int n, int st, OversamplingQuality q, bool par, bool zero) noexcept
{
    count = std::clamp (n, 0, kMaxMembers);
    stages = std::clamp (st, 0, Oversampler::kMaxStages);
    factor = 1 << stages;
    quality = q;
    parallel = par;
    std::array<int, kMaxMembers> depths {};
    for (int k = 0; k < count; ++k)
    {
        members[(std::size_t) k] = m[k];
        ids[(std::size_t) k] = id[k];
        members[(std::size_t) k]->setZeroLatency (zero);
        members[(std::size_t) k]->setStages (stages);
        depths[(std::size_t) k] = members[(std::size_t) k]->latencyAtRate();
    }
    depth = 0;
    for (int k = 0; k < count; ++k)
        depth = parallel ? std::max (depth, depths[(std::size_t) k]) : depth + depths[(std::size_t) k];
    pad = (depth + factor - 1) / factor * factor - depth;
    latency = latencyFor (depths.data(), count, stages, quality, parallel, zero);
    for (int c = 0; c < kMaxChannels; ++c)
    {
        os[(std::size_t) c].configure (stages, quality);
        osMon[(std::size_t) c].configure (stages, quality);
        padW[(std::size_t) c].setDelay (pad);
        padT[(std::size_t) c].setDelay (pad);
        quietW[(std::size_t) c].setDelay (latency);
        quietT[(std::size_t) c].setDelay (latency);
        for (int k = 0; k < count; ++k)
        {
            const int a = parallel ? depth - depths[(std::size_t) k] : 0;
            alignW[(std::size_t) k][(std::size_t) c].setDelay (a);
            alignT[(std::size_t) k][(std::size_t) c].setDelay (a);
            alignMon[(std::size_t) k][(std::size_t) c].setDelay (a);
        }
    }
    appliedLowKeep.fill (-1.0);
    quietState = QuietState::Unknown;
    reset();
}

void ModuleGroup::runMember (int k, double* const* upW, double* const* upT, int C, int n, const ModuleControl& ctl,
                             double* const* monAcc) noexcept
{
    auto* m = members[(std::size_t) k];
    const auto& mc = control[(std::size_t) k];
    const int nr = n * factor;
    if (m->isQuiet())
    {
        // Bypassed (or mix 0) and faded out: the output is the delayed input on every path.
        m->passThrough (upW, C, n, kMainPath);
        m->passThrough (upT, C, n, kTwinPath);
        return;
    }
    const bool keep = mc.lowPreserveHz >= 20.0;
    const bool needOwn = mc.harmonics != 1.0 || keep || mc.monitor;
    if (needOwn)
        for (int c = 0; c < C; ++c)
            std::copy (upW[c], upW[c] + nr, ownBuf[(std::size_t) c].begin());
    m->process (upW, C, n, ctl);
    m->processLinear (upT, C, n, kTwinPath);
    if (! needOwn)
        return;
    double* own[kMaxChannels] = { ownBuf[0].data(), ownBuf[1].data() };
    m->processLinear (own, C, n, kOwnPath);
    if (keep && mc.lowPreserveHz != appliedLowKeep[(std::size_t) k])
    {
        appliedLowKeep[(std::size_t) k] = mc.lowPreserveHz;
        const double rate = fs * factor;
        for (int c = 0; c < kMaxChannels; ++c)
            lowKeep[(std::size_t) k][(std::size_t) c].setup (true, 4, std::clamp (mc.lowPreserveHz, 20.0, 0.45 * rate), rate);
    }
    const double h = std::clamp (mc.harmonics, 0.0, 2.0);
    // Monitoring alone (harmonics 1, no low preserve) only reads the main path: it stays
    // untouched to the bit, so an analysis view never changes what is heard.
    const bool modify = mc.harmonics != 1.0 || keep;
    for (int c = 0; c < C; ++c)
    {
        auto& hp = lowKeep[(std::size_t) k][(std::size_t) c];
        for (int j = 0; j < nr; ++j)
        {
            // This member's own generated part: its output minus its linear response to the same input.
            double g = upW[c][j] - own[c][j];
            if (keep)
                g = hp.process (g);
            g *= h;
            if (modify)
                upW[c][j] = own[c][j] + g;
            if (mc.monitor && monAcc != nullptr)
                monAcc[c][j] += g;
        }
    }
}

void ModuleGroup::process (double* const* w, double* const* t, int numChannels, int n, const ModuleControl& ctl,
                           double* const* monitor) noexcept
{
    n = std::min (n, kSubBlock);
    const int C = std::clamp (numChannels, 1, kMaxChannels);
    bool allQuiet = true;
    for (int k = 0; k < count; ++k)
        allQuiet = allQuiet && members[(std::size_t) k]->isQuiet();

    // The integer-delay path is always fed, so either path can take over at any time.
    double qw[kMaxChannels][kSubBlock] {}, qt[kMaxChannels][kSubBlock] {};
    for (int c = 0; c < C; ++c)
        for (int i = 0; i < n; ++i)
        {
            qw[c][i] = quietW[(std::size_t) c].process (w[c][i]);
            qt[c][i] = quietT[(std::size_t) c].process (t[c][i]);
        }
    switch (quietState)
    {
        case QuietState::Unknown:
            quietState = allQuiet ? QuietState::Quiet : QuietState::Active;
            break;
        case QuietState::Active:
            if (allQuiet)
            {
                quietState = QuietState::FadingOut;
                quietCount = 0;
            }
            break;
        case QuietState::FadingOut:
        case QuietState::FadingIn:
            break;
        case QuietState::Quiet:
            if (! allQuiet)
            {
                // Leave the quiet state: the oversampled path starts from silence and must run for
                // the group latency before it can be heard.
                for (int c = 0; c < kMaxChannels; ++c)
                {
                    os[(std::size_t) c].reset();
                    osMon[(std::size_t) c].reset();
                    padW[(std::size_t) c].reset();
                    padT[(std::size_t) c].reset();
                    padMon[(std::size_t) c].reset();
                }
                quietState = QuietState::Warming;
                quietCount = latency + kSubBlock;
            }
            break;
        case QuietState::Warming:
            if (allQuiet)
                quietState = QuietState::Quiet;
            break;
    }
    if (quietState == QuietState::Quiet)
    {
        for (int c = 0; c < C; ++c)
        {
            std::copy (qw[c], qw[c] + n, w[c]);
            std::copy (qt[c], qt[c] + n, t[c]);
            if (monitor != nullptr)
                std::fill (monitor[c], monitor[c] + n, 0.0);
        }
        return;
    }
    processActive (w, t, C, n, ctl, monitor);
    if (quietState == QuietState::Active)
        return;
    // Crossfades and warm-up between the two paths (gain g of the processed path).
    for (int i = 0; i < n; ++i)
    {
        double g = 1.0;
        if (quietState == QuietState::Warming)
        {
            g = 0.0;
            if (--quietCount <= 0)
            {
                quietState = QuietState::FadingIn;
                quietCount = 0;
            }
        }
        else if (quietState == QuietState::FadingIn)
        {
            g = (double) ++quietCount / (double) kSubBlock;
            if (quietCount >= kSubBlock)
                quietState = QuietState::Active;
        }
        else if (quietState == QuietState::FadingOut)
        {
            g = 1.0 - (double) ++quietCount / (double) kSubBlock;
            if (quietCount >= kSubBlock)
            {
                quietState = QuietState::Quiet;
                g = 0.0;
            }
        }
        for (int c = 0; c < C; ++c)
        {
            w[c][i] = qw[c][i] + g * (w[c][i] - qw[c][i]);
            t[c][i] = qt[c][i] + g * (t[c][i] - qt[c][i]);
            if (monitor != nullptr)
                monitor[c][i] *= g;
        }
    }
}

void ModuleGroup::processActive (double* const* w, double* const* t, int C, int n, const ModuleControl& ctl,
                                 double* const* monitor) noexcept
{
    const int nr = n * factor;
    double* upW[kMaxChannels] {};
    double* upT[kMaxChannels] {};
    for (int c = 0; c < C; ++c)
    {
        os[(std::size_t) c].upsample2 (w[c], t[c], n, upW[c], upT[c]); // both paths, identical filters
    }
    int monitored = -1;
    for (int k = 0; k < count; ++k)
        if (control[(std::size_t) k].monitor)
            monitored = k;
    double* mon[kMaxChannels] = { monBuf[0].data(), monBuf[1].data() };
    if (monitored >= 0)
        for (int c = 0; c < C; ++c)
            std::fill (monBuf[(std::size_t) c].begin(), monBuf[(std::size_t) c].begin() + nr, 0.0);

    if (! parallel)
    {
        for (int k = 0; k < count; ++k)
            runMember (k, upW, upT, C, n, ctl, monitored >= 0 ? mon : nullptr);
        if (monitored >= 0)
        {
            // The monitored part is taken at its member's output: it still has to traverse the
            // following members' depth (and the group pad) to line up with the group output.
            int rest = 0;
            for (int k = monitored + 1; k < count; ++k)
                rest += members[(std::size_t) k]->latencyAtRate();
            for (int c = 0; c < C; ++c)
                padMon[(std::size_t) c].setDelay (rest + pad);
        }
    }
    else
    {
        for (int c = 0; c < C; ++c)
        {
            std::fill (sumW[(std::size_t) c].begin(), sumW[(std::size_t) c].begin() + nr, 0.0);
            std::fill (sumT[(std::size_t) c].begin(), sumT[(std::size_t) c].begin() + nr, 0.0);
            std::fill (sumMon[(std::size_t) c].begin(), sumMon[(std::size_t) c].begin() + nr, 0.0);
        }
        for (int k = 0; k < count; ++k)
        {
            for (int c = 0; c < C; ++c)
            {
                std::copy (upW[c], upW[c] + nr, inW[(std::size_t) c].begin());
                std::copy (upT[c], upT[c] + nr, inT[(std::size_t) c].begin());
            }
            double* pw[kMaxChannels] = { inW[0].data(), inW[1].data() };
            double* pt[kMaxChannels] = { inT[0].data(), inT[1].data() };
            const bool isMon = k == monitored;
            if (isMon)
                for (int c = 0; c < C; ++c)
                    std::fill (monBuf[(std::size_t) c].begin(), monBuf[(std::size_t) c].begin() + nr, 0.0);
            runMember (k, pw, pt, C, n, ctl, isMon ? mon : nullptr);
            for (int c = 0; c < C; ++c)
                for (int j = 0; j < nr; ++j)
                {
                    sumW[(std::size_t) c][(std::size_t) j] += alignW[(std::size_t) k][(std::size_t) c].process (pw[c][j]);
                    sumT[(std::size_t) c][(std::size_t) j] += alignT[(std::size_t) k][(std::size_t) c].process (pt[c][j]);
                    if (isMon)
                        sumMon[(std::size_t) c][(std::size_t) j] += alignMon[(std::size_t) k][(std::size_t) c].process (mon[c][j]);
                }
        }
        for (int c = 0; c < C; ++c)
        {
            std::copy (sumW[(std::size_t) c].begin(), sumW[(std::size_t) c].begin() + nr, upW[c]);
            std::copy (sumT[(std::size_t) c].begin(), sumT[(std::size_t) c].begin() + nr, upT[c]);
            if (monitored >= 0)
            {
                std::copy (sumMon[(std::size_t) c].begin(), sumMon[(std::size_t) c].begin() + nr, mon[c]);
                padMon[(std::size_t) c].setDelay (pad);
            }
        }
    }

    for (int c = 0; c < C; ++c)
    {
        padW[(std::size_t) c].process (upW[c], nr);
        padT[(std::size_t) c].process (upT[c], nr);
        os[(std::size_t) c].downsample2 (upW[c], upT[c], w[c], t[c], n);
        if (monitor != nullptr)
        {
            if (monitored >= 0)
            {
                padMon[(std::size_t) c].process (mon[c], nr);
                osMon[(std::size_t) c].downsample (mon[c], monitor[c], n);
            }
            else
            {
                std::fill (monitor[c], monitor[c] + n, 0.0);
            }
        }
    }
}

} // namespace zygote::distort::dsp
