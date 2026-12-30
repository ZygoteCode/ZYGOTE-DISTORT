#pragma once

#include "DSP/Chords/ChordSplitter.h"
#include "DSP/Core/DelayLine.h"
#include "DSP/Core/Smoothing.h"
#include "DSP/Engine/BandWorkers.h"
#include "DSP/Engine/EngineParams.h"
#include "DSP/Engine/Modulation.h"
#include "DSP/Engine/ModuleGroup.h"
#include "DSP/Filters/Cabinet.h"
#include "DSP/Filters/Crossover.h"
#include "DSP/Filters/DynamicEq.h"
#include "DSP/Filters/EqChain.h"
#include "DSP/Filters/GraphicEq.h"
#include "DSP/Modules/DistortionModule.h"
#include "DSP/Modules/DriverModule.h"
#include "DSP/Modules/ExciterModule.h"
#include "DSP/Modules/SaturatorModule.h"
#include "DSP/ZHIA/Zhia.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <vector>

namespace zygote::distort::dsp
{
/** Block summary for meters and the verification display (plain data, filled by process()). */
struct EngineMeters
{
    float inPeak[2] {}, outPeak[2] {};
    float inRmsDb = -120.0f, outRmsDb = -120.0f;
    float inLufsM = -120.0f, outLufsM = -120.0f, inLufsS = -120.0f, outLufsS = -120.0f;
    float crestInDb = 0.0f, crestOutDb = 0.0f;
    float correlation = 1.0f;
    float dcOut = 0.0f;
    float harmonicRatioDb = -120.0f;   // generated components / linear reference, last call (capped at +60 dB)
    float generatedDb = -120.0f;       // the same averaged over 200 ms (as the budget), for display
    double generatedEnergy = 0.0, referenceEnergy = 0.0; // sums over channels and samples of the last process() call
    float budgetReductionDb = 0.0f, budgetTrimDb = 0.0f, budgetRatioDb = -120.0f; // drive reduction, trim of d, weighted ratio after trim
    float conflictGainDb[4] {}, conflictExcessDb[4] {};
    float moduleActivityDb[4] {};
    float transient = 0.0f;
    float autoGainDb = 0.0f;
    float exciterAdaptive = 1.0f;
    float centroidHz = 0.0f, flatness = 0.0f, flux = 0.0f;
    float outTruePeakDb = -120.0f;     // highest output true peak of the last process() call (dBTP)
    float inLufsI = -120.0f, outLufsI = -120.0f; // integrated loudness since the last reset (BS.1770-4)
    // PMM (masking model): audible generated energy / reference (weighted as the budget), share of
    // the generated energy below the masking threshold (-1: none generated), valid while on.
    bool maskingOn = false;
    float audibleDb = -120.0f, maskedShare = -1.0f;
    float maskThresholdDb[BarkBands::kBands] {}, maskReferenceDb[BarkBands::kBands] {}, maskGeneratedDb[BarkBands::kBands] {};
    // SRC (source recognition): -1 until there is enough evidence.
    int source = -1;
    float sourceConfidence = 0.0f;
    float sourceProbability[SourceClassifier::kClasses] {};
    // Modulation: current value of every source (index ModSource), morph position, sequencer step.
    bool modActive = false;
    float modValue[(int) ModSource::Count] {};
    float morphPosition = 0.0f;
    int seqStep = -1;
    int latency = 0;
    bool fading = false;               // a structural transition (crossfade or fade) is running
    // Clean Chords: the notes the splitter hears and their streams, how far it is used now
    // (trust x amount) and the generated level it leaves to the match.
    struct ChordNote
    {
        float hz = 0.0f, energy = 0.0f;
        int stream = 0;
    };
    bool chordsOn = false;
    int chordNotes = 0;
    ChordNote chordNote[ChordSplitter::kMaxNotes] {};
    float chordTrust = 0.0f, chordMatchDb = 0.0f;
    float adaptDb = 0.0f;              // gain of ADAPT now
};

/** ZHIA engine: the whole plugin signal path, independent of JUCE (docs/ARCHITECTURE.md).

    input gain -> stereo domain (L/R or M/S) -> analysis (HAE) -> pre-EQ -> GRAPH -> post-EQ
    -> generated components d = y - r -> conflict management (SCM) -> harmonic EQ -> low preserve
    -> budget trim -> harmonics amount -> decode -> dry/wet with the aligned dry, monitor modes
    -> auto gain (BS.1770) -> output gain -> soft ceiling -> bypass.

    GRAPH (one "slot"): band split (1-8 LR bands, all-pass compensated) -> per band: optional
    feedback injection and stereo-domain override -> module groups (one up/down sampling per run
    of consecutive modules, at a rate chosen per band) in serial, parallel, two-lane or send/return
    topology, with the linear reference of every path -> band mix/gain/solo/mute/bypass -> aligned
    sum. Bands have their own latencies (lower bands need less oversampling) and are aligned to the
    slot latency.

    Structural changes (module enable and algorithm oversampling, topology, order, lanes, band
    count, crossover slope, per-band module use and stereo, oversampling quality) are applied to the
    second slot, which is pre-rolled in parallel (its own latency plus 10 ms) and then crossfaded in
    over 20 ms: the old configuration keeps sounding until the new one takes over. A stereo-mode
    change, which affects the whole engine, uses a 5 ms fade-out and fade-in instead.

    Real-time contract: all memory is allocated in prepare(); process() splits the host block into
    sub-blocks of at most 32 samples aligned to a global sample counter, so the output does not
    depend on the host block size. */
class ZhiaEngine
{
public:
    static constexpr int kMaxBands = MultibandSplitter::kMaxBands;

