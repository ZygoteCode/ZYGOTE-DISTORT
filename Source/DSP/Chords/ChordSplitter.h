#pragma once

#include "DSP/Chords/ResonatorKernel.h"
#include "DSP/Core/DelayLine.h"
#include "DSP/Core/Fft.h"
#include "DSP/Core/MathUtils.h"

#include <array>
#include <vector>

#if defined(_MSC_VER)
 #pragma warning(push)
 #pragma warning(disable : 4324) // the cache-line alignment of the resonator rows pads the class: intended
#endif

namespace zygote::distort::dsp
{
/** Clean Chords, first half (docs/DSP_MATHEMATICS.md 11): splits the signal into three streams that
    always add up to it, so that notes whose intermodulation is dissonant can be distorted apart.

    Streams. Every partial worth it has a resonator z_q that turns at its frequency; all of them
    share one prediction error:
        e[n] = x[n] - sum_q Re (r_q z_q[n-1]),   z_q[n] = r_q z_q[n-1] + g_q e[n],   r_q = e^(j w_q)
    In the steady state Re z_q is exactly the partial q: gain 1 at its own frequency, 0 at every
    other resonator's. The streams 1 and 2 are the sums of their partials; stream 0 is the input
    minus those two. The sum is therefore the input whatever the decisions are, and an error can
    only move something from one distortion to another. Rotations are unitary and sum g_q < 2: the
    bank cannot grow (V = sum |z_q|^2 / g_q never increases without input). No latency.

    Decisions, every 10.7 ms, from a spectrum of 170 ms (resolution) and one of its most recent
    85 ms (what sounds now): peaks -> notes (harmonic series found one after the other, with
    their inharmonicity) -> streams. Octaves, fifths and fourths stay together (their products
    fall on the series of a common sub-octave); the other intervals are separated, minimising the
    conflicts left inside a stream plus the cost of moving what already sounds. Between two
    decisions a phase loop per partial follows vibrato and bends.

    Trust: the share of the signal the resonators predict, 0 .. 1 per sample. Attacks, noise and
    notes not recognised yet are not predicted; the caller fades to the undivided distortion there.

    Look-ahead (Studio): the streams come out lookAhead samples late, the decisions do not.

    Real time: no allocation after prepare(); the analysis is spread over four 32-sample ticks; the
    result does not depend on how the caller partitions the stream. */
class ChordSplitter
{
public:
    static constexpr int kStreams = 3;
    static constexpr int kMaxChannels = 2;
    static constexpr int kMaxNotes = 7;

    struct Note
    {
        double f0 = 0.0, stretch = 0.0;   // f_h = h f0 (1 + stretch h^2 / 2)
        double energy = 0.0;              // share of the energy of all notes
        int stream = 0, id = -1;
        int seen = 0, missing = 0, harmonics = 0;
        bool confirmed = false;           // seen in two frames at least
        std::array<double, 5> track {};   // fundamental in the last frames, newest first
        double motion = 0.0;              // how fast it moves (Hz per second, held for about 150 ms)
    };

    /** Allocates for any look-ahead up to studioLookAhead(). */
    void prepare (double sampleRate, int lookAheadSamples);
    void setLookAhead (int samples) noexcept; // no allocation; call reset() afterwards
    void reset() noexcept;
    /** Separate fifths and fourths too (off: power chords stay whole). */
    void setSplitFifths (bool on) noexcept { splitFifths = on; }

    /** x: n samples per channel. out[k][c]: stream k (the three add up to x, delayed by latency()).
        trust: n values. */
    void process (const double* const* x, int numChannels, int n, double* const (*out)[kMaxChannels], double* trust) noexcept;

    [[nodiscard]] int latency() const noexcept { return lookAhead; }
    /** Samples of look-ahead of the Studio mode: half the analysis window, 85.3 ms. */
    static int studioLookAhead (double sampleRate) noexcept { return (int) std::lround (sampleRate * 4096.0 / 48000.0); }
    /** True while a partial is in (or on its way to or from) the second or third stream. */
    [[nodiscard]] bool isSplit() const noexcept { return split; }
    [[nodiscard]] int noteCount() const noexcept { return numNotes; }
    [[nodiscard]] const Note& note (int k) const noexcept { return notes[(std::size_t) k]; }
    [[nodiscard]] int trackCount() const noexcept { return numTracks; }

private:
    static constexpr int kFrame = 4096, kShort = 2048, kHop = 256; // at the analysis rate (about 24 kHz)
    static constexpr int kTick = 32;                               // control interval, input samples
    static constexpr int kMaxTracks = 128, kActiveTracks = 100;    // a multiple of four; the rest is for resonators fading out
    static constexpr int kMaxPeaks = 160, kMaxHarmonics = 40, kMaxWanted = 280;

