#pragma once

#include <array>
#include <cstdint>

namespace zygote::distort::dsp
{
//==================================================================================================
// Identifiers
//==================================================================================================
enum class ModuleId : int
{
    Distortion = 0,
    Driver,
    Exciter,
    Saturator,
    Count
};
inline constexpr int kNumModules = (int) ModuleId::Count;

/** Distortion engine algorithms (docs/DSP_MATHEMATICS.md 4.1). */
enum class DistortionType : int
{
    SoftClip = 0, HardClip, SymmetricClip, AsymmetricClip, TubeInspired, DiodeInspired, TransistorInspired,
    Foldback, Wavefold, Rectifier, FullWave, HalfWave, Polynomial, Chebyshev, SineShaper, Quantization,
    BitReduction, SampleRateReduction, RingModulation, FrequencyModulation, Feedback, MultiStage, Dynamic,
    Spectral, FftSpectral, DiodeClipper, OpAmpClipper, TransistorFuzz, Count
};

enum class DriverMode : int
{
    Clean = 0, Warm, Tube, SolidState, Transformer, Push, Crunch, Heavy, Extreme, TriodeWdf, PowerAmp, Count
};

enum class ExciterMode : int
{
    Air = 0, Presence, Body, Detail, VocalClarity, Transient, LowEndHarmonics, Mastering, Count
};

enum class SaturatorType : int
{
    Tube = 0, Tape, Transformer, Console, Diode, Transistor, Soft, Asymmetric, Dynamic, FrequencyDependent,
    MultiStage, Harmonic, Parallel, TapeHysteresis, TransformerHysteresis, Count
};

enum class Topology : int
{
    Serial = 0,   // modules in the chosen order
    Parallel,     // every enabled module fed by the input, outputs averaged
    Split,        // two serial lanes (A, B) merged with a balance
    SendReturn,   // lane A is the main chain; lane B is fed by a send (from A's input or output) and returned
    Count
};

enum class SendPoint : int
{
    Pre = 0,      // lane B processes the band input (parallel return)
    Post,         // lane B processes lane A's output (return of the processed signal)
    Count
};

/** Stereo domain of one band: the global one, or forced to L/R or M/S inside the band. */
enum class BandStereo : int
{
    Global = 0, LeftRight, MidSide, Count
};

enum class StereoMode : int
{
    Stereo = 0,   // L/R, identical processing, linked detection
    DualMono,     // L/R, independent detection
    MidSide,      // process M and S
    MidOnly,      // process M, S passes the linear path
    SideOnly,     // process S, M passes the linear path
    Count
};

enum class ChannelTarget : int
{
    Both = 0,
    First,        // Left, or Mid in M/S modes
    Second,       // Right, or Side in M/S modes
    Count
};

enum class TransientMode : int
{
    Off = 0, Preserve, Balanced, Punch, Aggressive, Destroy, Count
};

enum class IntelligenceMode : int
{
    Manual = 0,     // no automatic parameter change at all
    Assisted,       // adaptive controls run, budget/conflict only report
    Adaptive,       // adaptive controls, budget and conflict guard act
    Conservative,   // as Adaptive with tighter limits
    Creative,       // as Adaptive with wider limits
    Count
};

enum class BudgetProfile : int
{
    Flat = 0, Presence, Harshness, LowEnd, Air,
    Auto,           // follows the recognised source (Vocal: Harshness, Drums: Air, Bass: Low End,
                    // Instrument: Presence, Mix: Flat)
    Count
};

enum class ConflictMode : int
{
    Off = 0, Monitor, Guard, Strict, Count
};

enum class MonitorMode : int
{
    Normal = 0,
    Delta,          // output minus the aligned dry input
    Harmonics,      // generated components only (output minus the linear reference)
    ModuleHarmonics,// generated components of one module only (see EngineParams::monitorModule)
    Count
};

/** 0 = Auto, then 1x, 2x, 4x, 8x, 16x, 32x. */
inline constexpr int kOversamplingChoices = 7;

//==================================================================================================
// Parameter groups (plain data, natural units)
//==================================================================================================
struct ModuleCommonParams
{
    bool enabled = false;          // structural: changes the latency (not meant for automation)
    bool bypass = false;           // latency-neutral, click-free
    bool solo = false;             // in a chain: other modules are bypassed while any is soloed
    double inputDb = 0.0;
    double driveDb = 0.0;
    double outputDb = 0.0;
    double mix = 1.0;              // module dry/wet
    int oversampling = 0;          // 0 = Auto
    ChannelTarget target = ChannelTarget::Both;
    double harmonics = 1.0;        // 0..2, scale of this module's own generated components
    double lowPreserveHz = 0.0;    // this module adds no generated component below (0 = off)
};

struct DistortionParams
{
    ModuleCommonParams common;
    DistortionType type = DistortionType::SoftClip;
    double thresholdDb = 0.0;      // clip level (shaper input / output scaling)
    double bias = 0.0;             // -1..1 operating-point offset (scaled per curve)
    double symmetry = 0.0;         // -1..1, negative-side ceiling for asymmetric curves
    double shape = 0.5;            // 0..1 curve-specific (knee, fold count, carrier, ...)
    double knee = 0.5;             // 0..1
    double feedback = 0.0;         // -0.95..0.95 (Feedback type)
    double feedbackToneHz = 3000.0;
    double dynamics = 0.0;         // -1..1, drive follows the envelope (+ more on loud, - more on quiet)
    double transientPreserve = 0.0;// 0..1, less drive on transients
    double density = 0.0;          // 0..1, blend towards a hard knee (more upper harmonics)
    double evenOdd = 0.0;          // -1 (odd only) .. +1 (even only), 0 = curve as designed
    double ceilingDb = 6.0;        // output soft ceiling, -24..+6 dB (+6 = off)
    double toneTilt = 0.0;         // -12..12 dB, spectral distribution of the generated components
    double bits = 8.0;             // Quantization / BitReduction
    double rateHz = 8000.0;        // SampleRateReduction
    double ringHz = 120.0;         // RingModulation carrier
    std::array<double, 7> harmonics { 0.0, 0.0, 0.10, 0.05, 0.02, 0.01, 0.005 }; // H2..H6 targets (Chebyshev), linear amplitudes (= ParamTable defaults)
    bool chebyshevLevelLock = false; // Chebyshev: harmonic amounts independent of the input level
};

struct DriverParams
{
    ModuleCommonParams common;
    DriverMode mode = DriverMode::Warm;
    int stages = 2;                // 1..4
    double stageGainDb = 6.0;
    double bias = 0.1;
    double headroomDb = 0.0;
    double load = 0.5;             // 0..1 output-stage load response
    double tone = 0.0;             // -1..1 tilt
    double presenceDb = 0.0;
    double lowDb = 0.0;            // low-end response
    double highDb = 0.0;           // high-end response
    double compression = 0.0;      // 0..1
    double sag = 0.0;              // 0..1 supply-sag-inspired
    double feedback = 0.3;         // 0..1 global negative feedback (Power Amp mode)
    double couplingHz = 40.0;      // interstage coupling high-pass
};

struct ExciterParams
{
    ModuleCommonParams common;
    ExciterMode mode = ExciterMode::Presence;
    double amount = 0.3;           // 0..1 excitation amount
    double order = 0.5;            // 0..1 low -> high harmonic order emphasis
    double evenOdd = 0.0;          // -1..1
    double focusShift = 0.0;       // octaves, -2..2: shifts the mode's band and focus
    double width = 1.0;            // 0.5..2: scales the mode's band width (log frequency)
    double density = 0.5;
    double dynamicSensitivity = 0.5; // adaptive reduction on dense / sibilant / loud material
    double transientSensitivity = 0.0;
    double saturation = 0.5;       // drive of the harmonic generator
    double softness = 0.5;
};

struct SaturatorParams
{
    ModuleCommonParams common;
    SaturatorType type = SaturatorType::Tube;
    double amount = 1.0;           // generated-component amount
    double bias = 0.0;
    double harmonicBalance = 0.0;  // -1 odd .. +1 even
    double density = 0.0;
    double softness = 0.5;
    double headroomDb = 0.0;
    double tilt = 0.0;             // frequency response pre/de-emphasis, dB
    double lowSat = 1.0;           // relative drive of the low band (FrequencyDependent)
    double highSat = 1.0;          // relative drive of the high band
    double dynamicResponse = 0.0;  // -1..1
    double noiseDb = -120.0;       // added noise floor (off at -120)
    double wow = 0.0;              // Tape Hysteresis: slow speed variation 0..1
    double flutter = 0.0;          // Tape Hysteresis: fast speed variation 0..1
};

struct BandParams
{
    bool solo = false, mute = false, bypass = false;
    double driveDb = 0.0;
    double mix = 1.0;
    double outputDb = 0.0;
    std::array<bool, kNumModules> useModule { true, true, true, true };
    BandStereo stereo = BandStereo::Global;
};

struct EqParams
{
    bool enabled = false;
    double hpHz = 20.0;  int hpSlope = 0;    // slope 0 = off, 1 = 12, 2 = 24, 3 = 48 dB/oct
    double lpHz = 20000.0; int lpSlope = 0;
    double lowShelfHz = 120.0, lowShelfDb = 0.0;
    double bell1Hz = 500.0, bell1Db = 0.0, bell1Q = 0.9;
    double bell2Hz = 3000.0, bell2Db = 0.0, bell2Q = 0.9;
    double highShelfHz = 8000.0, highShelfDb = 0.0;
    double tiltDb = 0.0;
};

/** Graphic EQ on the ISO 1/3-octave centres (see Filters/GraphicEq.h). */
struct GraphicEqParams
{
    bool enabled = false;
    int layout = 2;                     // 0 = 10 bands (octave), 1 = 15 (2/3 octave), 2 = 31 (1/3 octave)
    int position = 1;                   // 0 = before the modules, 1 = at the output
    bool accurate = true;               // interaction-corrected gains
    std::array<double, 31> gainDb {};
};

/** Four-band dynamic EQ at the output (see Filters/DynamicEq.h). */
struct DynamicEqBandParams
{
    bool on = false;
    double hz = 1000.0, q = 1.0, rangeDb = -6.0, thresholdDb = -24.0, attackMs = 5.0, releaseMs = 120.0;
};
struct DynamicEqParams
{
    bool enabled = false;
    std::array<DynamicEqBandParams, 4> band {};
};

/** LFO and envelope follower modulating drive, mix and bias (engine level). */
struct ModulationParams
{
    double lfoRateHz = 1.0;
    int lfoShape = 0;              // 0 sine, 1 triangle, 2 square, 3 saw, 4 random (smoothed steps)
    double lfoDriveDb = 0.0, lfoMix = 0.0, lfoBias = 0.0;
    double envAttackMs = 10.0, envReleaseMs = 200.0;
    double envDriveDb = 0.0, envMix = 0.0, envBias = 0.0;
    int envSource = 0;             // 0 input, 1 external side-chain
    // Tempo sync (host tempo and position; free-running at the host tempo when stopped).
    bool lfoSync = false;
    int lfoDivision = 6;           // see syncDivisionName(): 6 = 1/4
    // LFO 2 (matrix only).
    double lfo2RateHz = 0.5;
    int lfo2Shape = 0;
    bool lfo2Sync = false;
    int lfo2Division = 2;          // 1 bar
    // Step sequencer (matrix source, always on the host tempo).
    static constexpr int kSteps = 16;
    int seqSteps = 16;
    int seqDivision = 12;          // 1/16
    double seqGlide = 0.0;         // 0..1 share of each step spent gliding to the next
    std::array<double, kSteps> seqValue {};
    bool retrigger = false;        // MIDI note-on restarts the LFOs and the sequencer
    // Matrix: source, destination (index into modDestinationIds() + 1; 0 = none), amount (-1..1 of
    // the destination's knob travel).
    struct Slot
    {
        int source = 0;
        int destination = 0;
        double amount = 0.0;
    };
    static constexpr int kSlots = 8;
    std::array<Slot, kSlots> slot {};
    // A/B/C morph: 0 = A, 0.5 = B, 1 = C (snapshots are set with ZhiaEngine::setSnapshot).
    bool morphOn = false;
    double morph = 0.0;
};

struct HarmonicEqParams
{
    double tiltDb = 0.0;           // spectral tilt of the generated components
    double lowCutHz = 20.0;        // no generated energy below
    double highCutHz = 20000.0;    // no generated energy above
};

struct ZhiaParams
{
    IntelligenceMode intelligence = IntelligenceMode::Assisted;
    // HBC
    bool budgetEnabled = false;
    double budgetDb = -20.0;       // allowed weighted generated energy relative to the signal
    BudgetProfile budgetProfile = BudgetProfile::Flat;
    bool masking = false;          // PMM: budget and conflict act on the audible (unmasked) part only
    // SCM
    ConflictMode conflict = ConflictMode::Monitor;
    double conflictThresholdDb = -12.0;
    // DHEE
    double dynamicsAmount = 0.0;   // 0..1 master
    double attackDriveDb = 0.0;    // -18..18
    double sustainDriveDb = 0.0;
    double lowLevelDb = 0.0;       // 0..12 extra excitation on quiet passages
    double peakGuard = 0.0;        // 0..1
    // TIE
    TransientMode transientMode = TransientMode::Off;
    double transientAmount = 0.5;
    // HRE
    double harmonics = 1.0;        // 0..2, scale of the generated components
    double lowPreserveHz = 0.0;    // 0 = off; below this the output is the linear reference
};

/** Clean Chords: notes whose intermodulation is dissonant are distorted apart (ChordSplitter). */
struct ChordParams
{
    double amount = 0.0;           // 0 .. 1; 0 = off (no graph copies run, bit-identical engine)
    bool studio = false;           // look-ahead: better at the attacks, 85 ms of latency
    bool splitFifths = false;      // separate fifths and fourths too
};

struct EngineParams
{
    DistortionParams distortion;
    DriverParams driver;
    ExciterParams exciter;
    SaturatorParams saturator;

