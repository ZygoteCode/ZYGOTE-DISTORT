#include "DSP/Engine/Modulation.h"

#include <algorithm>
#include <cmath>

namespace zygote::distort::dsp
{
const char* modSourceName (ModSource s) noexcept
{
    switch (s)
    {
        case ModSource::None:      return "None";
        case ModSource::Lfo1:      return "LFO 1";
        case ModSource::Lfo2:      return "LFO 2";
        case ModSource::Envelope:  return "Envelope";
        case ModSource::Sequencer: return "Sequencer";
        case ModSource::Velocity:  return "Velocity";
        case ModSource::Gate:      return "Gate";
        case ModSource::Note:      return "Note";
        case ModSource::Count:     break;
    }
    return "None";
}

namespace
{
    struct Division
    {
        const char* name;
        double beats;
    };
    constexpr Division kDivisions[kSyncDivisions] = {
        { "4 Bars", 16.0 }, { "2 Bars", 8.0 },   { "1 Bar", 4.0 },          { "1/2", 2.0 },   { "1/2 D", 3.0 },   { "1/2 T", 4.0 / 3.0 },
        { "1/4", 1.0 },     { "1/4 D", 1.5 },    { "1/4 T", 2.0 / 3.0 },    { "1/8", 0.5 },   { "1/8 D", 0.75 },  { "1/8 T", 1.0 / 3.0 },
        { "1/16", 0.25 },   { "1/16 D", 0.375 }, { "1/16 T", 1.0 / 6.0 },   { "1/32", 0.125 },
    };
} // namespace

const char* syncDivisionName (int d) noexcept { return kDivisions[std::clamp (d, 0, kSyncDivisions - 1)].name; }
double syncDivisionBeats (int d) noexcept { return kDivisions[std::clamp (d, 0, kSyncDivisions - 1)].beats; }

const std::vector<std::string>& modDestinationIds()
{
    static const std::vector<std::string> ids {
    "inputGain", "outputGain", "mix", "globalDrive", "ceiling", "stereoLink", "harmonicSpread", "channelOffset",
    "laneBalance", "sendAmount", "returnAmount", "feedback", "feedbackTone", "budget", "conflictThreshold",
    "dynamicsAmount", "attackDrive", "sustainDrive", "lowLevel", "peakGuard", "transientAmount", "harmonics",
    "lowPreserve", "hEqTilt", "hEqLowCut", "hEqHighCut", "preHpFreq", "preLpFreq", "preLsFreq", "preLsGain",
    "preB1Freq", "preB1Gain", "preB1Q", "preB2Freq", "preB2Gain", "preB2Q", "preHsFreq", "preHsGain", "preTilt",
    "postHpFreq", "postLpFreq", "postLsFreq", "postLsGain", "postB1Freq", "postB1Gain", "postB1Q", "postB2Freq",
    "postB2Gain", "postB2Q", "postHsFreq", "postHsGain", "postTilt", "geq01", "geq02", "geq03", "geq04", "geq05",
    "geq06", "geq07", "geq08", "geq09", "geq10", "geq11", "geq12", "geq13", "geq14", "geq15", "geq16", "geq17",
    "geq18", "geq19", "geq20", "geq21", "geq22", "geq23", "geq24", "geq25", "geq26", "geq27", "geq28", "geq29",
    "geq30", "geq31", "deq1Freq", "deq1Q", "deq1Range", "deq1Thresh", "deq1Attack", "deq1Release", "deq2Freq",
    "deq2Q", "deq2Range", "deq2Thresh", "deq2Attack", "deq2Release", "deq3Freq", "deq3Q", "deq3Range", "deq3Thresh",
    "deq3Attack", "deq3Release", "deq4Freq", "deq4Q", "deq4Range", "deq4Thresh", "deq4Attack", "deq4Release",
    "cabMix", "distInput", "distDrive", "distOutput", "distMix", "distHarm", "distLowKeep", "drvInput", "drvDrive",
    "drvOutput", "drvMix", "drvHarm", "drvLowKeep", "excInput", "excDrive", "excOutput", "excMix", "excHarm",
    "excLowKeep", "satInput", "satDrive", "satOutput", "satMix", "satHarm", "satLowKeep", "distThreshold", "distBias",
    "distSymmetry", "distShape", "distKnee", "distFeedback", "distFbTone", "distDynamics", "distTransient",
    "distDensity", "distEvenOdd", "distCeiling", "distTone", "distBits", "distRate", "distRing", "distH2", "distH3",
    "distH4", "distH5", "distH6", "drvStageGain", "drvBias", "drvHeadroom", "drvLoad", "drvTone", "drvPresence",
    "drvLow", "drvHigh", "drvCompression", "drvSag", "drvFeedback", "drvCoupling", "excAmount", "excOrder",
    "excEvenOdd", "excShift", "excWidth", "excDensity", "excDynamic", "excTransient", "excSaturation", "excSoftness",
    "satAmount", "satBias", "satBalance", "satDensity", "satSoftness", "satHeadroom", "satTilt", "satLowSat",
    "satHighSat", "satDynamic", "satNoise", "b1Drive", "b1Mix", "b1Output", "b2Drive", "b2Mix", "b2Output", "b3Drive",
    "b3Mix", "b3Output", "b4Drive", "b4Mix", "b4Output", "b5Drive", "b5Mix", "b5Output", "b6Drive", "b6Mix",
    "b6Output", "b7Drive", "b7Mix", "b7Output", "b8Drive", "b8Mix", "b8Output", "morph",
    };
    return ids;
}

const std::vector<int>& modDestinationTableIndex()
{
    static const std::vector<int> index = [] {
        std::vector<int> v;
        for (const auto& id : modDestinationIds())
            v.push_back (findParam (id));
        return v;
    }();
    return index;
}

double toNormalised (const ParamSpec& p, double v) noexcept
{
    const double lo = p.min, hi = p.max;
    if (! (hi > lo))
        return 0.0;
    const double x = std::clamp ((v - lo) / (hi - lo), 0.0, 1.0);
    if (p.centre > p.min && p.centre < p.max)
    {
        // JUCE NormalisableRange::setSkewForCentre: proportion = x^skew.
        const double skew = std::log (0.5) / std::log (((double) p.centre - lo) / (hi - lo));
        return std::pow (x, skew);
    }
    return x;
}

double fromNormalised (const ParamSpec& p, double u) noexcept
{
    const double lo = p.min, hi = p.max;
    u = std::clamp (u, 0.0, 1.0);
    if (p.centre > p.min && p.centre < p.max)
    {
        const double skew = std::log (0.5) / std::log (((double) p.centre - lo) / (hi - lo));
        u = std::exp (std::log (std::max (u, 1.0e-300)) / skew);
        if (u < 1.0e-300)
            u = 0.0;
    }
    return lo + u * (hi - lo);
}

bool isMorphExcluded (const ParamSpec& p) noexcept
{
    static const char* const kExcluded[] = { "bypass", "monitor", "monitorModule", "morph", "morphOn", "multithreading", "offlineQuality", "zeroLatency",
                                             "adapt", "adaptTrim" };
    for (const char* id : kExcluded)
        if (p.id == id)
            return true;
    return p.group == "Modulation";
}

} // namespace zygote::distort::dsp
