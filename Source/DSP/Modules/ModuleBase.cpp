#include "DSP/Modules/ModuleBase.h"

#include <algorithm>
#include <cmath>

namespace zygote::distort::dsp
{
namespace
{
    constexpr double kGainTauS = 0.010;
    constexpr int kMaxCoreDelay = 16;
} // namespace

void ModuleBase::prepare (double sampleRate)
{
    fs = sampleRate > 0.0 ? sampleRate : 48000.0;
    const int capacity = std::max (kMaxCoreDelay, maxCoreDepth (fs));
    for (int c = 0; c < kMaxChannels; ++c)
    {
        padDelay[(std::size_t) c].prepare (capacity);
        dryDelay[(std::size_t) c].prepare (capacity);
        for (int p = 0; p < 2; ++p)
        {
            linPad[(std::size_t) p][(std::size_t) c].prepare (capacity);
            linDry[(std::size_t) p][(std::size_t) c].prepare (capacity);
        }
    }
    inGain.setTimeConstant (kGainTauS, fs);
    outGain.setTimeConstant (kGainTauS, fs);
    wet.setTimeConstant (kGainTauS, fs);
    drive.setTimeConstant (kGainTauS, fs);
    inGain.target = inGain.current = dbToAmplitude (common.inputDb);
    outGain.target = outGain.current = dbToAmplitude (common.outputDb);
    wet.target = wet.current = (common.bypass || soloBypassed) ? 0.0 : clamp01 (common.mix);
    drive.target = drive.current = common.driveDb + globalDrive;
    allocateModule();
    setStages (stages);
}

void ModuleBase::reset()
{
    for (int c = 0; c < kMaxChannels; ++c)
    {
        padDelay[(std::size_t) c].reset();
        dryDelay[(std::size_t) c].reset();
        for (int p = 0; p < 2; ++p)
        {
            linPad[(std::size_t) p][(std::size_t) c].reset();
            linDry[(std::size_t) p][(std::size_t) c].reset();
        }
    }
    inGain.snap();
    outGain.snap();
    wet.snap();
    drive.snap();
    activityIn = activityOut = 0.0;
    activityRatio = 1.0;
    resetModule();
}

void ModuleBase::setStages (int st) noexcept
{
    stages = std::clamp (st, 0, Oversampler::kMaxStages);
    factor = 1 << stages;
    osRate = fs * factor;
    prepareModule();
    updateDelays();
    reset();
}

void ModuleBase::updateDelays() noexcept
{
    const int k = coreDepth();
    for (int c = 0; c < kMaxChannels; ++c)
    {
        dryDelay[(std::size_t) c].setDelay (k);
        padDelay[(std::size_t) c].setDelay (k - coreDelayUsed() - postDelay());
        for (int p = 0; p < 2; ++p)
        {
            linDry[(std::size_t) p][(std::size_t) c].setDelay (k);
            linPad[(std::size_t) p][(std::size_t) c].setDelay (k - postDelay());
        }
    }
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
    const int nr = n * factor;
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
    beginBlock (io, numChannels, n, factor, ctl);
    // The padding depends on the algorithm's actual core delay (it may change with the type).
    for (int c = 0; c < kMaxChannels; ++c)
        padDelay[(std::size_t) c].setDelay (coreDepth() - coreDelayUsed() - postDelay());

    double inPower = 0.0, outPower = 0.0;
    for (int c = 0; c < std::min (numChannels, kMaxChannels); ++c)
    {
        double* x = io[c];
        auto& dd = dryDelay[(std::size_t) c];
        for (int j = 0; j < nr; ++j)
        {
            dryScratch[(std::size_t) j] = dd.process (x[j]);
            scratch[(std::size_t) j] = x[j] * inLane[(std::size_t) (j >> stages)];
            inPower += dryScratch[(std::size_t) j] * dryScratch[(std::size_t) j];
        }
        // An untargeted channel is a pure delay; the core still runs so that its state stays
        // continuous when the target changes back.
        pre (c, scratch.data(), nr, kMainPath);
        coreBlock (c, scratch.data(), n);
        padDelay[(std::size_t) c].process (scratch.data(), nr);
        post (c, scratch.data(), nr, kMainPath);
        const bool active = channelActive[(std::size_t) c];
        for (int j = 0; j < nr; ++j)
        {
            const int i = j >> stages;
            const double w = active ? wetLane[(std::size_t) i] : 0.0;
            const double y = scratch[(std::size_t) j] * outLane[(std::size_t) i];
            x[j] = dryScratch[(std::size_t) j] + w * (y - dryScratch[(std::size_t) j]);
            outPower += x[j] * x[j];
        }
    }
    // Smoothed over about 300 ms so that the meter shows the module's level change, not the
    // fluctuation of single 32-sample segments.
    const double a = std::exp (-(double) n / (0.3 * fs));
    activityIn = a * activityIn + inPower;
    activityOut = a * activityOut + outPower;
    activityRatio = activityIn > 1.0e-12 ? activityOut / activityIn : 1.0;
}

void ModuleBase::processLinear (double* const* io, int numChannels, int n, int path) noexcept
{
    n = std::min (n, kSubBlock);
    const int nr = n * factor;
    const int p = std::clamp (path, 0, 1);
    for (int c = 0; c < std::min (numChannels, kMaxChannels); ++c)
    {
        double* x = io[c];
        auto& dd = linDry[(std::size_t) p][(std::size_t) c];
        auto& pad = linPad[(std::size_t) p][(std::size_t) c];
        for (int j = 0; j < nr; ++j)
        {
            dryScratch[(std::size_t) j] = dd.process (x[j]);
            scratch[(std::size_t) j] = x[j] * inLane[(std::size_t) (j >> stages)];
        }
        pre (c, scratch.data(), nr, p);
        for (int j = 0; j < nr; ++j)
            scratch[(std::size_t) j] = pad.process (coreLinearSample (c, scratch[(std::size_t) j], j >> stages, p));
        post (c, scratch.data(), nr, p);
        const bool active = channelActive[(std::size_t) c];
        for (int j = 0; j < nr; ++j)
        {
            const int i = j >> stages;
            const double w = active ? wetLane[(std::size_t) i] : 0.0;
            const double y = scratch[(std::size_t) j] * outLane[(std::size_t) i];
            x[j] = dryScratch[(std::size_t) j] + w * (y - dryScratch[(std::size_t) j]);
        }
    }
}

void ModuleBase::passThrough (double* const* io, int numChannels, int n, int path) noexcept
{
    const int nr = std::min (n, kSubBlock) * factor;
    for (int c = 0; c < std::min (numChannels, kMaxChannels); ++c)
    {
        auto& d = path == kMainPath ? dryDelay[(std::size_t) c] : linDry[(std::size_t) std::clamp (path, 0, 1)][(std::size_t) c];
        double* x = io[c];
        for (int j = 0; j < nr; ++j)
            x[j] = d.process (x[j]);
    }
    if (path == kMainPath)
        activityRatio = 1.0;
}

} // namespace zygote::distort::dsp