    struct Peak
    {
        double hz = 0.0, amp = 0.0;
        double left = 0.0; // amplitude no note explains yet
    };
    /** One partial that deserves a resonator. */
    struct Wanted
    {
        double hz = 0.0, series = 0.0;     // spectral frequency, and the one its note predicts
        double amp = 0.0, worth = 0.0;
        std::array<double, kStreams> share {};
        int note = -1, id = -1, harmonic = 0;
        bool fixed = false;                // too close to a neighbour for a phase loop of its own
    };

    void startFrame() noexcept;
    void runStage() noexcept;
    void collectPeaks() noexcept;
    void findNotes() noexcept;
    void followNotes() noexcept;
    void assignStreams() noexcept;
    void updateTracks() noexcept;
    int listPartials (std::array<Wanted, kMaxWanted>& want) noexcept;
    void tick() noexcept;
    void removeTrack (std::size_t q) noexcept;
    [[nodiscard]] int trackOf (int id, int harmonicNumber) const noexcept;
    [[nodiscard]] int nearestPeak (double hz, double tolerance) const noexcept;
    [[nodiscard]] double wanderOf (std::size_t q) const noexcept;
    static int findPeaks (const std::vector<double>& power, double binHz, double floorAmp, double topHz, Peak* out, int maxCount) noexcept;

    double fs = 48000.0, fa = 24000.0, binHz = 24000.0 / 4096.0, topHz = 9000.0;
    int decimation = 2, decCount = 0, lookAhead = 0, channels = 1;
    bool splitFifths = false, split = false;

    // Analysis: anti-aliasing low-pass, decimation, ring, spectra.
    struct Biquad
    {
        double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;
        std::array<double, kMaxChannels> z1 {}, z2 {};
    };
    std::array<Biquad, 4> antiAlias {};
    Fft fftLong, fftShort;
    std::array<std::vector<double>, kMaxChannels> ring, snapshot;
    std::vector<double> windowLong, windowShort, frame, powerLong, powerShort;
    std::vector<Fft::Complex> spectrum, scratch;
    double normLong = 1.0, normShort = 1.0;
    int ringPos = 0, sinceFrame = 0, stage = 0;
    bool attack = false;                        // a sound begins inside the short window

    std::array<Peak, kMaxPeaks> peaks {};
    int numPeaks = 0;
    double loudest = 0.0;                       // largest peak amplitude of the frame
    std::vector<short> peakBefore;              // per half bin: last peak at or below it (-1 none)

    std::array<Note, kMaxNotes> notes {}, found {};
    int numNotes = 0, numFound = 0, nextId = 1;
    std::array<Note, 8> lost {};                // confirmed notes that vanished a few frames ago (missing > 0)
    using Harmonics = std::array<double, kMaxHarmonics + 1>;
    std::array<Harmonics, kMaxNotes> noteAmp {}, noteHz {}; // per note and harmonic: explained amplitude, peak frequency

    // Resonators, structure of arrays; the first numTracks entries are in use.
    using Row = std::array<double, kMaxTracks>;
    using IntRow = std::array<int, kMaxTracks>;
    int numTracks = 0, tickCount = 0, sinceDistances = 0;
    bool masksMove = false;
    double maskCoeff = 0.0, fadeOut = 0.0;
    ResonatorKernel kernel = nullptr;
    alignas (64) std::array<Row, kMaxChannels> zr {}, zi {};
    alignas (64) Row cosw {}, sinw {}, gain {}, lock {};
    alignas (64) std::array<Row, kStreams - 1> mask {}, maskStep {};
    std::array<Row, kStreams - 1> maskTarget {};
    Row hz {}, targetHz {}, series {}, amp {}, level {}, distance {}, angle {}, turnRe {}, turnIm {};
    IntRow missing {}, ownerNote {}, harmonic {}, trackId {};
    std::array<bool, kMaxTracks> dying {}, fixedHz {};

    std::array<DelayLine, kMaxChannels> delay {};
    double errPower = 0.0, inPower = 0.0, trustNow = 0.0, aPower = 0.0, aUp = 0.0, aDown = 0.0;
};

} // namespace zygote::distort::dsp

#if defined(_MSC_VER)
 #pragma warning(pop)
#endif
