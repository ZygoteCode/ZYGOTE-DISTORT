#pragma once

#include "DSP/Core/Fft.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace zygote::distort::dsp
{
//==================================================================================================
/** Critical bands: Zwicker's table, 0 .. 24 Bark; the last band ends at 20 kHz (nothing above is
    audible). */
struct BarkBands
{
    static constexpr int kBands = 25;
    static constexpr std::array<double, kBands + 1> kEdgesHz { 0.0,    100.0,  200.0,  300.0,  400.0,  510.0,  630.0,
                                                               770.0,  920.0,  1080.0, 1270.0, 1480.0, 1720.0, 2000.0,
                                                               2320.0, 2700.0, 3150.0, 3700.0, 4400.0, 5300.0, 6400.0,
                                                               7700.0, 9500.0, 12000.0, 15500.0, 20000.0 };
    static double centreHz (int k) noexcept
    {
        return k == 0 ? 50.0 : std::sqrt (kEdgesHz[(std::size_t) k] * kEdgesHz[(std::size_t) k + 1]);
    }
    /** Traunmuller's critical-band rate (Bark). */
    static double bark (double hz) noexcept { return 26.81 * hz / (1960.0 + hz) - 0.53; }
    /** Region of the Spectral Conflict Manager a band belongs to (by its centre): < 250 Hz,
        250 Hz - 2 kHz, 2 - 6 kHz, > 6 kHz. */
    static int region (int k) noexcept
    {
        const double f = centreHz (k);
        return f < 250.0 ? 0 : (f < 2000.0 ? 1 : (f < 6000.0 ? 2 : 3));
    }
};

//==================================================================================================
/** PMM: psychoacoustic masking model (docs/DSP_MATHEMATICS.md 7.6). Every hop (N / 2, N = 1024 at
    48 kHz, about 21 ms) a Hann-windowed spectrum of three streams, each summed in power over the
    channels: the linear reference r (the masker), the generated components before the conflict
    manager, and the generated components the budget measures.
      - band energies on the Bark bands (mean-square units: a sine of amplitude A gives A^2 / 2);
      - tonality of the reference per band from its spectral flatness over the neighbouring bands,
        alpha = min(SFM_dB / -60, 1) (Johnston 1988), offset O = alpha (14.5 + z) + (1 - alpha) 5.5 dB;
      - spreading function (Schroeder et al. 1979), renormalised so a flat spectrum keeps its level;
      - absolute threshold of hearing (Terhardt 1979), a full-scale sine taken as 100 dB SPL;
      - forward masking: the threshold decays by at most 25 dB per 100 ms.
    The audible part of the generated components in a band is their excess over the threshold
    (as the noise-to-mask ratio of Brandenburg's NMR and of PEAQ). Totals are averaged over 200 ms. */
class MaskingModel
{
public:
    static constexpr int kBands = BarkBands::kBands;
    static constexpr int kRegions = 4;
    static constexpr int kStreams = 3;
    enum Stream { kReference = 0, kGeneratedPre = 1, kGenerated = 2 };

    void prepare (double sampleRate);
    void reset() noexcept;

    /** One sample of every channel of the three streams; analyses a frame every hop samples. */
    void push (const double* reference, const double* generatedPre, const double* generated, int numChannels) noexcept
    {
        const int C = numChannels < 1 ? 1 : (numChannels > 2 ? 2 : numChannels);
        for (int c = 0; c < C; ++c)
        {
            ring[kReference][(std::size_t) c][(std::size_t) pos] = reference[c];
            ring[kGeneratedPre][(std::size_t) c][(std::size_t) pos] = generatedPre[c];
            ring[kGenerated][(std::size_t) c][(std::size_t) pos] = generated[c];
        }
        channels = C;
        pos = (pos + 1) & mask;
        if (++sinceFrame >= hop)
        {
            sinceFrame = 0;
            analyse();
        }
    }

    /** Band weights of the budget (|W(f)|^2 of its weighting profile at the band centres). */
    void setWeights (const std::array<double, kBands>& w) noexcept { weights = w; }

    /** Weighted audible generated energy over the reference (dB, capped at +60): the budget's R. */
    [[nodiscard]] double audibleRatioDb() const noexcept { return ratioDb (sAudW, sRef); }
    /** Share of the generated energy below the threshold (0 .. 1); -1 without generated energy. */
    [[nodiscard]] double maskedFraction() const noexcept
    {
        return sGen > 1.0e-14 ? std::clamp (1.0 - sAud / sGen, 0.0, 1.0) : -1.0;
    }
    /** Audible generated energy before the conflict manager over the reference, per region (dB). */
    [[nodiscard]] double regionAudibleDb (int r) const noexcept { return ratioDb (sRegAud[(std::size_t) r], sRegRef[(std::size_t) r]); }
    [[nodiscard]] std::uint64_t frameCount() const noexcept { return frames; }
    [[nodiscard]] int hopSize() const noexcept { return hop; }

    /** Last frame, for display: masking threshold, reference and generated band levels (dB). */
    std::array<double, kBands> thresholdDb {}, referenceDb {}, generatedDb {};

private:
    void analyse() noexcept;
    static double ratioDb (double num, double den) noexcept
    {
        if (num <= 1.0e-15)
            return -120.0;
        const double d = std::max (den, num * 1.0e-6);
        return std::min (60.0, 10.0 * std::log10 (num) - 10.0 * std::log10 (d));
    }

    double fs = 48000.0;
    int n = 1024, hop = 512, mask = 1023, pos = 0, sinceFrame = 0, channels = 1;
    std::uint64_t frames = 0;
    Fft fft;
    std::vector<double> window, frame, bandPower;
    std::vector<Fft::Complex> spectrum, scratch;
    std::array<std::array<std::vector<double>, 2>, kStreams> ring;
    std::array<std::vector<double>, kStreams> power; // per bin, summed over channels
    std::array<int, kBands> firstBin {}, lastBin {}, tonalFirst {}, tonalLast {};
    std::array<std::array<double, kBands>, kBands> spread {};
    std::array<double, kBands> renorm {}, athPower {}, previous {}, weights {}, bark {};
    std::array<int, kBands> regionOf {};
    double norm = 1.0, decay = 1.0, aSmooth = 0.0;
    double sRef = 0.0, sAudW = 0.0, sGen = 0.0, sAud = 0.0;
    std::array<double, kRegions> sRegAud {}, sRegRef {};
};

//==================================================================================================
/** SRC: source recognition (docs/DSP_MATHEMATICS.md 7.7). Frames of the mono input (Hann,
    N = 2048 at 48 kHz, hop N / 2, zero-padded to 2N for a linear autocorrelation); per active
    frame (above -60 dBFS): level, spectral centroid, 85 % roll-off, low (< 200 Hz) and high
    (> 4 kHz) energy shares, spectral flatness (100 Hz - 8 kHz), band flux (onsets), pitch
    strength and fundamental (normalised autocorrelation, 60 Hz - 1 kHz), the share of eight
    octave bands (40 Hz - 16 kHz) and the syllabic modulation of the level (2 - 8 Hz).
    Bias-corrected exponential averages over about 3 s give 21 features; a multinomial model
    trained on held-out-tested stems (scripts/train_source_classifier.py) gives the probabilities
    of Vocal, Drums, Bass, Instrument and Mix. Deterministic: frames fall on fixed sample
    positions, whatever the host's block size. */
class SourceClassifier
{
public:
    enum Source : int { Vocal = 0, Drums, Bass, Instrument, Mix, kClasses };
    static constexpr int kFeatures = 21;
    static constexpr int kFluxBands = 40;
    static constexpr int kOctaves = 8; // groups of five flux bands

    void prepare (double sampleRate);
    void reset() noexcept;

    void push (double mono) noexcept
    {
        if (decimation > 1)
        {
            // Fourth-order Butterworth low-pass at 20 kHz, then every decimation-th sample.
            for (auto& st : aa)
            {
                const double y = st.b0 * mono + st.z1;
                st.z1 = st.b1 * mono - st.a1 * y + st.z2;
                st.z2 = st.b2 * mono - st.a2 * y;
                mono = y;
            }
            if (++decCount < decimation)
                return;
            decCount = 0;
        }
        ring[(std::size_t) pos] = mono;
        pos = (pos + 1) & mask;
        if (++sinceFrame >= hop)
        {
            sinceFrame = 0;
            analyse();
        }
    }

    /** Aggregated features (valid once evidence() > 0). */
    [[nodiscard]] const std::array<double, kFeatures>& features() const noexcept { return feat; }
    [[nodiscard]] const std::array<double, kClasses>& probabilities() const noexcept { return prob; }
    /** Weight of the active frames seen (0 .. 1, about 0.4 after 1.5 s of signal). */
    [[nodiscard]] double evidence() const noexcept { return wAll; }
    /** Recognised source with hysteresis, -1 until there is enough evidence. */
    [[nodiscard]] int source() const noexcept { return current; }
    [[nodiscard]] double confidence() const noexcept { return current >= 0 ? prob[(std::size_t) current] : 0.0; }
    [[nodiscard]] int hopSize() const noexcept { return hop; }
    static const char* name (int source) noexcept;

    /** Applies the trained model to a feature vector (also used by the tests). */
    static void classify (const std::array<double, kFeatures>& f, std::array<double, kClasses>& p) noexcept;

private:
    void analyse() noexcept;

    struct Biquad
    {
        double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0, z1 = 0.0, z2 = 0.0;
    };
    std::array<Biquad, 2> aa {};
    int decimation = 1, decCount = 0;
    double fs = 48000.0;
    int n = 2048, nfft = 4096, hop = 1024, mask = 2047, pos = 0, sinceFrame = 0;
    int tauMin = 48, tauMax = 800;
    Fft fft;
    std::vector<double> ring, window, frame, power, prevBand, band, acf, windowAcf;
    std::vector<Fft::Complex> spectrum, scratch;
    std::array<int, kFluxBands + 1> fluxEdge {};
    int binLo = 1, binHi = 1, flatLo = 1, flatHi = 1, lowBin = 1, highBin = 1;
    double norm = 1.0, aAvg = 0.0;
    bool prevActive = false;
    // Bias-corrected exponential averages.
    double wAll = 0.0, wFlux = 0.0, wVoiced = 0.0;
    double mLevel = 0.0, mLevel2 = 0.0, mCent = 0.0, mCent2 = 0.0, mRoll = 0.0, mLow = 0.0, mHigh = 0.0, mFlat = 0.0;
    double mFlux = 0.0, mOnset = 0.0, mPitch = 0.0, mVoiced = 0.0, mF0 = 0.0, mMod = 0.0;
    std::array<double, kOctaves> mOct {};
    // Band-pass (about 2 - 8 Hz) of the frame level, at the frame rate.
    double modB0 = 0.0, modA1 = 0.0, modA2 = 0.0, modX1 = 0.0, modX2 = 0.0, modY1 = 0.0, modY2 = 0.0;
    std::array<double, kFeatures> feat {};
    std::array<double, kClasses> prob { 0.2, 0.2, 0.2, 0.2, 0.2 };
    int current = -1;
};

} // namespace zygote::distort::dsp