    Topology topology = Topology::Serial;
    std::array<ModuleId, kNumModules> order { ModuleId::Driver, ModuleId::Distortion, ModuleId::Saturator, ModuleId::Exciter };
    std::array<int, kNumModules> lane { 0, 0, 1, 1 };   // Split / Send-Return: 0 = A, 1 = B (indexed by ModuleId)
    double laneBalance = 0.5;                            // Split: 0 = A only, 1 = B only
    double sendAmount = 1.0;                             // Send-Return: level sent to lane B (0..1)
    SendPoint sendPoint = SendPoint::Pre;
    double returnAmount = 0.5;                           // Send-Return: level of lane B added to A (0..1)
    double feedback = 0.0;                               // -0.95..0.95: band output fed back to its input
    double feedbackDelayMs = 5.0;                        // extra loop delay (the processing latency adds to it)
    double feedbackToneHz = 4000.0;                      // low-pass in the loop

    int bands = 1;                                       // 1..8
    std::array<double, 7> crossoverHz { 120.0, 400.0, 1200.0, 3000.0, 6000.0, 10000.0, 15000.0 };
    int crossoverType = 0;                               // CrossoverType: LR4, LR8, BW6, BW18, Linear Phase
    std::array<BandParams, 8> band {};

    EqParams preEq, postEq;
    GraphicEqParams graphicEq;
    ModulationParams modulation;
    bool sidechain = false;        // dynamic drive (DHEE, transients) detects the external side-chain
    int cabinetModel = 0;          // Cabinet::Model (0 = off)
    double cabinetMix = 1.0;
    DynamicEqParams dynamicEq;
    HarmonicEqParams harmonicEq;
    ZhiaParams zhia;
    ChordParams chords;
    double adaptDb = 0.0;          // ADAPT: gain into the chain and its inverse after it (the linear part is unchanged)
    double adaptTrimDb = 0.0;      // ADAPT: output trim that keeps the loudness of the input

