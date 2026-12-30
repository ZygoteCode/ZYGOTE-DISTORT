#include "DSP/Engine/ParamTable.h"

#include "DSP/Engine/Modulation.h"
#include "DSP/Filters/Crossover.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <sstream>
#include <unordered_map>

namespace zygote::distort::dsp
{
namespace
{
    using Setter = void (*) (EngineParams&, int, float);

    ModuleCommonParams& commonOf (EngineParams& p, int m)
    {
        switch ((ModuleId) m)
        {
            case ModuleId::Distortion: return p.distortion.common;
            case ModuleId::Driver:     return p.driver.common;
            case ModuleId::Exciter:    return p.exciter.common;
            default:                   return p.saturator.common;
        }
    }
    EqParams& eqOf (EngineParams& p, int which) { return which == 0 ? p.preEq : p.postEq; }
    bool on (float v) { return v >= 0.5f; }
    int idx (float v) { return (int) std::lround (v); }

    struct Builder
    {
        std::vector<ParamSpec> t;

        void add (std::string id, std::string name, std::string group, ParamKind kind, float min, float max, float def,
                  float centre, std::string unit, Setter s, int index = 0, std::vector<std::string> choices = {})
        {
            ParamSpec p;
            p.id = std::move (id);
            p.name = std::move (name);
            p.group = std::move (group);
            p.kind = kind;
            p.min = min;
            p.max = max;
            p.def = def;
            p.centre = centre;
            p.unit = std::move (unit);
            p.apply = s;
            p.index = index;
            p.choices = std::move (choices);
            t.push_back (std::move (p));
        }
        void f (std::string id, std::string name, std::string group, float min, float max, float def, std::string unit, Setter s,
                float centre = 0.0f, int index = 0)
        {
            add (std::move (id), std::move (name), std::move (group), ParamKind::Float, min, max, def, centre, std::move (unit), s, index);
        }
        void b (std::string id, std::string name, std::string group, bool def, Setter s, int index = 0)
        {
            add (std::move (id), std::move (name), std::move (group), ParamKind::Bool, 0.0f, 1.0f, def ? 1.0f : 0.0f, 0.0f, "", s, index);
        }
        void i (std::string id, std::string name, std::string group, int min, int max, int def, Setter s, int index = 0)
        {
            add (std::move (id), std::move (name), std::move (group), ParamKind::Int, (float) min, (float) max, (float) def, 0.0f, "", s, index);
        }
        void c (std::string id, std::string name, std::string group, std::vector<std::string> choices, int def, Setter s, int index = 0)
        {
            const float mx = (float) choices.size() - 1.0f;
            add (std::move (id), std::move (name), std::move (group), ParamKind::Choice, 0.0f, mx, (float) def, 0.0f, "", s, index,
                 std::move (choices));
        }
    };

    template <typename E, typename NameFn>
    std::vector<std::string> enumNames (int count, NameFn fn)
    {
        std::vector<std::string> v;
        for (int k = 0; k < count; ++k)
            v.emplace_back (fn ((E) k));
        return v;
    }