    /** Optional stereo analysis taps written by process() (for the spectrum display): input after
        the input gain, final output, and the generated components ([0] left, [1] right; with one
        channel both get the same signal). Each non-null pointer must hold numSamples. */
    struct Tap
    {
        std::array<float*, 2> input {}, output {}, generated {};
        std::array<float*, 2> analysis {}; // the signal chosen with setAnalysisTarget()
    };

    /** Signal of the analysis tap (spectrum per band and per module, never what is heard). */
    enum class AnalysisKind : int
    {
        Output = 0,        // the plugin output
        BandOutput,        // one band's processed signal
        BandGenerated,     // one band's generated components
        ModuleGenerated,   // one module's own generated components (in one band, or all: band -1)
    };

    ZhiaEngine();
    void prepare (double sampleRate, int maxBlockSize, int numChannels);
    void reset() noexcept;
    void setParameters (const EngineParams& p) noexcept;
    /** sidechain: optional external detection input (numSamples samples per channel). */
    void process (float* const* io, int numChannels, int numSamples, const Tap* tap = nullptr, const float* const* sidechain = nullptr,
                  int sidechainChannels = 0) noexcept;

    /** Hands a user cabinet response (at `sampleRate`, resampled here linearly is not done: the
        caller passes it at the engine rate) to the audio thread. Any thread; never blocks: the
        newest response is picked up at the next 32-sample boundary. */
    void submitUserCabinet (const float* taps, int numTaps) noexcept;

    /** Parameter values in paramTable() order (natural units) as the host has them now: the base of
        the modulation matrix and of the A/B/C morph. Call with setParameters (no allocation); the
        matrix and the morph act only once values have been given. */
    void setParameterValues (const float* values, int count) noexcept;
    /** A/B/C morph snapshot (natural units, table order). Any thread but the audio thread; never
        blocks the audio thread. values == nullptr clears the slot (it then follows the current
        parameters). */
    void setSnapshot (int slot, const float* values, int count) noexcept;
    /** Host transport at the first sample of the next process() call (stopped: the synchronised
        sources run freely at this tempo). */
    void setTransport (bool playing, double bpm, double ppqPosition) noexcept;
    /** MIDI note for the next process() call (sample offset from its start; any order; at most
        256 per call, the rest is ignored). */
    void addMidiNote (int sampleOffset, bool noteOn, int note, int velocity) noexcept;
    /** Chooses the analysis tap's signal; any thread (taken at the next 32-sample boundary). While
        the plugin's own monitor plays one module's harmonics, the module view follows it. */
    void setAnalysisTarget (AnalysisKind kind, int band, int module) noexcept
    {
        analysisRequest.store (((int) kind & 0xFF) | ((band + 1) & 0xFF) << 8 | (module & 0xFF) << 16, std::memory_order_relaxed);
    }
    /** Starts new integrated loudness measurements (input and output); any thread. */
    void resetIntegratedLoudness() noexcept { integratedReset.store (true, std::memory_order_relaxed); }

    /** Clean Chords runs copies of the graph, one per stream and band. They are allocated when the
        feature is first used: prepare() does it when the parameters ask for it; when it is switched
        on while running, the engine keeps the plain sound until allocateChordGraphs() has been
        called from any thread but the audio thread (poll chordGraphsMissing(), e.g. on a timer).
        Offline renders allocate on the spot. */
    [[nodiscard]] bool chordGraphsMissing() const noexcept { return chordBandsWanted.load (std::memory_order_relaxed) > chordBands.load (std::memory_order_relaxed); }
    void allocateChordGraphs();