    StereoMode stereo = StereoMode::Stereo;
    double stereoLink = 1.0;       // detection link 0..1
    double harmonicSpread = 0.0;   // 0..1, mirrored bias between the two channels
    double channelOffsetDb = 0.0;  // drive offset +x on ch0, -x on ch1

    int oversamplingQuality = 0;   // OversamplingQuality
    bool antialias = true;         // ADAA on every curve that supports it
    int adaaOrder = 1;             // 1 or 2 (second order where the curve has a closed-form F2)
    double driveCompensation = 0.5;// k, see HarmonicShaper

    double inputDb = 0.0;
    double outputDb = 0.0;
    double globalDriveDb = 0.0;
    double mix = 1.0;
    bool autoGain = false;         // BS.1770 loudness-matched output
    MonitorMode monitor = MonitorMode::Normal;
    ModuleId monitorModule = ModuleId::Saturator;
    double ceilingDb = 0.0;
    bool ceilingEnabled = false;
    bool bypass = false;
    bool multithreading = true;    // bands shared out over worker threads (identical output)
    bool offlineMaxQuality = false;// offline renders: Auto oversampling 4x higher, High filters -> Ultra
    bool zeroLatency = false;      // Zero Latency: no compensated delay (cores, filters, ceiling, cabinet)
};

const char* moduleName (ModuleId) noexcept;
const char* distortionTypeName (DistortionType) noexcept;
const char* driverModeName (DriverMode) noexcept;
const char* exciterModeName (ExciterMode) noexcept;
const char* saturatorTypeName (SaturatorType) noexcept;

} // namespace zygote::distort::dsp