    std::vector<ParamSpec> build()
    {
        Builder B;
        // ---- Global -----------------------------------------------------------------------------
        B.f ("inputGain", "Input", "Global", -24, 24, 0, "dB", [] (EngineParams& p, int, float v) { p.inputDb = v; });
        B.f ("outputGain", "Output", "Global", -24, 24, 0, "dB", [] (EngineParams& p, int, float v) { p.outputDb = v; });
        B.f ("mix", "Mix", "Global", 0, 1, 1, "%", [] (EngineParams& p, int, float v) { p.mix = v; });
        B.f ("globalDrive", "Global Drive", "Global", -24, 24, 0, "dB", [] (EngineParams& p, int, float v) { p.globalDriveDb = v; });
        B.b ("bypass", "Bypass", "Global", false, [] (EngineParams& p, int, float v) { p.bypass = on (v); });
        B.b ("autoGain", "Auto Gain", "Global", false, [] (EngineParams& p, int, float v) { p.autoGain = on (v); });
        B.c ("monitor", "Monitor", "Global", { "Normal", "Delta", "Harmonics", "Module Harmonics" }, 0,
             [] (EngineParams& p, int, float v) { p.monitor = (MonitorMode) idx (v); });
        B.c ("monitorModule", "Monitor Module", "Global", { "Distortion", "Driver", "Exciter", "Saturator" }, 3,
             [] (EngineParams& p, int, float v) { p.monitorModule = (ModuleId) idx (v); });
        B.b ("ceilingOn", "Ceiling On", "Global", false, [] (EngineParams& p, int, float v) { p.ceilingEnabled = on (v); });
        B.b ("multithreading", "Multithreading", "Global", true, [] (EngineParams& p, int, float v) { p.multithreading = on (v); });
        B.b ("offlineQuality", "Max Quality Offline", "Global", false, [] (EngineParams& p, int, float v) { p.offlineMaxQuality = on (v); });
        B.b ("zeroLatency", "Zero Latency", "Global", false, [] (EngineParams& p, int, float v) { p.zeroLatency = on (v); });
        B.f ("ceiling", "Ceiling", "Global", -24, 0, -0.3f, "dB", [] (EngineParams& p, int, float v) { p.ceilingDb = v; });
        B.c ("osQuality", "Oversampling Filter", "Global", { "High", "Low Latency", "Minimum Phase", "Ultra" }, 0,
             [] (EngineParams& p, int, float v) { p.oversamplingQuality = idx (v); });
        B.b ("adaa", "Antiderivative Antialiasing", "Global", true, [] (EngineParams& p, int, float v) { p.antialias = on (v); });
        B.c ("adaaOrder", "ADAA Order", "Global", { "First", "Second" }, 0,
             [] (EngineParams& p, int, float v) { p.adaaOrder = idx (v) >= 1 ? 2 : 1; });
        B.f ("driveComp", "Drive Compensation", "Global", 0, 1, 0.5f, "%", [] (EngineParams& p, int, float v) { p.driveCompensation = v; });
        B.c ("stereoMode", "Stereo Mode", "Stereo", { "Stereo", "Dual Mono", "Mid/Side", "Mid Only", "Side Only" }, 0,
             [] (EngineParams& p, int, float v) { p.stereo = (StereoMode) idx (v); });
        B.f ("stereoLink", "Stereo Link", "Stereo", 0, 1, 1, "%", [] (EngineParams& p, int, float v) { p.stereoLink = v; });
        B.f ("harmonicSpread", "Harmonic Spread", "Stereo", 0, 1, 0, "%", [] (EngineParams& p, int, float v) { p.harmonicSpread = v; });
        B.f ("channelOffset", "Channel Offset", "Stereo", -6, 6, 0, "dB", [] (EngineParams& p, int, float v) { p.channelOffsetDb = v; });
        B.c ("topology", "Routing", "Routing", { "Serial", "Parallel", "Split", "Send/Return" }, 0,
             [] (EngineParams& p, int, float v) { p.topology = (Topology) idx (v); });
        B.f ("laneBalance", "Lane Balance", "Routing", 0, 1, 0.5f, "%", [] (EngineParams& p, int, float v) { p.laneBalance = v; });
        B.f ("sendAmount", "Send", "Routing", 0, 1, 1, "%", [] (EngineParams& p, int, float v) { p.sendAmount = v; });
        B.c ("sendPoint", "Send Point", "Routing", { "Pre", "Post" }, 0,
             [] (EngineParams& p, int, float v) { p.sendPoint = (SendPoint) idx (v); });
        B.f ("returnAmount", "Return", "Routing", 0, 1, 0.5f, "%", [] (EngineParams& p, int, float v) { p.returnAmount = v; });
        B.f ("feedback", "Feedback Amount", "Routing", -0.95f, 0.95f, 0, "%", [] (EngineParams& p, int, float v) { p.feedback = v; });
        B.f ("feedbackDelay", "Feedback Delay", "Routing", 0, 100, 5, "ms", [] (EngineParams& p, int, float v) { p.feedbackDelayMs = v; }, 10.0f);
        B.f ("feedbackTone", "Feedback Tone", "Routing", 200, 16000, 4000, "Hz", [] (EngineParams& p, int, float v) { p.feedbackToneHz = v; }, 2000.0f);
        B.i ("bands", "Bands", "Bands", 1, 8, 1, [] (EngineParams& p, int, float v) { p.bands = idx (v); });
        B.c ("xoverSlope", "Crossover Slope", "Bands",
             { "24 dB/oct (LR4)", "48 dB/oct (LR8)", "6 dB/oct (Butterworth)", "18 dB/oct (Butterworth)", "Linear Phase",
               "Linear Phase (Low Latency)" }, 0,
             [] (EngineParams& p, int, float v) { p.crossoverType = std::clamp (idx (v), 0, (int) CrossoverType::Count - 1); });
        static constexpr float xoDefaults[7] = { 120, 400, 1200, 3000, 6000, 10000, 15000 };
        for (int k = 0; k < 7; ++k)
            B.f ("xover" + std::to_string (k + 1), "Crossover " + std::to_string (k + 1), "Bands", 20, 20000, xoDefaults[k], "Hz",
                 [] (EngineParams& p, int i, float v) { p.crossoverHz[(std::size_t) i] = v; }, 1000.0f, k);

        // ---- ZHIA ---------------------------------------------------------------------------------
        B.c ("intelligence", "Intelligence", "ZHIA", { "Manual", "Assisted", "Adaptive", "Conservative", "Creative" }, 1,
             [] (EngineParams& p, int, float v) { p.zhia.intelligence = (IntelligenceMode) idx (v); });
        B.b ("budgetOn", "Harmonic Budget", "ZHIA", false, [] (EngineParams& p, int, float v) { p.zhia.budgetEnabled = on (v); });
        B.f ("budget", "Budget", "ZHIA", -60, 0, -20, "dB", [] (EngineParams& p, int, float v) { p.zhia.budgetDb = v; });
        B.c ("budgetProfile", "Budget Weighting", "ZHIA", { "Flat", "Presence", "Harshness", "Low End", "Air", "Auto (Source)" }, 0,
             [] (EngineParams& p, int, float v) { p.zhia.budgetProfile = (BudgetProfile) idx (v); });
        B.c ("conflictMode", "Conflict Guard", "ZHIA", { "Off", "Monitor", "Guard", "Strict" }, 1,
             [] (EngineParams& p, int, float v) { p.zhia.conflict = (ConflictMode) idx (v); });
        B.f ("conflictThreshold", "Conflict Threshold", "ZHIA", -40, 12, -12, "dB", [] (EngineParams& p, int, float v) { p.zhia.conflictThresholdDb = v; });
        B.b ("zhiaMasking", "Masking", "ZHIA", false, [] (EngineParams& p, int, float v) { p.zhia.masking = on (v); });
        B.f ("dynamicsAmount", "Dynamics", "ZHIA", 0, 1, 0, "%", [] (EngineParams& p, int, float v) { p.zhia.dynamicsAmount = v; });
        B.f ("attackDrive", "Attack Drive", "ZHIA", -18, 18, 0, "dB", [] (EngineParams& p, int, float v) { p.zhia.attackDriveDb = v; });
        B.f ("sustainDrive", "Sustain Drive", "ZHIA", -18, 18, 0, "dB", [] (EngineParams& p, int, float v) { p.zhia.sustainDriveDb = v; });
        B.f ("lowLevel", "Low-Level Drive", "ZHIA", 0, 12, 0, "dB", [] (EngineParams& p, int, float v) { p.zhia.lowLevelDb = v; });
        B.f ("peakGuard", "Peak Guard", "ZHIA", 0, 1, 0, "%", [] (EngineParams& p, int, float v) { p.zhia.peakGuard = v; });
        B.c ("transientMode", "Transient Mode", "ZHIA", { "Off", "Preserve", "Balanced", "Punch", "Aggressive", "Destroy" }, 0,
             [] (EngineParams& p, int, float v) { p.zhia.transientMode = (TransientMode) idx (v); });
        B.f ("transientAmount", "Transient Amount", "ZHIA", 0, 1, 0.5f, "%", [] (EngineParams& p, int, float v) { p.zhia.transientAmount = v; });
        B.f ("harmonics", "Harmonics", "ZHIA", 0, 2, 1, "%", [] (EngineParams& p, int, float v) { p.zhia.harmonics = v; });
        B.f ("lowPreserve", "Low Preserve", "ZHIA", 0, 500, 0, "Hz", [] (EngineParams& p, int, float v) { p.zhia.lowPreserveHz = v; });
        B.f ("hEqTilt", "Harmonic Tilt", "Harmonic EQ", -12, 12, 0, "dB", [] (EngineParams& p, int, float v) { p.harmonicEq.tiltDb = v; });
        B.f ("hEqLowCut", "Harmonic Low Cut", "Harmonic EQ", 20, 2000, 20, "Hz", [] (EngineParams& p, int, float v) { p.harmonicEq.lowCutHz = v; }, 200.0f);
        B.f ("hEqHighCut", "Harmonic High Cut", "Harmonic EQ", 1000, 20000, 20000, "Hz", [] (EngineParams& p, int, float v) { p.harmonicEq.highCutHz = v; }, 6000.0f);

        // ---- EQs ----------------------------------------------------------------------------------
        const std::vector<std::string> slopes { "Off", "12 dB/oct", "24 dB/oct", "48 dB/oct" };
        for (int e = 0; e < 2; ++e)
        {
            const std::string pfx = e == 0 ? "pre" : "post";
            const std::string grp = e == 0 ? "Pre EQ" : "Post EQ";
            const std::string nm = e == 0 ? "Pre " : "Post ";
            B.b (pfx + "EqOn", nm + "EQ", grp, false, [] (EngineParams& p, int w, float v) { eqOf (p, w).enabled = on (v); }, e);
            B.f (pfx + "HpFreq", nm + "HP Freq", grp, 10, 2000, 20, "Hz", [] (EngineParams& p, int w, float v) { eqOf (p, w).hpHz = v; }, 150.0f, e);
            B.c (pfx + "HpSlope", nm + "HP Slope", grp, slopes, 0, [] (EngineParams& p, int w, float v) { eqOf (p, w).hpSlope = idx (v); }, e);
            B.f (pfx + "LpFreq", nm + "LP Freq", grp, 1000, 20000, 20000, "Hz", [] (EngineParams& p, int w, float v) { eqOf (p, w).lpHz = v; }, 6000.0f, e);
            B.c (pfx + "LpSlope", nm + "LP Slope", grp, slopes, 0, [] (EngineParams& p, int w, float v) { eqOf (p, w).lpSlope = idx (v); }, e);
            B.f (pfx + "LsFreq", nm + "Low Shelf Freq", grp, 20, 1000, 120, "Hz", [] (EngineParams& p, int w, float v) { eqOf (p, w).lowShelfHz = v; }, 150.0f, e);
            B.f (pfx + "LsGain", nm + "Low Shelf Gain", grp, -18, 18, 0, "dB", [] (EngineParams& p, int w, float v) { eqOf (p, w).lowShelfDb = v; }, 0.0f, e);
            B.f (pfx + "B1Freq", nm + "Bell 1 Freq", grp, 40, 18000, 500, "Hz", [] (EngineParams& p, int w, float v) { eqOf (p, w).bell1Hz = v; }, 1000.0f, e);
            B.f (pfx + "B1Gain", nm + "Bell 1 Gain", grp, -18, 18, 0, "dB", [] (EngineParams& p, int w, float v) { eqOf (p, w).bell1Db = v; }, 0.0f, e);
            B.f (pfx + "B1Q", nm + "Bell 1 Q", grp, 0.1f, 12, 0.9f, "", [] (EngineParams& p, int w, float v) { eqOf (p, w).bell1Q = v; }, 1.0f, e);
            B.f (pfx + "B2Freq", nm + "Bell 2 Freq", grp, 40, 18000, 3000, "Hz", [] (EngineParams& p, int w, float v) { eqOf (p, w).bell2Hz = v; }, 1000.0f, e);
            B.f (pfx + "B2Gain", nm + "Bell 2 Gain", grp, -18, 18, 0, "dB", [] (EngineParams& p, int w, float v) { eqOf (p, w).bell2Db = v; }, 0.0f, e);
            B.f (pfx + "B2Q", nm + "Bell 2 Q", grp, 0.1f, 12, 0.9f, "", [] (EngineParams& p, int w, float v) { eqOf (p, w).bell2Q = v; }, 1.0f, e);
            B.f (pfx + "HsFreq", nm + "High Shelf Freq", grp, 1000, 20000, 8000, "Hz", [] (EngineParams& p, int w, float v) { eqOf (p, w).highShelfHz = v; }, 6000.0f, e);
            B.f (pfx + "HsGain", nm + "High Shelf Gain", grp, -18, 18, 0, "dB", [] (EngineParams& p, int w, float v) { eqOf (p, w).highShelfDb = v; }, 0.0f, e);
            B.f (pfx + "Tilt", nm + "Tilt", grp, -12, 12, 0, "dB", [] (EngineParams& p, int w, float v) { eqOf (p, w).tiltDb = v; }, 0.0f, e);
        }

        // ---- Graphic EQ ---------------------------------------------------------------------------
        B.b ("geqOn", "Graphic EQ", "Graphic EQ", false, [] (EngineParams& p, int, float v) { p.graphicEq.enabled = on (v); });
        B.c ("geqBands", "Graphic EQ Bands", "Graphic EQ", { "10 Bands", "15 Bands", "31 Bands" }, 2,
             [] (EngineParams& p, int, float v) { p.graphicEq.layout = std::clamp (idx (v), 0, 2); });
        B.c ("geqPosition", "Graphic EQ Position", "Graphic EQ", { "Pre", "Post" }, 1,
             [] (EngineParams& p, int, float v) { p.graphicEq.position = std::clamp (idx (v), 0, 1); });
        B.b ("geqAccurate", "Graphic EQ Accurate", "Graphic EQ", true, [] (EngineParams& p, int, float v) { p.graphicEq.accurate = on (v); });
        static const char* geqLabels[31] = { "20 Hz",   "25 Hz",   "31.5 Hz", "40 Hz",   "50 Hz",   "63 Hz",   "80 Hz",   "100 Hz",
                                             "125 Hz",  "160 Hz",  "200 Hz",  "250 Hz",  "315 Hz",  "400 Hz",  "500 Hz",  "630 Hz",
                                             "800 Hz",  "1 kHz",   "1.25 kHz", "1.6 kHz", "2 kHz",   "2.5 kHz", "3.15 kHz", "4 kHz",
                                             "5 kHz",   "6.3 kHz", "8 kHz",   "10 kHz",  "12.5 kHz", "16 kHz",  "20 kHz" };
        for (int k = 0; k < 31; ++k)
        {
            char id[8];
            std::snprintf (id, sizeof (id), "geq%02d", k + 1);
            B.f (id, std::string ("GEQ ") + geqLabels[k], "Graphic EQ", -12, 12, 0, "dB",
                 [] (EngineParams& p, int i, float v) { p.graphicEq.gainDb[(std::size_t) i] = v; }, 0.0f, k);
        }

        // ---- Dynamic EQ ---------------------------------------------------------------------------
        B.b ("deqOn", "Dynamic EQ", "Dynamic EQ", false, [] (EngineParams& p, int, float v) { p.dynamicEq.enabled = on (v); });
        static constexpr float deqFreq[4] = { 120.0f, 800.0f, 3500.0f, 9000.0f };
        for (int k = 0; k < 4; ++k)
        {
            const std::string pfx = "deq" + std::to_string (k + 1);
            const std::string nm = "DEQ " + std::to_string (k + 1) + " ";
            B.b (pfx + "On", nm + "On", "Dynamic EQ", false, [] (EngineParams& p, int i, float v) { p.dynamicEq.band[(std::size_t) i].on = on (v); }, k);
            B.f (pfx + "Freq", nm + "Freq", "Dynamic EQ", 20, 20000, deqFreq[k], "Hz",
                 [] (EngineParams& p, int i, float v) { p.dynamicEq.band[(std::size_t) i].hz = v; }, 1000.0f, k);
            B.f (pfx + "Q", nm + "Q", "Dynamic EQ", 0.3f, 10, 1, "", [] (EngineParams& p, int i, float v) { p.dynamicEq.band[(std::size_t) i].q = v; }, 1.5f, k);
            B.f (pfx + "Range", nm + "Range", "Dynamic EQ", -18, 18, -6, "dB",
                 [] (EngineParams& p, int i, float v) { p.dynamicEq.band[(std::size_t) i].rangeDb = v; }, 0.0f, k);
            B.f (pfx + "Thresh", nm + "Threshold", "Dynamic EQ", -60, 0, -24, "dB",
                 [] (EngineParams& p, int i, float v) { p.dynamicEq.band[(std::size_t) i].thresholdDb = v; }, 0.0f, k);
            B.f (pfx + "Attack", nm + "Attack", "Dynamic EQ", 0.5f, 100, 5, "ms",
                 [] (EngineParams& p, int i, float v) { p.dynamicEq.band[(std::size_t) i].attackMs = v; }, 10.0f, k);
            B.f (pfx + "Release", nm + "Release", "Dynamic EQ", 10, 1000, 120, "ms",
                 [] (EngineParams& p, int i, float v) { p.dynamicEq.band[(std::size_t) i].releaseMs = v; }, 150.0f, k);
        }

        // ---- Modulation, side-chain, cabinet ------------------------------------------------------
        B.f ("lfoRate", "LFO Rate", "Modulation", 0.01f, 20, 1, "Hz", [] (EngineParams& p, int, float v) { p.modulation.lfoRateHz = v; }, 1.0f);
        B.c ("lfoShape", "LFO Shape", "Modulation", { "Sine", "Triangle", "Square", "Saw", "Random" }, 0,
             [] (EngineParams& p, int, float v) { p.modulation.lfoShape = std::clamp (idx (v), 0, 4); });
        B.f ("lfoDrive", "LFO to Drive", "Modulation", -24, 24, 0, "dB", [] (EngineParams& p, int, float v) { p.modulation.lfoDriveDb = v; });
        B.f ("lfoMix", "LFO to Mix", "Modulation", -1, 1, 0, "%", [] (EngineParams& p, int, float v) { p.modulation.lfoMix = v; });
        B.f ("lfoBias", "LFO to Bias", "Modulation", -1, 1, 0, "", [] (EngineParams& p, int, float v) { p.modulation.lfoBias = v; });
        B.f ("envAttack", "Envelope Attack", "Modulation", 0.1f, 200, 10, "ms", [] (EngineParams& p, int, float v) { p.modulation.envAttackMs = v; }, 10.0f);
        B.f ("envRelease", "Envelope Release", "Modulation", 5, 2000, 200, "ms", [] (EngineParams& p, int, float v) { p.modulation.envReleaseMs = v; }, 200.0f);
        B.f ("envDrive", "Envelope to Drive", "Modulation", -24, 24, 0, "dB", [] (EngineParams& p, int, float v) { p.modulation.envDriveDb = v; });
        B.f ("envMix", "Envelope to Mix", "Modulation", -1, 1, 0, "%", [] (EngineParams& p, int, float v) { p.modulation.envMix = v; });
        B.f ("envBias", "Envelope to Bias", "Modulation", -1, 1, 0, "", [] (EngineParams& p, int, float v) { p.modulation.envBias = v; });
        {
            std::vector<std::string> div;
            for (int d = 0; d < kSyncDivisions; ++d)
                div.push_back (syncDivisionName (d));
            const std::vector<std::string> shapes { "Sine", "Triangle", "Square", "Saw", "Random" };
            B.b ("lfoSync", "LFO Sync", "Modulation", false, [] (EngineParams& p, int, float v) { p.modulation.lfoSync = on (v); });
            B.c ("lfoDivision", "LFO Division", "Modulation", div, 6, [] (EngineParams& p, int, float v) { p.modulation.lfoDivision = idx (v); });
            B.f ("lfo2Rate", "LFO 2 Rate", "Modulation", 0.01f, 20, 0.5f, "Hz", [] (EngineParams& p, int, float v) { p.modulation.lfo2RateHz = v; }, 1.0f);
            B.c ("lfo2Shape", "LFO 2 Shape", "Modulation", shapes, 0, [] (EngineParams& p, int, float v) { p.modulation.lfo2Shape = idx (v); });
            B.b ("lfo2Sync", "LFO 2 Sync", "Modulation", false, [] (EngineParams& p, int, float v) { p.modulation.lfo2Sync = on (v); });
            B.c ("lfo2Division", "LFO 2 Division", "Modulation", div, 2, [] (EngineParams& p, int, float v) { p.modulation.lfo2Division = idx (v); });
            B.i ("seqSteps", "Sequencer Steps", "Modulation", 1, ModulationParams::kSteps, ModulationParams::kSteps,
                 [] (EngineParams& p, int, float v) { p.modulation.seqSteps = idx (v); });
            B.c ("seqDivision", "Sequencer Step", "Modulation", div, 12, [] (EngineParams& p, int, float v) { p.modulation.seqDivision = idx (v); });
            B.f ("seqGlide", "Sequencer Glide", "Modulation", 0, 1, 0, "%", [] (EngineParams& p, int, float v) { p.modulation.seqGlide = v; });
            for (int k = 0; k < ModulationParams::kSteps; ++k)
                B.f ("seq" + std::to_string (k + 1), "Step " + std::to_string (k + 1), "Modulation", -1, 1, 0, "",
                     [] (EngineParams& p, int i, float v) { p.modulation.seqValue[(std::size_t) i] = v; }, 0.0f, k);
            B.b ("modRetrigger", "MIDI Retrigger", "Modulation", false, [] (EngineParams& p, int, float v) { p.modulation.retrigger = on (v); });
            std::vector<std::string> sources;
            for (int k = 0; k < (int) ModSource::Count; ++k)
                sources.push_back (modSourceName ((ModSource) k));
            std::vector<std::string> dests { "None" };
            for (const auto& id : modDestinationIds())
                dests.push_back (id);
            for (int k = 0; k < ModulationParams::kSlots; ++k)
            {
                const std::string n = std::to_string (k + 1);
                B.c ("mod" + n + "Source", "Mod " + n + " Source", "Modulation", sources, 0,
                     [] (EngineParams& p, int i, float v) { p.modulation.slot[(std::size_t) i].source = idx (v); }, k);
                B.c ("mod" + n + "Dest", "Mod " + n + " Destination", "Modulation", dests, 0,
                     [] (EngineParams& p, int i, float v) { p.modulation.slot[(std::size_t) i].destination = idx (v); }, k);
                B.f ("mod" + n + "Amount", "Mod " + n + " Amount", "Modulation", -1, 1, 0, "%",
                     [] (EngineParams& p, int i, float v) { p.modulation.slot[(std::size_t) i].amount = v; }, 0.0f, k);
            }
            B.b ("morphOn", "Morph", "Morph", false, [] (EngineParams& p, int, float v) { p.modulation.morphOn = on (v); });
            B.f ("morph", "Morph A-B-C", "Morph", 0, 1, 0, "", [] (EngineParams& p, int, float v) { p.modulation.morph = v; });
        }
        B.c ("envSource", "Envelope Source", "Modulation", { "Input", "Side-chain" }, 0,
             [] (EngineParams& p, int, float v) { p.modulation.envSource = std::clamp (idx (v), 0, 1); });
        B.b ("sidechain", "Side-chain Detection", "Modulation", false, [] (EngineParams& p, int, float v) { p.sidechain = on (v); });
        B.c ("cabModel", "Cabinet", "Cabinet", { "Off", "Open 1x12", "Closed 2x12", "Vintage 4x12", "Bright 1x10", "Dark Room", "User IR" }, 0,
             [] (EngineParams& p, int, float v) { p.cabinetModel = std::clamp (idx (v), 0, 6); });
        B.f ("cabMix", "Cabinet Mix", "Cabinet", 0, 1, 1, "%", [] (EngineParams& p, int, float v) { p.cabinetMix = v; });

        // ---- Module common ------------------------------------------------------------------------
        static const char* prefixes[kNumModules] = { "dist", "drv", "exc", "sat" };
        const std::vector<std::string> osChoices { "Auto", "1x", "2x", "4x", "8x", "16x", "32x" };
        const std::vector<std::string> targets { "Both", "Left / Mid", "Right / Side" };
        for (int m = 0; m < kNumModules; ++m)
        {
            const std::string p = prefixes[m];
            const std::string grp = moduleName ((ModuleId) m);
            const std::string nm = grp + " ";
            B.b (p + "On", nm + "On", grp, m == (int) ModuleId::Saturator, [] (EngineParams& e, int k, float v) { commonOf (e, k).enabled = on (v); }, m);
            B.b (p + "Bypass", nm + "Bypass", grp, false, [] (EngineParams& e, int k, float v) { commonOf (e, k).bypass = on (v); }, m);
            B.b (p + "Solo", nm + "Solo", grp, false, [] (EngineParams& e, int k, float v) { commonOf (e, k).solo = on (v); }, m);
            B.f (p + "Input", nm + "Input", grp, -24, 24, 0, "dB", [] (EngineParams& e, int k, float v) { commonOf (e, k).inputDb = v; }, 0.0f, m);
            B.f (p + "Drive", nm + "Drive", grp, -12, 48, m == (int) ModuleId::Saturator ? 6.0f : 0.0f, "dB",
                 [] (EngineParams& e, int k, float v) { commonOf (e, k).driveDb = v; }, 0.0f, m);
            B.f (p + "Output", nm + "Output", grp, -24, 24, 0, "dB", [] (EngineParams& e, int k, float v) { commonOf (e, k).outputDb = v; }, 0.0f, m);
            B.f (p + "Mix", nm + "Mix", grp, 0, 1, 1, "%", [] (EngineParams& e, int k, float v) { commonOf (e, k).mix = v; }, 0.0f, m);
            B.c (p + "Os", nm + "Oversampling", grp, osChoices, 0, [] (EngineParams& e, int k, float v) { commonOf (e, k).oversampling = idx (v); }, m);
            B.c (p + "Target", nm + "Channels", grp, targets, 0, [] (EngineParams& e, int k, float v) { commonOf (e, k).target = (ChannelTarget) idx (v); }, m);
            B.f (p + "Harm", nm + "Harmonics", grp, 0, 2, 1, "%", [] (EngineParams& e, int k, float v) { commonOf (e, k).harmonics = v; }, 0.0f, m);
            B.f (p + "LowKeep", nm + "Low Preserve", grp, 0, 500, 0, "Hz", [] (EngineParams& e, int k, float v) { commonOf (e, k).lowPreserveHz = v; }, 0.0f, m);
        }

        // ---- Distortion ---------------------------------------------------------------------------
        const std::string D = "Distortion";
        B.c ("distType", "Distortion Type", D, enumNames<DistortionType> ((int) DistortionType::Count, distortionTypeName), 0,
             [] (EngineParams& p, int, float v) { p.distortion.type = (DistortionType) idx (v); });
        B.f ("distThreshold", "Threshold", D, -24, 12, 0, "dB", [] (EngineParams& p, int, float v) { p.distortion.thresholdDb = v; });
        B.f ("distBias", "Bias", D, -1, 1, 0, "", [] (EngineParams& p, int, float v) { p.distortion.bias = v; });
        B.f ("distSymmetry", "Symmetry", D, -1, 1, 0, "", [] (EngineParams& p, int, float v) { p.distortion.symmetry = v; });
        B.f ("distShape", "Shape", D, 0, 1, 0.5f, "%", [] (EngineParams& p, int, float v) { p.distortion.shape = v; });
        B.f ("distKnee", "Knee", D, 0, 1, 0.5f, "%", [] (EngineParams& p, int, float v) { p.distortion.knee = v; });
        B.f ("distFeedback", "Feedback", D, -0.95f, 0.95f, 0, "", [] (EngineParams& p, int, float v) { p.distortion.feedback = v; });
        B.f ("distFbTone", "Feedback Tone", D, 200, 16000, 3000, "Hz", [] (EngineParams& p, int, float v) { p.distortion.feedbackToneHz = v; }, 2000.0f);
        B.f ("distDynamics", "Dynamics", D, -1, 1, 0, "", [] (EngineParams& p, int, float v) { p.distortion.dynamics = v; });
        B.f ("distTransient", "Transient Preserve", D, 0, 1, 0, "%", [] (EngineParams& p, int, float v) { p.distortion.transientPreserve = v; });
        B.f ("distDensity", "Density", D, 0, 1, 0, "%", [] (EngineParams& p, int, float v) { p.distortion.density = v; });
        B.f ("distEvenOdd", "Even/Odd", D, -1, 1, 0, "", [] (EngineParams& p, int, float v) { p.distortion.evenOdd = v; });
        B.f ("distCeiling", "Output Ceiling", D, -24, 6, 6, "dB", [] (EngineParams& p, int, float v) { p.distortion.ceilingDb = v; });
        B.f ("distTone", "Tone", D, -12, 12, 0, "dB", [] (EngineParams& p, int, float v) { p.distortion.toneTilt = v; });
        B.f ("distBits", "Bits", D, 1, 16, 8, "", [] (EngineParams& p, int, float v) { p.distortion.bits = v; });
        B.f ("distRate", "Rate", D, 200, 48000, 8000, "Hz", [] (EngineParams& p, int, float v) { p.distortion.rateHz = v; }, 4000.0f);
        B.f ("distRing", "Ring Frequency", D, 1, 5000, 120, "Hz", [] (EngineParams& p, int, float v) { p.distortion.ringHz = v; }, 200.0f);
        static constexpr float hDefaults[7] = { 0, 0, 0.10f, 0.05f, 0.02f, 0.01f, 0.005f };
        for (int k = 2; k <= 6; ++k)
            B.f ("distH" + std::to_string (k), "H" + std::to_string (k), D, -1, 1, hDefaults[k], "",
                 [] (EngineParams& p, int h, float v) { p.distortion.harmonics[(std::size_t) h] = v; }, 0.0f, k);

        // ---- Driver -------------------------------------------------------------------------------
        const std::string R = "Driver";
        B.c ("drvMode", "Driver Mode", R, enumNames<DriverMode> ((int) DriverMode::Count, driverModeName), 1,
             [] (EngineParams& p, int, float v) { p.driver.mode = (DriverMode) idx (v); });
        B.i ("drvStages", "Stages", R, 1, 4, 2, [] (EngineParams& p, int, float v) { p.driver.stages = idx (v); });
        B.f ("drvStageGain", "Stage Gain", R, -12, 24, 6, "dB", [] (EngineParams& p, int, float v) { p.driver.stageGainDb = v; });
        B.f ("drvBias", "Bias", R, -1, 1, 0, "", [] (EngineParams& p, int, float v) { p.driver.bias = v; });
        B.f ("drvHeadroom", "Headroom", R, -18, 18, 0, "dB", [] (EngineParams& p, int, float v) { p.driver.headroomDb = v; });
        B.f ("drvLoad", "Load", R, 0, 1, 0.5f, "%", [] (EngineParams& p, int, float v) { p.driver.load = v; });
        B.f ("drvTone", "Tone", R, -1, 1, 0, "", [] (EngineParams& p, int, float v) { p.driver.tone = v; });
        B.f ("drvPresence", "Presence", R, -12, 12, 0, "dB", [] (EngineParams& p, int, float v) { p.driver.presenceDb = v; });
        B.f ("drvLow", "Low-End Response", R, -12, 12, 0, "dB", [] (EngineParams& p, int, float v) { p.driver.lowDb = v; });
        B.f ("drvHigh", "High-End Response", R, -12, 12, 0, "dB", [] (EngineParams& p, int, float v) { p.driver.highDb = v; });
        B.f ("drvCompression", "Compression", R, 0, 1, 0, "%", [] (EngineParams& p, int, float v) { p.driver.compression = v; });
        B.f ("drvSag", "Sag", R, 0, 1, 0, "%", [] (EngineParams& p, int, float v) { p.driver.sag = v; });
        B.f ("drvFeedback", "Feedback", R, 0, 1, 0.3f, "%", [] (EngineParams& p, int, float v) { p.driver.feedback = v; });
        B.f ("drvCoupling", "Interstage Coupling", R, 10, 400, 40, "Hz", [] (EngineParams& p, int, float v) { p.driver.couplingHz = v; }, 60.0f);

        // ---- Exciter ------------------------------------------------------------------------------
        const std::string X = "Exciter";
        B.c ("excMode", "Exciter Mode", X, enumNames<ExciterMode> ((int) ExciterMode::Count, exciterModeName), 1,
             [] (EngineParams& p, int, float v) { p.exciter.mode = (ExciterMode) idx (v); });
        B.f ("excAmount", "Amount", X, 0, 1, 0.3f, "%", [] (EngineParams& p, int, float v) { p.exciter.amount = v; });
        B.f ("excOrder", "Harmonic Order", X, 0, 1, 0.5f, "%", [] (EngineParams& p, int, float v) { p.exciter.order = v; });
        B.f ("excEvenOdd", "Even/Odd", X, -1, 1, 0, "", [] (EngineParams& p, int, float v) { p.exciter.evenOdd = v; });
        B.f ("excShift", "Focus Shift", X, -2, 2, 0, "oct", [] (EngineParams& p, int, float v) { p.exciter.focusShift = v; });
        B.f ("excWidth", "Band Width", X, 0.5f, 2, 1, "x", [] (EngineParams& p, int, float v) { p.exciter.width = v; }, 1.0f);
        B.f ("excDensity", "Density", X, 0, 1, 0.5f, "%", [] (EngineParams& p, int, float v) { p.exciter.density = v; });
        B.f ("excDynamic", "Dynamic Sensitivity", X, 0, 1, 0.5f, "%", [] (EngineParams& p, int, float v) { p.exciter.dynamicSensitivity = v; });
        B.f ("excTransient", "Transient Sensitivity", X, 0, 1, 0, "%", [] (EngineParams& p, int, float v) { p.exciter.transientSensitivity = v; });
        B.f ("excSaturation", "Saturation", X, 0, 1, 0.5f, "%", [] (EngineParams& p, int, float v) { p.exciter.saturation = v; });
        B.f ("excSoftness", "Softness", X, 0, 1, 0.5f, "%", [] (EngineParams& p, int, float v) { p.exciter.softness = v; });

        // ---- Saturator ----------------------------------------------------------------------------
        const std::string S = "Saturator";
        B.c ("satType", "Saturator Type", S, enumNames<SaturatorType> ((int) SaturatorType::Count, saturatorTypeName), 0,
             [] (EngineParams& p, int, float v) { p.saturator.type = (SaturatorType) idx (v); });
        B.f ("satAmount", "Amount", S, 0, 1, 1, "%", [] (EngineParams& p, int, float v) { p.saturator.amount = v; });
        B.f ("satBias", "Bias", S, -1, 1, 0, "", [] (EngineParams& p, int, float v) { p.saturator.bias = v; });
        B.f ("satBalance", "Harmonic Balance", S, -1, 1, 0, "", [] (EngineParams& p, int, float v) { p.saturator.harmonicBalance = v; });
        B.f ("satDensity", "Density", S, 0, 1, 0.0f, "%", [] (EngineParams& p, int, float v) { p.saturator.density = v; });
        B.f ("satSoftness", "Softness", S, 0, 1, 0, "%", [] (EngineParams& p, int, float v) { p.saturator.softness = v; });
        B.f ("satHeadroom", "Headroom", S, -18, 18, 0, "dB", [] (EngineParams& p, int, float v) { p.saturator.headroomDb = v; });
        B.f ("satTilt", "Frequency Response", S, -12, 12, 0, "dB", [] (EngineParams& p, int, float v) { p.saturator.tilt = v; });
        B.f ("satLowSat", "Low Saturation", S, 0, 2, 1, "x", [] (EngineParams& p, int, float v) { p.saturator.lowSat = v; });
        B.f ("satHighSat", "High Saturation", S, 0, 2, 1, "x", [] (EngineParams& p, int, float v) { p.saturator.highSat = v; });
        B.f ("satDynamic", "Dynamic Response", S, -1, 1, 0, "", [] (EngineParams& p, int, float v) { p.saturator.dynamicResponse = v; });
        B.f ("satNoise", "Noise", S, -120, -40, -120, "dB", [] (EngineParams& p, int, float v) { p.saturator.noiseDb = v; });
        B.f ("satWow", "Wow", S, 0, 1, 0, "%", [] (EngineParams& p, int, float v) { p.saturator.wow = v; });
        B.f ("satFlutter", "Flutter", S, 0, 1, 0, "%", [] (EngineParams& p, int, float v) { p.saturator.flutter = v; });

        // ---- Bands --------------------------------------------------------------------------------
        for (int k = 0; k < 8; ++k)
        {
            const std::string p = "b" + std::to_string (k + 1);
            const std::string nm = "Band " + std::to_string (k + 1) + " ";
            const std::string grp = "Bands";
            B.b (p + "Solo", nm + "Solo", grp, false, [] (EngineParams& e, int i, float v) { e.band[(std::size_t) i].solo = on (v); }, k);
            B.b (p + "Mute", nm + "Mute", grp, false, [] (EngineParams& e, int i, float v) { e.band[(std::size_t) i].mute = on (v); }, k);
            B.b (p + "Bypass", nm + "Bypass", grp, false, [] (EngineParams& e, int i, float v) { e.band[(std::size_t) i].bypass = on (v); }, k);
            B.f (p + "Drive", nm + "Drive", grp, -24, 24, 0, "dB", [] (EngineParams& e, int i, float v) { e.band[(std::size_t) i].driveDb = v; }, 0.0f, k);
            B.f (p + "Mix", nm + "Mix", grp, 0, 1, 1, "%", [] (EngineParams& e, int i, float v) { e.band[(std::size_t) i].mix = v; }, 0.0f, k);
            B.f (p + "Output", nm + "Output", grp, -24, 24, 0, "dB", [] (EngineParams& e, int i, float v) { e.band[(std::size_t) i].outputDb = v; }, 0.0f, k);
            B.b (p + "Dist", nm + "Distortion", grp, true, [] (EngineParams& e, int i, float v) { e.band[(std::size_t) i].useModule[0] = on (v); }, k);
            B.b (p + "Drv", nm + "Driver", grp, true, [] (EngineParams& e, int i, float v) { e.band[(std::size_t) i].useModule[1] = on (v); }, k);
            B.b (p + "Exc", nm + "Exciter", grp, true, [] (EngineParams& e, int i, float v) { e.band[(std::size_t) i].useModule[2] = on (v); }, k);
            B.b (p + "Sat", nm + "Saturator", grp, true, [] (EngineParams& e, int i, float v) { e.band[(std::size_t) i].useModule[3] = on (v); }, k);
            B.c (p + "Stereo", nm + "Stereo", grp, { "Global", "L/R", "M/S" }, 0,
                 [] (EngineParams& e, int i, float v) { e.band[(std::size_t) i].stereo = (BandStereo) idx (v); }, k);
        }
        B.b ("distChebLock", "Chebyshev Level Lock", D, false, [] (EngineParams& p, int, float v) { p.distortion.chebyshevLevelLock = on (v); });
        // ---- Clean Chords, ADAPT (0.4.0) ------------------------------------------------------------
        B.f ("chordAmount", "Clean Chords", "Chords", 0, 1, 0, "%", [] (EngineParams& p, int, float v) { p.chords.amount = v; });
        B.c ("chordMode", "Clean Chords Mode", "Chords", { "Live", "Studio" }, 0, [] (EngineParams& p, int, float v) { p.chords.studio = idx (v) == 1; });
        B.b ("chordFifths", "Split Fifths", "Chords", false, [] (EngineParams& p, int, float v) { p.chords.splitFifths = on (v); });
        B.f ("adapt", "Adapt", "Global", -24, 24, 0, "dB", [] (EngineParams& p, int, float v) { p.adaptDb = v; });
        B.f ("adaptTrim", "Adapt Trim", "Global", -12, 12, 0, "dB", [] (EngineParams& p, int, float v) { p.adaptTrimDb = v; });
        // Host-visible names must be unique (automation lists show names, not IDs): module-specific
        // parameters carry the module name ("Saturator Bias"); the editor shows the short form.
        for (auto& spec : B.t)
            for (const char* g : { "Distortion", "Driver", "Exciter", "Saturator" })
                if (spec.group == g && spec.name.rfind (std::string (g) + " ", 0) != 0)
                    spec.name = std::string (g) + " " + spec.name;
        return B.t;
    }
} // namespace

const std::vector<ParamSpec>& paramTable()
{
    static const std::vector<ParamSpec> table = build();
    return table;
}

int findParam (const std::string& id)
{
    static const std::unordered_map<std::string, int> index = [] {
        std::unordered_map<std::string, int> m;
        const auto& t = paramTable();
        for (int k = 0; k < (int) t.size(); ++k)
            m.emplace (t[(std::size_t) k].id, k);
        return m;
    }();
    const auto it = index.find (id);
    return it == index.end() ? -1 : it->second;
}

EngineParams paramsFromValues (const std::vector<float>& values)
{
    EngineParams p;
    const auto& t = paramTable();
    for (std::size_t k = 0; k < t.size() && k < values.size(); ++k)
        t[k].apply (p, t[k].index, std::clamp (values[k], t[k].min, t[k].max));
    return p;
}

void paramsFromValues (const float* values, std::size_t count, EngineParams& out) noexcept
{
    const auto order = out.order;
    const auto lane = out.lane;
    out = EngineParams {};
    out.order = order;
    out.lane = lane;
    const auto& t = paramTable();
    for (std::size_t k = 0; k < t.size() && k < count; ++k)
        t[k].apply (out, t[k].index, std::clamp (values[k], t[k].min, t[k].max));
}

bool applyParamById (EngineParams& p, const std::string& id, float value)
{
    const int k = findParam (id);
    if (k < 0)
        return false;
    const auto& s = paramTable()[(std::size_t) k];
    s.apply (p, s.index, std::clamp (value, s.min, s.max));
    return true;
}

std::vector<float> defaultValues()
{
    std::vector<float> v;
    for (const auto& s : paramTable())
        v.push_back (s.def);
    return v;
}

std::string encodeOrder (const std::array<ModuleId, kNumModules>& order)
{
    std::string s;
    for (int k = 0; k < kNumModules; ++k)
        s += (k ? "," : "") + std::to_string ((int) order[(std::size_t) k]);
    return s;
}

bool decodeOrder (const std::string& text, std::array<ModuleId, kNumModules>& order)
{
    std::array<ModuleId, kNumModules> out {};
    std::array<bool, kNumModules> seen {};
    std::stringstream ss (text);
    std::string item;
    int k = 0;
    while (std::getline (ss, item, ','))
    {
        if (k >= kNumModules)
            return false;
        const int v = std::atoi (item.c_str());
        if (v < 0 || v >= kNumModules || seen[(std::size_t) v])
            return false;
        seen[(std::size_t) v] = true;
        out[(std::size_t) k++] = (ModuleId) v;
    }
    if (k != kNumModules)
        return false;
    order = out;
    return true;
}

std::string encodeLanes (const std::array<int, kNumModules>& lanes)
{
    std::string s;
    for (int k = 0; k < kNumModules; ++k)
        s += (k ? "," : "") + std::to_string (lanes[(std::size_t) k] ? 1 : 0);
    return s;
}

bool decodeLanes (const std::string& text, std::array<int, kNumModules>& lanes)
{
    std::array<int, kNumModules> out {};
    std::stringstream ss (text);
    std::string item;
    int k = 0;
    while (std::getline (ss, item, ','))
    {
        if (k >= kNumModules)
            return false;
        out[(std::size_t) k++] = std::atoi (item.c_str()) ? 1 : 0;
    }
    if (k != kNumModules)
        return false;
    lanes = out;
    return true;
}

} // namespace zygote::distort::dsp