    /** Offline (non-real-time) rendering, as the host says; read at the next prepare(), where
        the Max Quality Offline setting then raises the Auto oversampling and the filter quality
        (the latency is reported again by prepare()). */
    void setNonRealtime (bool offline) noexcept { pendingOffline = offline; }
    [[nodiscard]] bool offlineBoostActive() const noexcept { return offlineBoost; }
    /** Oversampling factor a module of a band runs at in the active configuration (1 when the
        module is off); for measurement reports. */
    [[nodiscard]] int oversamplingFactor (ModuleId m, int band = 0) const noexcept
    {
        const auto& c = slots[(std::size_t) active].cfg;
        if (band < 0 || band >= c.bands || ! c.enabled[(std::size_t) m])
            return 1;
        return 1 << c.stages[(std::size_t) band][(std::size_t) m];
    }
    /** Band worker statistics: worker threads, jobs they ran, jobs the calling thread ran. */
    [[nodiscard]] int workerThreads() const noexcept { return workers.size(); }
    [[nodiscard]] long long jobsOnWorkers() const noexcept { return workers.jobsOnWorkers(); }
    [[nodiscard]] long long jobsOnCaller() const noexcept { return workers.jobsOnCaller(); }
    [[nodiscard]] double getSampleRate() const noexcept { return fs; }

    [[nodiscard]] int getLatencySamples() const noexcept { return latency; }
    [[nodiscard]] const EngineMeters& getMeters() const noexcept { return meters; }
    [[nodiscard]] const EngineParams& getParameters() const noexcept { return params; }
    /** Latency the engine will report for a parameter set (planning, e.g. for the host). */
    [[nodiscard]] int latencyFor (const EngineParams& p) const noexcept;
    /** Oversampling stages of a module in a band (resolves Auto with the algorithm and the band's
        upper edge). */
    [[nodiscard]] int stagesFor (const EngineParams& p, ModuleId m, int band) const noexcept;
    /** Highest explicit oversampling stage count at a base rate: the processing rate stays at or
        below kMaxProcessingRate (32x at 48 kHz). */
    [[nodiscard]] static int maxStagesAt (double baseRate) noexcept;
    static constexpr double kMaxProcessingRate = 32.0 * 48000.0;
    /** True while a structural transition is running. */
    [[nodiscard]] bool inTransition() const noexcept { return phase != Phase::Steady || structState != 0; }

private:
    struct Config
    {
        Topology topology = Topology::Serial;
        std::array<ModuleId, kNumModules> order {};
        std::array<int, kNumModules> lane {};
        std::array<bool, kNumModules> enabled {};
        std::array<std::array<int, kNumModules>, kMaxBands> stages {}; // resolved per band and module
        std::array<std::array<int, kNumModules>, kMaxBands> depth {};  // core depth at the module rate
        int quality = 0;
        int bands = 1;
        int crossoverType = 0;
        int cabinet = 0;                       // Cabinet::Model (0 = off: no convolution, no latency)
        StereoMode stereo = StereoMode::Stereo;
        SendPoint sendPoint = SendPoint::Pre;
        std::array<std::array<bool, kNumModules>, kMaxBands> use {};
        std::array<BandStereo, kMaxBands> bandStereo {};
        bool zero = false;                     // Zero Latency mode
        int chords = 0;                        // Clean Chords: 0 off, 1 live, 2 studio (look-ahead)
        bool operator== (const Config&) const = default;
    };

    /** One band of one slot: its four modules, their groups and every alignment delay. */
    struct BandGraph
    {
        DistortionModule distortion;
        DriverModule driver;
        ExciterModule exciter;
        SaturatorModule saturator;
        std::array<ModuleBase*, kNumModules> module {};
        std::array<ModuleGroup, kNumModules> groups {};
        int groupCount = 0;
        std::array<int, kNumModules> groupLane {};   // lane of each group (0 = A, 1 = B)
        int parallelCount = 0;                       // members of the parallel groups (averaging)
        std::array<int, 2> laneLatency {};
        int latency = 0;                             // band latency (base samples)
        std::array<std::array<DelayLine, kMaxChannels>, 2> laneW {}, laneT {}, laneMon {};
        std::array<DelayLine, kMaxChannels> padW {}, padT {}, padMon {}, dry {};
        std::array<std::array<DelayLine, kMaxChannels>, kNumModules> monPass {}; // monitored part through later groups
        SmoothedValue mix, out, gate;
        bool skipped = false;
        // Feedback loop (base rate).
        std::array<std::vector<double>, kMaxChannels> fbLine {};
        int fbWrite = 0;
        std::array<Svf, kMaxChannels> fbLp {};
        std::array<DcBlocker, kMaxChannels> fbDc {};
        double appliedFbTone = -1.0;
    };

