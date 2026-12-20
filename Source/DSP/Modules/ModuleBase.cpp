#include "DSP/Modules/ModuleBase.h"

#include <cmath>

namespace zygote::distort::dsp
{
namespace
{
    constexpr double kGainTauS = 0.010;
    constexpr double kMaxLatencySamples = 256.0;
} // namespace

void ModuleBase::prepare (double sampleRate)
{
    fs = sampleRate > 0.0 ? sampleRate : 48000.0;
    for (auto& o : os)
        o.prepare (kSubBlock);
    for (auto& o : twinOs)
        o.prepare (kSubBlock);
    const int maxPad = kSubBlock * 8;
    for (int c = 0; c < kMaxChannels; ++c)
    {
        padDelay[(std::size_t) c].prepare (maxPad);
        twinPadDelay[(std::size_t) c].prepare (maxPad);
        dryDelay[(std::size_t) c].prepare ((int) kMaxLatencySamples);
        twinDryDelay[(std::size_t) c].prepare ((int) kMaxLatencySamples);
        twinCoreDelay[(std::size_t) c].prepare ((int) kMaxLatencySamples);
    }
    inGain.setTimeConstant (kGainTauS, fs);
    outGain.setTimeConstant (kGainTauS, fs);
    wet.setTimeConstant (kGainTauS, fs);
    drive.setTimeConstant (kGainTauS, fs);
    inGain.target = inGain.current = dbToAmplitude (common.inputDb);
    outGain.target = outGain.current = dbToAmplitude (common.outputDb);
    wet.target = wet.current = (common.bypass || soloBypassed) ? 0.0 : clamp01 (common.mix);
    drive.target = drive.current = common.driveDb + globalDrive;
    configureOversampling (stages, quality);
}

void ModuleBase::reset()
{
    for (auto& o : os)
        o.reset();
    for (auto& o : twinOs)
        o.reset();
    for (int c = 0; c < kMaxChannels; ++c)
    {
        padDelay[(std::size_t) c].reset();
        twinPadDelay[(std::size_t) c].reset();
        dryDelay[(std::size_t) c].reset();
        twinDryDelay[(std::size_t) c].reset();
        twinCoreDelay[(std::size_t) c].reset();
    }
    inGain.snap();
    outGain.snap();
    wet.snap();
    drive.snap();
    activityIn = activityOut = 0.0;
    activityRatio = 1.0;
    resetModule();
}

int ModuleBase::latencyFor (int st, OversamplingQuality q) const noexcept
{
    const int f = 1 << std::clamp (st, 0, Oversampler::kMaxStages);
    const int k = coreDepth();
    return Oversampler::latencyFor (st, q) + (k + f - 1) / f;
}

void ModuleBase::updateLatency() noexcept
{
    latency = latencyFor (stages, quality);
    const int padded = ((coreDepth() + factor - 1) / factor) * factor;
    for (int c = 0; c < kMaxChannels; ++c)
    {
        dryDelay[(std::size_t) c].setDelay (latency);
        twinDryDelay[(std::size_t) c].setDelay (latency);
        twinCoreDelay[(std::size_t) c].setDelay (latency);
        padDelay[(std::size_t) c].setDelay (padded - coreDelayUsed());
        twinPadDelay[(std::size_t) c].setDelay (padded);
    }
}

void ModuleBase::configureOversampling (int st, OversamplingQuality q)
{
    stages = std::clamp (st, 0, Oversampler::kMaxStages);
    quality = q;
    factor = 1 << stages;
    osRate = fs * factor;
    for (auto& o : os)
        o.configure (stages, quality);
    for (auto& o : twinOs)
        o.configure (stages, quality);
    prepareModule();
    updateLatency();
    reset();
}

void ModuleBase::setCommon (const ModuleCommonParams& p, double globalDriveDb, bool soloBypass) noexcept
{
    common = p;
    globalDrive = globalDriveDb;
    soloBypassed = soloBypass;
    inGain.target = dbToAmplitude (std::clamp (p.inputDb, -36.0, 36.0));
    outGain.target = dbToAmplitude (std::clamp (p.outputDb, -36.0, 36.0));
    wet.target = (p.bypass || soloBypass) ? 0.0 : clamp01 (p.mix);
    drive.target = std::clamp (p.driveDb + globalDriveDb, -24.0, 48.0);
    channelActive[0] = p.target != ChannelTarget::Second;
    channelActive[1] = p.target != ChannelTarget::First;
}

void ModuleBase::process (double* const* io, int numChannels, int n, const ModuleControl& ctl) noexcept
{
    n = std::min (n, kSubBlock);
    for (int i = 0; i < n; ++i)
    {
        inLane[(std::size_t) i] = inGain.step();
        outLane[(std::size_t) i] = outGain.step();
        wetLane[(std::size_t) i] = wet.step();
        const double base = drive.step();
        for (int c = 0; c < kMaxChannels; ++c)
        {
            const double d = std::clamp (base + ctl.driveOffsetDb[(std::size_t) c][(std::size_t) i], -36.0, 60.0);
            if (d != lastDriveDb[(std::size_t) c])
            {
                lastDriveDb[(std::size_t) c] = d;
                lastDriveLin[(std::size_t) c] = dbToAmplitude (d);
            }
            driveDb[(std::size_t) c][(std::size_t) i] = d;
            driveLin[(std::size_t) c][(std::size_t) i] = lastDriveLin[(std::size_t) c];
        }
    }
    for (int c = 0; c < kMaxChannels; ++c)
    {
        chDriveDb[(std::size_t) c] = ctl.channelDriveDb[(std::size_t) c];
        chBias[(std::size_t) c] = ctl.channelBias[(std::size_t) c];
    }
    // The padding depends on the algorithm's actual core delay (it may change with the type).
    const int padded = ((coreDepth() + factor - 1) / factor) * factor;
    beginBlock (io, numChannels, n, ctl);
    for (int c = 0; c < kMaxChannels; ++c)
        padDelay[(std::size_t) c].setDelay (padded - coreDelayUsed());

    double inPower = 0.0, outPower = 0.0;
    for (int c = 0; c < std::min (numChannels, kMaxChannels); ++c)
    {
        double* x = io[c];
        auto& dd = dryDelay[(std::size_t) c];
        for (int i = 0; i < n; ++i)
        {
            dryScratch[(std::size_t) i] = dd.process (x[i]);
            scratch[(std::size_t) i] = x[i] * inLane[(std::size_t) i];
            // Activity compares the output with the input aligned to it (delayed by the latency).
            inPower += dryScratch[(std::size_t) i] * dryScratch[(std::size_t) i];
        }
        if (! channelActive[(std::size_t) c])
        {
            // Untargeted channel: the module is a pure delay here. The core still runs so its
            // state stays continuous when the target changes back.
        }
        pre (c, scratch.data(), n, false);
        double* up = os[(std::size_t) c].upsample (scratch.data(), n);
        coreBlock (c, up, n);
        padDelay[(std::size_t) c].process (up, n * factor);
        os[(std::size_t) c].downsample (up, scratch.data(), n);
        post (c, scratch.data(), n, false);
        const bool active = channelActive[(std::size_t) c];
        for (int i = 0; i < n; ++i)
        {
            const double w = active ? wetLane[(std::size_t) i] : 0.0;
            const double y = scratch[(std::size_t) i] * outLane[(std::size_t) i];
            x[i] = dryScratch[(std::size_t) i] + w * (y - dryScratch[(std::size_t) i]);
            outPower += x[i] * x[i];
        }
    }
    // Smoothed over about 300 ms so that the meter shows the module's level change, not the
    // fluctuation of single 32-sample segments.
    const double a = std::exp (-(double) n / (0.3 * fs));
    activityIn = a * activityIn + inPower;
    activityOut = a * activityOut + outPower;
    activityRatio = activityIn > 1.0e-12 ? activityOut / activityIn : 1.0;
}

void ModuleBase::passThrough (double* const* w, double* const* t, int numChannels, int n) noexcept
{
    for (int c = 0; c < std::min (numChannels, kMaxChannels); ++c)
        for (int i = 0; i < n; ++i)
        {
            w[c][i] = dryDelay[(std::size_t) c].process (w[c][i]);
            t[c][i] = twinDryDelay[(std::size_t) c].process (t[c][i]);
        }
    activityRatio = 1.0;
}

void ModuleBase::processLinear (double* const* io, int numChannels, int n) noexcept
{
    n = std::min (n, kSubBlock);
    for (int c = 0; c < std::min (numChannels, kMaxChannels); ++c)
    {
        double* x = io[c];
        auto& dd = twinDryDelay[(std::size_t) c];
        for (int i = 0; i < n; ++i)
        {
            dryScratch[(std::size_t) i] = dd.process (x[i]);
            scratch[(std::size_t) i] = x[i] * inLane[(std::size_t) i];
        }
        pre (c, scratch.data(), n, true);
        if (twinOversampled())
        {
            double* up = twinOs[(std::size_t) c].upsample (scratch.data(), n);
            auto& pad = twinPadDelay[(std::size_t) c];
            for (int j = 0; j < n * factor; ++j)
                up[j] = pad.process (coreLinearSample (c, up[j], j / factor));
            twinOs[(std::size_t) c].downsample (up, scratch.data(), n);
        }
        else
        {
            twinCoreDelay[(std::size_t) c].process (scratch.data(), n);
            coreLinear (c, scratch.data(), n);
        }
        post (c, scratch.data(), n, true);
        const bool active = channelActive[(std::size_t) c];
        for (int i = 0; i < n; ++i)
        {
            const double w = active ? wetLane[(std::size_t) i] : 0.0;
            const double y = scratch[(std::size_t) i] * outLane[(std::size_t) i];
            x[i] = dryScratch[(std::size_t) i] + w * (y - dryScratch[(std::size_t) i]);
        }
    }
}

} // namespace zygote::distort::dsp