    /** Input and outputs of one band in the current sub-block (each band job owns its entry). */
    struct BandIO
    {
        double in[kMaxChannels][kSubBlock] {}, w[kMaxChannels][kSubBlock] {}, t[kMaxChannels][kSubBlock] {}, m[kMaxChannels][kSubBlock] {};
    };

    /** Clean Chords of one slot (docs/ARCHITECTURE.md, Engine v4): the splitter, a copy of the band graphs
        per stream, the level of every stream, the loudness match and the look-ahead delays. */
    struct ChordGraph
    {
        static constexpr int kStreams = ChordSplitter::kStreams;
        ChordSplitter splitter;
        std::array<std::array<MultibandSplitter, kMaxChannels>, kStreams> bandSplit {};
        std::array<std::array<std::unique_ptr<BandGraph>, kMaxBands>, kStreams> band {}; // the first chordBands bands exist
        std::array<std::array<BandIO, kMaxBands>, kStreams> io {};
        // Every stream drives the curves at the level of the whole signal: u_k / rho_k in, rho_k out,
        // rho_k^2 = its share of the power (60 ms).
        std::array<double, kStreams> power {};
        double total = 0.0;
        double rho[kStreams][kSubBlock] {}, trust[kSubBlock] {};
        std::array<DelayLine, kStreams> rhoDelay {};
        DelayLine trustDelay;
        // The split generated part is matched in K-weighted loudness to the undivided one.
        std::array<KWeighting, kMaxChannels> weighWhole {}, weighSplit {};
        double loudWhole = 0.0, loudSplit = 0.0, match = 1.0;
        // The copies run only while some partial is outside the first stream.
        enum class Gate
        {
            Idle,
            Warming,
            Open,
            Closing
        } gate = Gate::Idle;
        int gateCount = 0;
        double opening = 0.0;
        [[nodiscard]] bool running() const noexcept { return gate != Gate::Idle; }
        // Studio: everything else that enters the slot waits for the look-ahead.
        std::array<DelayLine, kMaxChannels> lookIn {}, lookDry {}, lookInput {}, lookTau {}, lookTransient {}, lookDrive {};
    };

    struct Slot
    {
        Config cfg;
        bool valid = false;
        std::array<MultibandSplitter, kMaxChannels> splitter {};
        std::array<double, 7> appliedCrossover {};
        std::array<BandGraph, kMaxBands> band;
        int chain = 0;                               // slot latency without the output stage
        std::array<DelayLine, kMaxChannels> dryMix {}, dryBypass {}, transientDelay {};
        std::array<DelayLine, kMaxChannels> ctlTransient {}, ctlDrive {}; // controls aligned with linear-phase bands
        Cabinet cabinet;
        std::array<DelayLine, kMaxChannels> cabDryY {}, cabDryR {};       // uncabinet paths for the Cabinet Mix
        std::array<BandIO, kMaxBands> bandIo {};
        std::unique_ptr<ChordGraph> chords;          // Clean Chords (exists once the feature has been used)
        int look = 0;                                // its look-ahead, part of the slot latency
        DelayLine adaptDelay;                        // ADAPT gain - 1, aligned with the slot output
        [[nodiscard]] int latency() const noexcept { return chain + look; }
    };
    /** Context of the band jobs of one sub-block. */
    struct BandJobs
    {
        ZhiaEngine* engine = nullptr;
        Slot* slot = nullptr;
        const ModuleControl* ctl = nullptr;
        int channels = 2, n = 0;
    };
    static void bandJob (void* context, int band) noexcept;

    enum class Phase
    {
        Steady,
        PreRoll,
        Fade
    };

    /** Per-sub-block outputs of one slot. */
    struct SlotIO
    {
        double y[kMaxChannels][kSubBlock] {}, r[kMaxChannels][kSubBlock] {}, mon[kMaxChannels][kSubBlock] {};
        double dm[kMaxChannels][kSubBlock] {}, db[kMaxChannels][kSubBlock] {}, tau[kMaxChannels][kSubBlock] {};
        double an[kMaxChannels][kSubBlock] {}; // analysis tap (band or module view)
    };
    using Block = double[kMaxChannels][kSubBlock];

    /** planning: as if the graph copies of Clean Chords were there. */
    Config configFor (const EngineParams& p, bool planning = false) const noexcept;
    int bandLatency (const Config& c, int b) const noexcept;
    int slotLatency (const Config& c) const noexcept;
    void applyConfig (Slot& s, const Config& c) noexcept;
    void resetSlot (Slot& s) noexcept;
    void processSlot (Slot& s, const Block& in, const Block& x, const Block& u, const Block& tauIn, const ModuleControl& ctl, int C,
                      int n, SlotIO& io) noexcept;
    /** The slot itself; `now` is the graph input before the look-ahead of Clean Chords. */
    void runSlot (Slot& s, const Block& now, const Block& in, const Block& x, const Block& u, const Block& tauIn, const ModuleControl& ctl, int C,
                  int n, SlotIO& io) noexcept;
    void runBand (Slot& s, BandGraph& bg, int b, double* const* w, double* const* t, double* const* mon, int C, int n, const ModuleControl& ctl) noexcept;
    static void linkBand (BandGraph& b) noexcept;
    void prepareBand (BandGraph& b);
    static void resetBand (BandGraph& b) noexcept;
    void configureBand (Slot& s, BandGraph& bg, int b, int chain) noexcept;
    // Clean Chords (ZhiaEngineChords.cpp)
    void addChordGraphs(); // with chordMutex held
    void prepareChords (ChordGraph& g);
    void applyChordConfig (Slot& s, int bandChain) noexcept;
    static void resetChords (ChordGraph& g, int bands) noexcept;
    void splitChords (Slot& s, const Block& in, int C, int n) noexcept;
    void mergeChords (Slot& s, int C, int n) noexcept;
    void runLane (BandGraph& bg, int lane, double* const* w, double* const* t, double* const* mon, int C, int n,
                  const ModuleControl& ctl, int monModule) noexcept;
    void processSubBlock (const float* const* in, float* const* out, int offset, int n, int numChannels, const Tap* tap,
                          const float* const* sidechain, int sidechainChannels) noexcept;
    double lfoValue (double phase) noexcept;
    static double shapeValue (int shape, double phase, double random) noexcept;
    void applyParameters (const EngineParams& p) noexcept;
    void applyModulation() noexcept;
    double sequencerValue (int* step) const noexcept;
    void handleMidi (int offsetInCall) noexcept;
    void updateModuleParameters() noexcept;
    void startTransitionIfNeeded() noexcept;

    double fs = 48000.0;
    int preparedChannels = 2;
    bool prepared = false;
    EngineParams params;
    int latency = 1;

    std::array<Slot, 2> slots;
    // Clean Chords: bands whose graph copies exist (written by allocateChordGraphs(), read once per
    // segment by the audio thread) and bands the parameters ask for.
    std::atomic<int> chordBands { 0 }, chordBandsWanted { 0 };
    std::mutex chordMutex;
    int chordBandsSeen = 0;
    bool forceChordUpdate = false, atSegmentStart = true;
    SmoothedValue chordSm, adaptSm;
    double chordAmount[kSubBlock] {}, adaptGain[kSubBlock] {};
    double aRho = 0.0, aMatch = 0.0;
    int active = 0;
    Phase phase = Phase::Steady;
    int phaseLeft = 0, fadeLength = 1, fadePos = 0;
    Config requested {};
    bool hasRequest = false;

    std::array<EqChain, kMaxChannels> preEq {}, postEqY {}, postEqR {};
    GraphicEq graphicEq;
    DynamicEq dynamicEq;
    int appliedGeqPosition = -1;
    // Modulation
    double lfoPhase = 0.0, lfoRandom = 0.0, lfoRandomTarget = 0.0, lfoRandomSmooth = 0.0, modEnv = 0.0;
    std::uint32_t lfoSeed = 0x1234567u;

    // Modulation matrix, sequencer, MIDI, morph (docs/DSP_MATHEMATICS.md 9).
    EngineParams hostParams {};
    std::vector<float> hostValues, effValues, morphValues;
    bool haveHostValues = false, modActive = false;
    std::uint64_t hostValuesVersion = 0, morphCacheVersion = ~0ull;
    double morphCachePosition = -1.0;
    static constexpr int kSnapshots = 3;
    std::array<std::vector<float>, kSnapshots> snapshot, snapshotNorm, snapStaging;
    std::array<bool, kSnapshots> snapValid {}, snapStagingValid {};
    std::array<std::atomic<int>, kSnapshots> snapState {}; // 0 idle, 1 writing, 2 ready, 3 reading
    bool snapChanged = false;
    int morphTableIndex = -1;
    struct Transport
    {
        bool playing = false;
        double bpm = 120.0, ppq = 0.0;
    } transport;
    struct MidiNote
    {
        int offset = 0;
        bool on = false;
        int note = 60, velocity = 0;
    };
    static constexpr int kMaxMidi = 256;
    std::array<MidiNote, kMaxMidi> midi {};
    int midiCount = 0, midiNext = 0;
    std::array<bool, 128> held {};
    int heldCount = 0;
    std::uint64_t callStartSample = 0;
    double beatClock = 0.0, beatOrigin = 0.0;
    // ppq of absolute sample 0 at the current tempo: positions derive from the sample index, so a
    // render is identical whatever the host's block size (re-anchored on jumps and tempo changes).
    double ppqAnchor = 0.0, anchorBps = 0.0;
    bool anchorValid = false;
    double lfo2Phase = 0.0, lfo2Random = 0.0, lfo2Smooth = 0.0, lastLfo1 = 0.0, lastLfo2 = 0.0, lastEnv = 0.0;
    std::uint32_t lfo2Seed = 0x7654321u;
    double gate = 0.0, gateTarget = 0.0, gateCoeff = 0.0, velocityValue = 0.0, noteValue = 0.0;
    bool matrixUsesLfo1 = false, matrixUsesLfo2 = false, matrixUsesEnv = false;
    std::vector<char> morphExcluded;
    std::array<double, (std::size_t) ModSource::Count> srcValue {};
    int seqStepNow = -1;
    double morphNow = 0.0;
    // User cabinet mailbox (0 free, 1 writing, 2 ready, 3 reading)
    std::vector<double> cabStaging;
    std::atomic<int> cabStagingState { 0 };
    int cabStagingTaps = 0;
    std::array<TiltFilter, kMaxChannels> harmTilt {};
    std::array<Svf, kMaxChannels> harmLowCut {}, harmHighCut {};
    std::array<ButterworthFilter, kMaxChannels> lowPreserve {};
    HarmonicEqParams appliedHarmEq {};
    double appliedLowPreserve = -1.0;
    std::array<TransientDetector, kMaxChannels> transient {};
    SpectralDescriptors descriptors;
    LoudnessMeter loudIn, loudOut, loudFinal;
    BudgetController budget;
    ConflictManager conflict;
    MaskingModel masking;
    SourceClassifier classifier;
    BandWorkers workers;
    bool pendingOffline = false, offlineBoost = false;
    TruePeakMeter truePeak;
    std::atomic<int> analysisRequest { 0 };
    std::atomic<bool> integratedReset { false };
    AnalysisKind analysisKind = AnalysisKind::Output;
    int analysisBand = -1, analysisModule = 0;
    BudgetProfile effectiveProfile (const ZhiaParams& z) const noexcept;
    std::array<HarmonicShaper, kMaxChannels> ceiling {};
    double ceilingLimit = 1000.0;
    HarmonicShaper::Settings ceilingSettings {};

    SmoothedValue inGain, outGain, mixSm, harmonicsSm, autoGainSm;
    double lastAutoGainDb = 0.0, lastAutoGainLin = 1.0;
    double bypassFade = 0.0, bypassStep = 0.0;
    double structFade = 1.0, structStep = 0.0;
    int structState = 0; // stereo-mode change: 0 steady, -1 fading out, +1 fading in
    std::uint64_t sampleCounter = 0;

    // Last parameter copies handed to the modules (re-sent only when they change).
    DistortionParams lastDist {};
    DriverParams lastDrv {};
    ExciterParams lastExc {};
    SaturatorParams lastSat {};
    bool lastAntialias = true;
    int lastAdaaOrder = 1;
    double lastComp = -1.0;
    bool forceModuleUpdate = true;

    EngineMeters meters;
    double blockInSq = 0.0, blockOutSq = 0.0, blockLR = 0.0, blockLL = 0.0, blockRR = 0.0, blockDc = 0.0;
    double blockInPeak = 0.0, blockOutPeak = 0.0, blockGenSq = 0.0, blockRefSq = 0.0, blockTransient = 0.0;
    int blockSamples = 0;
};

} // namespace zygote::distort::dsp
