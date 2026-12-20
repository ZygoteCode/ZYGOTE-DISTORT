# Real-time signal analysis and distortion measurement for ZYGOTE DISTORT

Scope: (a) cheap, stable real-time descriptors of the input that do not assume periodicity, to drive adaptive processing; (b) correct measurement of THD, THD+N, individual harmonics, IMD and aliasing, offline (test suite) and inside the plugin (background thread).

Labels: [ESTABLISHED] textbook or mathematical fact; [PAPER: x] peer-reviewed or conference paper; [STANDARD] standards body document; [VENDOR DOC] manufacturer or library documentation; [HYPOTHESIS] proposal by this researcher, not validated; [LORE] practitioner knowledge without formal validation.

Access notes (read before relying on these notes): primary PDFs were read in full for Bello 2005, Dixon 2006, de Cheveigné & Baskind 2003 (the YIN follow-up paper), Peeters et al. 2011 (Timbre Toolbox), Kahles et al. 2019, SMPTE RP 120-2005 and RaneNote 145. NOT accessible in this session: the YIN 2002 JASA text, the McLeod & Wyvill 2005 MPM paper, Peeters 2004 (CUIDADO report), Farina 2000, Novak 2015, Czerwinski 2001 (paywalled; abstracts only), the AES17 and IEC 60268-3 normative texts, Fenton's punch papers, and Bencina's real-time article. Facts from those come from abstracts, author pages or secondary documentation, and are labelled so.

---

## 1. Real-time input descriptors: definitions, real-time implementations, time constants, update rates, robustness

### Takeaway
Level and envelope descriptors (peak, mean-square/RMS, crest factor, band energies, L/R correlation) cost a few operations per sample with one-pole smoothers and can run on the audio thread. Spectral-shape descriptors (centroid, spread, flatness, crest, roll-off, flux) and onset detection need an STFT and belong on a background thread at about 100 frames/s. The reference definitions are in the Timbre Toolbox (Peeters et al. 2011, JASA), the maintained successor of Peeters 2004. Onset-detection studies (Bello et al. 2005; Dixon 2006) point to half-wave-rectified spectral flux as the best default for its cost, with complex-domain detection as a slightly costlier general option. Both studies stress that results depend strongly on the signal.

### Cited Findings

**Reference descriptor definitions (Timbre Toolbox, JASA 2011)**
- [PAPER: Peeters, Giordano, Susini, Misdariis, McAdams, "The Timbre Toolbox: Extracting audio descriptors from musical signals", J. Acoust. Soc. Am. 130(5):2902–2916, Nov 2011] STFT-based descriptors use a 23.2 ms Hamming window with a 5.8 ms hop. Harmonic (sinusoidal-model) descriptors use a 100 ms Blackman window, a 25 ms hop and H = 20 partials. The authors note that 20 partials cover 20–1000 Hz for a 50 Hz f0 and 1–20 kHz for a 1 kHz f0. Autocorrelation and zero-crossing rate use a 23.2 ms window with a 2.9 ms hop, a descriptor rate of 344.53 Hz. — [Peeters et al. 2011 (PDF)](https://www.mcgill.ca/mpcl/files/mpcl/peeters_2011_jasa.pdf)
- [PAPER: Peeters et al. 2011] Spectral descriptors use the normalized spectrum `p_k(t_m) = a_k(t_m) / Σ_k a_k(t_m)`, where a_k is the magnitude STFT, power STFT, harmonic partials or ERB output. Centroid `μ1 = Σ_k f_k p_k`. Spread `μ2 = (Σ_k (f_k − μ1)² p_k)^(1/2)`. Skewness and kurtosis are the 3rd and 4th standardized moments. — [Peeters et al. 2011](https://www.mcgill.ca/mpcl/files/mpcl/peeters_2011_jasa.pdf)
- [PAPER: Peeters et al. 2011] Spectral flatness `SFM = (Π_k a_k)^(1/K) / ((1/K) Σ_k a_k)`, the geometric mean over the arithmetic mean. It is close to 0 for tonal (peaky) spectra and close to 1 for noisy (flat) spectra. Johnston (1988) originally computed it per frequency band, and MPEG-7 Audio also uses it. The Toolbox uses a single full-range band. Spectral crest `SCM = max_k a_k / ((1/K) Σ_k a_k)`. — [Peeters et al. 2011](https://www.mcgill.ca/mpcl/files/mpcl/peeters_2011_jasa.pdf)
- [PAPER: Peeters et al. 2011] Spectral roll-off, proposed by Scheirer & Slaney (1997), is the frequency f_c below which 95% of the energy lies: `Σ_{f=0}^{f_c} a_f² = 0.95 Σ_{f=0}^{sr/2} a_f²`. For harmonic sounds it relates to the harmonic/noise cutoff frequency. — [Peeters et al. 2011](https://www.mcgill.ca/mpcl/files/mpcl/peeters_2011_jasa.pdf)
- [PAPER: Peeters et al. 2011] Spectral variation (also called spectral flux) is 1 minus the normalized correlation between successive spectra: `1 − Σ a_k(t_{m−1}) a_k(t_m) / sqrt(Σ a_k(t_{m−1})² · Σ a_k(t_m)²)` (Krimphoff et al. 1994). — [Peeters et al. 2011](https://www.mcgill.ca/mpcl/files/mpcl/peeters_2011_jasa.pdf)
- [PAPER: Peeters et al. 2011] Harmonic-structure descriptors relevant to verifying generated harmonics:
  - tristimulus T1 = a1/Σa_h, T2 = (a2+a3+a4)/Σa_h, T3 = Σ_{h≥5} a_h/Σa_h (Pollard & Jansson 1982)
  - odd-to-even harmonic energy ratio (OER)
  - harmonic energy E_H, noise energy E_N = E_T − E_H, and noisiness E_N/E_T

  — [Peeters et al. 2011](https://www.mcgill.ca/mpcl/files/mpcl/peeters_2011_jasa.pdf)
- [PAPER: Peeters et al. 2011] For time-varying descriptors the authors keep only the median and the interquartile range as summary statistics, because they are robust. — [Peeters et al. 2011](https://www.mcgill.ca/mpcl/files/mpcl/peeters_2011_jasa.pdf)
- [PAPER: Peeters et al. 2011] Attack estimation with fixed thresholds was found not to be robust on real sounds (for example start = first crossing of 10% of the envelope maximum). The Toolbox therefore uses Peeters' (2004) "weakest-effort" method:
  - thresholds h_i ∈ {0.1, 0.2, …, 1.0} × max envelope, with crossing times t_i
  - effort w_{i,i+1} = t_{i+1} − t_i
  - start threshold = the first h_i whose effort falls below α·mean effort; end threshold = the last such h_i
  - α = 3, set after experiments on 1500 sounds
  - log-attack-time LAT = log10(t_end − t_st)
  - effective duration uses a 40% envelope threshold

  — [Peeters et al. 2011](https://www.mcgill.ca/mpcl/files/mpcl/peeters_2011_jasa.pdf)
- [PAPER] Peeters (2004), "A large set of audio features for sound description (similarity and classification) in the CUIDADO project", IRCAM CUIDADO project report. It is the reference list for the IrcamDescriptor set, but its PDF could not be retrieved in this session. — [IRCAM forum reference](https://discussion.forum.ircam.fr/t/documentation-ircamdescriptor/1206)
- [ESTABLISHED/BOOK] Lerch, "An Introduction to Audio Content Analysis". First edition 2012 (subtitle "Applications in Signal Processing and Music Informatics"). Second edition, subtitle "Music Information Retrieval Tasks and Applications", Wiley-IEEE Press: Wiley lists November 2022, while Georgia Tech and the TAMU catalog list 2023. Lerch also maintains reference implementations libACA (C++), pyACA (Python) and ACA-Code (Matlab). — [Wiley](https://www.wiley-vch.de/en/areas-interest/engineering/electrical-electronics-engineering-10ee/communication-technology-10ee2/audio-speech-processing-broadcasting-10ee22/an-introduction-to-audio-content-analysis-978-1-119-89094-2); [Georgia Tech Music Informatics](https://musicinformatics.gatech.edu/publications/?tgid=58)

**Onset / transient detection**
- [PAPER: Bello, Daudet, Abdallah, Duxbury, Davies, Sandler, "A tutorial on onset detection in music signals", IEEE Trans. Speech Audio Process. 13(5):1035–1047, 2005, DOI 10.1109/TSA.2005.851998] Detection-function families:
  - temporal (energy and its first difference). The first difference of log energy approximates the ear's relative loudness perception; Klapuri applied it in multiple bands and significantly reduced spurious onsets caused by amplitude modulation.
  - high-frequency content (HFC, Masri), a weighted energy with weight W_k = |k|
  - spectral difference: Masri uses the L1 norm of magnitude differences; Duxbury uses the L2 norm of the half-wave-rectified difference, with H(x) = (x+|x|)/2. Rectification counts only energy increases, so onsets are emphasized over offsets.
  - phase deviation (second difference of the unwrapped phase)
  - complex domain
  - wavelet regularity
  - probabilistic (negative log-likelihood)

  — [Bello et al. 2005 (PDF)](https://www.cs.bu.edu/fac/snyder/cs583/Literature%20and%20Resources/bello_onset_tutorial.pdf); [bibliographic record](https://www.audiolabs-erlangen.de/resources/MIR/FMP/data/bibtex/FMP_bibtex_BelloDADDS05_OnsetTutorial_IEEE-TSA.txt)
- [PAPER: Bello et al. 2005] Filter-bank band-energy detectors in the literature:
  - Scheirer: a six-band bank of sixth-order elliptic filters
  - Klapuri: eight non-overlapping bands, detected separately and then combined
  - Duxbury: a constant-Q conjugate-quadrature filter bank with five sub-bands. This hybrid uses energy changes in the high bands and spectral changes in the low bands.

  — [Bello et al. 2005](https://www.cs.bu.edu/fac/snyder/cs583/Literature%20and%20Resources/bello_onset_tutorial.pdf)
- [PAPER: Bello et al. 2005] Robustness by method:
  - Temporal methods are simple and efficient but work only where amplitude rises are clear, and degrade with vibrato, tremolo and overlapping sounds.
  - HFC suits percussive onsets but is weak on low-pitched and non-percussive onsets, and can be masked by continuous HF content such as open cymbals.
  - Phase-based methods suit pitched sounds but do poorly on purely percussive material and complex mixtures.
  - Spectral difference sits in between.

  — [Bello et al. 2005](https://www.cs.bu.edu/fac/snyder/cs583/Literature%20and%20Resources/bello_onset_tutorial.pdf)
- [PAPER: Bello et al. 2005] Peak picking:
  - the detection function is normalized (subtract the mean, divide by the maximum absolute deviation) and low-pass filtered
  - a moving-median adaptive threshold is subtracted, with window ≈ 100 ms and λ = 1 (λ not critical; δ sensitive)
  - local maxima above zero count as onsets

  Evaluation: 1065 onsets, 44.1 kHz mono, 50 ms match window. Optimal (TP%, FP%):

  | Detection function | TP% | FP% |
  |---|---|---|
  | Negative log-likelihood | 90.6 | 4.7 |
  | HFC | 90 | 7 |
  | Spectral difference | 83.0 | 4.1 |
  | Phase deviation | 81.8 | 5.6 |
  | Wavelet regularity | 79.9 | 8.3 |

  HFC reaches 95% TP at 10% FP. — [Bello et al. 2005](https://www.cs.bu.edu/fac/snyder/cs583/Literature%20and%20Resources/bello_onset_tutorial.pdf)
- [PAPER: Bello et al. 2005] Guidelines:
  - for very percussive signals, time-domain methods are usually adequate
  - phase-based and spectral-difference methods do well on strongly pitched transients
  - complex-domain spectral difference is a good general choice at a slight increase in computational cost
  - the rule of thumb is to choose the least complex method that meets the application's needs
  - results depend strongly on the signal

  — [Bello et al. 2005](https://www.cs.bu.edu/fac/snyder/cs583/Literature%20and%20Resources/bello_onset_tutorial.pdf)
- [PAPER: Dixon, "Onset detection revisited", Proc. 9th Int. Conf. Digital Audio Effects (DAFx-06), Montreal, 18–20 Sept 2006] Setup and definitions:
  - STFT with a Hamming window, N = 2048 (46 ms at 44.1 kHz), hop h = 441 (10 ms, 78.5% overlap), so the detection function runs at 100 Hz
  - `SF(n) = Σ_k H(|X(n,k)| − |X(n−1,k)|)`. Empirical tests favoured the L1 norm over L2, and linear magnitude over Klapuri's logarithmic (relative) form.
  - weighted phase deviation WPD: the phase deviation of each bin weighted by its magnitude
  - normalized WPD
  - complex domain `CD(n) = Σ_k |X(n,k) − X_T(n,k)|`, with target `X_T(n,k) = |X(n−1,k)| e^{j(φ(n−1,k)+φ'(n−1,k))}` (constant amplitude and constant phase rate)
  - rectified complex domain RCD: only bins whose magnitude increases contribute

  — [Dixon 2006 (PDF)](https://webspace.eecs.qmul.ac.uk/simond/pub/2006/dafx.pdf)
- [PAPER: Dixon 2006] Peak picking: the detection function f is normalized to mean 0 and standard deviation 1. Frame n is an onset if all three hold:
  1. f(n) is the maximum over [n−w, n+w], with w = 3
  2. f(n) ≥ mean of f over [n−mw, n+w] + δ, with m = 3
  3. f(n) ≥ g(n−1), where `g(n) = max(f(n), α g(n−1) + (1−α) f(n))`. Using g gave only a marginal improvement once δ was well chosen.

  — [Dixon 2006](https://webspace.eecs.qmul.ac.uk/simond/pub/2006/dafx.pdf)
- [PAPER: Dixon 2006] Results on 13 Mozart piano sonatas (106,054 onsets, 50 ms tolerance):

  | Detection function | F-measure | Mean absolute onset error |
  |---|---|---|
  | SF | 0.964 | 8.8 ms |
  | CD | 0.966 | 12.8 ms |
  | RCD | 0.955 | 9.3 ms |
  | NWPD | 0.944 | 10.3 ms |
  | WPD | 0.912 | 9.6 ms |
  | PD | 0.677 | 19.5 ms |

  Conclusion: spectral flux, weighted phase deviation and complex domain all perform similarly well, and spectral flux is the simplest and fastest. — [Dixon 2006](https://webspace.eecs.qmul.ac.uk/simond/pub/2006/dafx.pdf)
- [BOOK/VENDOR DOC: Müller, Fundamentals of Music Processing, Springer 2015, §6.1.2, FMP notebooks] Spectral novelty with log compression `Y = log(1 + γ|X|)`, γ ≥ 1 (the example code uses γ = 100). Novelty = Σ_k of the half-wave-rectified difference of Y. Example STFT: N = 1024, H = 256 at 22,050 Hz, Hann window. Larger γ boosts low-intensity components but may also amplify noise. — [FMP C6S1 Spectral novelty](https://www.audiolabs-erlangen.de/resources/MIR/FMP/C6/C6S1_NoveltySpectral.html)
- Conflict to note: Dixon (2006) found linear magnitude better than Klapuri's relative log difference, while FMP recommends log(1+γ|X|) compression. These are different log formulations, and neither source compares them directly. — [Dixon 2006](https://webspace.eecs.qmul.ac.uk/simond/pub/2006/dafx.pdf); [FMP](https://www.audiolabs-erlangen.de/resources/MIR/FMP/C6/C6S1_NoveltySpectral.html)

**Time constants, update rates, stereo**
- [STANDARD: EBU Tech 3341] Loudness windows:
  - momentary loudness: sliding rectangular window of 0.4 s, ungated
  - short-term loudness: 3 s sliding window, ungated
  - EBU Mode forbids further attack/release slow-down after these windows
  - Tech 3341 notes a 1st-order IIR with a 0.4 s time constant as an alternative way to compute momentary loudness

  Read via search excerpts of the official PDF. — [EBU Tech 3341](https://tech.ebu.ch/docs/tech/tech3341.pdf)
- [Secondary] Real-time meters must update short-term loudness at ≥ 10 Hz and integrated loudness at ≥ 1 Hz. Not verified against the Tech 3341 text. — [Wikipedia: EBU R 128](https://en.wikipedia.org/wiki/EBU_R_128)
- [LORE] Phase-correlation meter scale and ballistics:
  - the scale runs −1 to +1
  - +1 means identical channels
  - −1 means identical but polarity-inverted channels, which cancel in mono
  - about 0 means a very wide image
  - integration time is typically about 600 ms, for steady meter movement

  — [Sound On Sound](https://www.soundonsound.com/sound-advice/q-what-are-my-phase-correlation-meters-telling-me)

### Inferences
- [ESTABLISHED] One-pole smoother: `y[n] = y[n−1] + (1−a)(u[n] − y[n−1])`, with `a = exp(−1/(τ·fs))`. Applied to u = x², it gives mean square (RMS = sqrt, evaluated only when read, once per block). Cost: 1 multiply for x², plus 1 multiply and 2 adds per detector per sample. Peak follower: `p[n] = max(|x[n]|, a_r·p[n−1])`.
- [HYPOTHESIS] Use two mean-square time constants: a fast one (about 5–10 ms) to detect transients, and a slow one (0.4 s) as a perceptual-loudness anchor. EBU Tech 3341 itself names a 0.4 s first-order IIR as an alternative momentary-loudness estimator.
- [HYPOTHESIS] Causal transient proxy for the audio thread, following the multi-band log-energy-derivative idea (Klapuri, via Bello 2005): `T_b = 10·log10(m_b,fast / m_b,slow)` per crossover band b. It costs nothing extra if the band mean-squares already exist. FFT-based flux cannot be causal at sample resolution.
- [ESTABLISHED] Stereo correlation `r = E[LR] / sqrt(E[L²]·E[R²] + ε)`, with each E[·] a one-pole average. Stereo width `w = E[S²] / (E[M²] + ε)`, with M = (L+R)/2 and S = (L−R)/2. Cost: about 3 products and 3 smoothers per sample.
- [HYPOTHESIS] Band energies: on the audio thread, reuse the Linkwitz–Riley crossovers already in the multiband path. This adds no latency and costs O(1) per band per sample. On the background thread, sum FFT bins into ERB, Bark or 1/3-octave bands, which gives many bands cheaply but adds block latency. Bello's survey shows both approaches in published detectors.
- [HYPOTHESIS] Compute SFM in the log domain, `exp(mean(log(P_k+ε))) / mean(P_k+ε)`, to avoid underflow. Also compute SFM per band (Johnston-style) so that tonal and noisy mixtures can be told apart.
- [HYPOTHESIS] Control decisions should use median/IQR statistics over sliding windows (as in the Timbre Toolbox) rather than mean/SD, so that individual transients do not swing them.

### Gaps
- Peeters 2004 not read directly; definitions above come from the 2011 Timbre Toolbox paper.
- Lerch's textbook content was not consulted; libACA (C++) should be checked for reference code.
- No source gave validated time constants for adaptive-processing control, as opposed to metering. The values above are hypotheses.
- Correlation-meter integration time comes from a practitioner source only. No standard defining it was retrieved.
- Roll-off thresholds differ between toolkits (95% in the Timbre Toolbox). Other libraries' defaults were not verified in this session.

---

## 2. Fundamental-frequency estimation and its confidence (YIN, MPM, reporting "no reliable f0"), cost and latency

### Takeaway
YIN computes a difference function, normalizes it to the cumulative-mean-normalized difference d′, takes the first dip below an absolute threshold (0.1 works well) and refines it by parabolic interpolation. It has a built-in confidence: the dip depth approximates the aperiodic-to-total power ratio, and the aperiodicity A_T is 0 for a periodic signal and 0.5 for white noise. MPM's NSDF peak value ("clarity", 0..1) plays the same role. Both assume a single periodic source, so on polyphonic or noisy input the dip or peak becomes shallow and the right output is "no reliable f0". pYIN adds a probabilistic voicing estimate with HMM smoothing. The minimum analysis span is about 2 periods of the lowest f0, and YIN's cost grows as 1/f0_min².

### Cited Findings
- [PAPER] YIN: de Cheveigné & Kawahara, "YIN, a fundamental frequency estimator for speech and music", J. Acoust. Soc. Am. 111(4):1917–1930, 2002, DOI 10.1121/1.1458024. The bibliographic record was confirmed via librosa's citation; the PDF mirror was blocked in this session. — [librosa source with citation](https://librosa.org/doc/0.10.2/_modules/librosa/core/pitch.html); [PDF mirror (blocked)](https://cagnazzo.wp.imt.fr/files/2013/05/2002_JASA_YIN.pdf)
- [PAPER: de Cheveigné & Baskind, "F0 estimation of one or several voices", Eurospeech 2003, DOI 10.21437/Eurospeech.2003-187] Same authorship group, restating YIN:
  - difference function `d_t(τ) = (1/W) Σ_{j=1}^{W} (x_j − x_{j−τ})²`, which expands to `r_t(0) + r_{t−τ}(0) − 2 r_t(τ)` (r is the running autocorrelation)
  - CMNDF `d′(τ) = 1` if τ = 0, otherwise `d(τ) / [(1/τ) Σ_{j=1}^{τ} d(j)]`. This equals 1 at zero lag, avoids "too high" errors, removes the need for an upper f0 limit, and normalizes for amplitude.
  - the threshold θ bounds the allowed ratio of aperiodic to total power. θ = 0.1 works well in most cases.
  - among the minima below θ, the one with the smallest τ is chosen, then refined by parabolic interpolation

  — [ISCA archive PDF](https://www.isca-archive.org/eurospeech_2003/cheveigne03_eurospeech.pdf)
- [PAPER: de Cheveigné & Baskind 2003] Aperiodicity: `A_T = ||a||² / (||a||² + ||b||²)`, with `a_t = (x_t − x_{t−T})/2` and `b_t = (x_t + x_{t−T})/2`. It is 0 for a periodic signal, 0.5 for white noise and 1 for an "antiperiodic" signal, and the authors propose it as an ingredient of voicing detection. Evaluation (1.9 h of speech, 48 speakers, 4 languages): YIN gross error 1.03% (0.37% too low / 0.66% too high), against ≥ 3.1% for the competing methods in their Table 1 ("a factor of three"). Limits:
  - estimation is unreliable above fs/4
  - computational cost is inversely proportional to the square of the lower f0 limit
  - time resolution cannot go below 2T
  - no tracking is involved
  - the two-voice extension (MMM) awaited formal evaluation

  — [ISCA archive PDF](https://www.isca-archive.org/eurospeech_2003/cheveigne03_eurospeech.pdf)
- [VENDOR DOC: librosa 0.10.2] `yin` defaults: frame_length = 2048, win_length = frame_length//2, hop_length = frame_length//4, trough_threshold = 0.1. `pyin` defaults:
  - n_thresholds = 100, beta_parameters = (2, 18)
  - boltzmann_parameter = 2
  - resolution = 0.1 (0.01 corresponds to cents, so the default is 10-cent bins)
  - max_transition_rate = 35.92 octaves/s
  - switch_prob = 0.01, no_trough_prob = 0.01

  voiced_flag comes from Viterbi decoding over voiced and unvoiced state halves; voiced_prob is the sum of voiced observation probabilities, clipped to [0, 1]. pYIN reference: Mauch & Dixon, "pYIN: A fundamental frequency estimator using probabilistic threshold distributions", ICASSP 2014. — [librosa pitch source](https://librosa.org/doc/0.10.2/_modules/librosa/core/pitch.html)
- [VENDOR DOC: TarsosDSP, citing McLeod & Wyvill, "A smarter way to find pitch", Proc. ICMC 2005] MPM uses a special normalized squared-difference function plus peak picking. The minimum detectable f0 is 2·fs / buffer length (2·44100/3072 ≈ 29 Hz in the example). The MPM article advises 75% overlap. The cutoff parameter plays the role of YIN's threshold, and "the Tartini paper uses 0.93". getProbability() returns a voicing-like probability. — [TarsosDSP McLeodPitchMethod doc](https://0110.be/attachment/doc/be/hogent/tarsos/sampled/pitch/McLeodPitchMethod.html)
- [VENDOR DOC] MPM peak picking in other libraries:
  - pitchy: clarity is in [0, 1], and the threshold is the MPM paper's constant k, which must lie in (0, 1)
  - microdsp: a "key maximum" is the highest local maximum in each positive region that follows a negative region (the τ = 0 lobe is skipped). The first key maximum ≥ k·(global maximum) is chosen, with default k = 0.9. Clarity = NSDF value at the chosen lag.

  — [pitchy typings](https://app.unpkg.com/pitchy@4.1.0/files/index.d.ts); [microdsp source](https://docs.rs/crate/microdsp/latest/source/src/mpm/result.rs)
- [PAPER] McLeod's PhD thesis "Fast, Accurate Pitch Detection" (Univ. of Otago) covers the SDF and the "SNAC" special normalization of the autocorrelation. Its text was not retrievable (TLS failure). — [Otago PDF](https://www.cs.otago.ac.nz/graphics/Geoff/tartini/papers/Philip_McLeod_PhD.pdf)

### Inferences
- [PAPER as recalled, unverified in this session] MPM NSDF: `n′(τ) = 2 r′(τ) / m′(τ)`, with `r′(τ) = Σ_{j} x_j x_{j+τ}` and `m′(τ) = Σ_{j} (x_j² + x_{j+τ}²)` over the overlapping part. It is bounded to [−1, 1]. Check this against the paper before implementing.
- [ESTABLISHED, consistent with YIN's "≥ 2T" statement and TarsosDSP's 2·fs/N rule] Both methods need a buffer of about 2 × T_max. For f0_min = 40 Hz, T_max = 25 ms, so the buffer is ≥ 50 ms, and a causal estimate refers roughly to the buffer centre: about 25 ms of effective delay plus the hop.
- [Inference, arithmetic] YIN direct-form cost per frame ≈ W·τ_max multiply-accumulates.
  - At 48 kHz, W = τ_max = 1200 (25 ms, 40 Hz): 1.44 M MAC/frame, or 144 M MAC/s at 100 frames/s.
  - After 4:1 decimation to 12 kHz, W = τ_max = 300: 90 k MAC/frame, or 9 M MAC/s.
  - With 4:1 decimation, YIN's fs/4 reliability limit is 3 kHz, which covers almost all musical f0.
  - FFT-based autocorrelation reduces the cost to O(N log N) per frame.
- [HYPOTHESIS] Confidence fusion (details in §6.3):
  - c_yin = clamp((θ_hi − d′_min)/(θ_hi − θ_lo), 0, 1), with θ_lo = 0.1 and θ_hi ≈ 0.35
  - an RMS level gate
  - a stability gate: f0 within ±50 cents for ≥ 3 consecutive hops
  - noise and polyphony told apart with SFM: high SFM with a shallow dip means noise; low SFM with a shallow dip means polyphonic or inharmonic
- [HYPOTHESIS] For offline test-suite ground truth, run pYIN (librosa) on the same material and compare voicing decisions with the real-time estimator (agreement rate, f0 error in cents).

### Gaps
- The YIN JASA 2002 text was not retrieved: neither its six-step error table nor the exact text of steps 5–6 (parabolic interpolation, best local estimate). The figures above come from the 2003 Eurospeech restatement.
- The MPM paper was not retrieved. The paper's recommended k is unverified: library defaults are 0.9 (microdsp), and TarsosDSP reports 0.93 for Tartini.
- No published calibration of YIN or MPM confidence against ground truth on polyphonic music was found in this session.

---

## 3. Distortion measurement: THD, THD+N, individual harmonics, IMD (SMPTE/DIN/CCIF), multitone, swept-sine, aliasing, tone bursts

### Takeaway
- THD is the RMS of the harmonics relative to the fundamental (or to the total RMS: always state which).
- THD+N is everything except the fundamental within a stated bandwidth (20/22 kHz flat preferred). AES17 specifies a 997 Hz test tone and a notch Q between 1 and 5 (per secondary sources).
- IMD tests are SMPTE RP 120 (60 Hz + 7 kHz, HF 12 dB below LF, % modulation of the HF tone), DIN (250 Hz + 8 kHz) and CCIF/ITU-R twin-tone (equal tones; 2nd- and 3rd-order difference products, with DFD 6.02 dB below CCIF).
- In the digital domain, FFT analysis with coherent sampling (an integer, prime number of cycles per FFT frame) puts every harmonic, every aliased harmonic and every IM product on exact, distinct bins. This gives leakage-free, reproducible results.
- The synchronized exponential swept-sine (Farina 2000; Novak 2015) gives frequency-dependent harmonic responses in one measurement for time-invariant, weakly nonlinear systems.
- Aliasing is measured with steady tones by separating non-harmonic from harmonic components (Kahles 2019, using a perceptual NMR with a −10 dB audibility threshold).

### Cited Findings

**THD / THD+N definitions and pitfalls**
- [VENDOR DOC: RaneNote 145 "Audio Specifications", Rane Corp.]
  - THD = RMS sum of the harmonics divided by the fundamental, usually in percent. A THD figure must state the test frequency, level, gain and number of harmonics measured.
  - THD+N = RMS sum of all components except the fundamental over a prescribed bandwidth. Analyzers remove the fundamental with a deep, narrow notch, then apply a bandwidth filter, typically 22, 30 or 80 kHz.
  - The preferred bandwidth is 20 kHz (or 22 kHz), flat (unweighted). THD+N is always larger than THD.
  - Bandwidth caveat: do not test THD above about 6 kHz when measuring 5 harmonics in a 30 kHz bandwidth, or above 10 kHz for 3 harmonics. Rane presents this as one side of a debate and suggests publishing THD+N measured flat to 22 kHz while using 80 kHz during development.

  — [RaneNote (hosted by Univ. of Surrey)](https://personalpages.surrey.ac.uk/p.jackson/ee2.lab/S5_adm/AudioSpecifications.pdf)
- [STANDARD via VENDOR DOC: MathWorks] AES17-1998 (r2004) recommends a 997 Hz test sine and a notch filter with Q between 1 and 5 (the example uses Q = 5). THD+N is the RMS level of all harmonics and noise over a specified bandwidth, referenced to the signal level. — [MathWorks THD+N example](https://www.mathworks.com/help/audio/ug/thd-n-measurement-with-tone-tracking.html)
- [STANDARD via secondary copy, unverified] AES17-1998 standard low-pass filter for a 20 kHz upper band edge: passband deviation 0.1 dB over 10 Hz–20 kHz, stop-band attenuation > 60 dB above 24 kHz. — [Scribd copy of AES17-1998 (r2009)](https://es.scribd.com/document/256170486/AES-17-1998-r2009-pdf) (official preview page returned HTTP 403: [AES](https://aes.org/publications/standards/preview.cfm?ID=21))
- [VENDOR DOC] Audio Precision realizes the full AES17 filter by combining a 20 kHz stage with a brick-wall stage. TI uses a 20 kHz AES17 low-pass at 48 kS/s and a 40 kHz one at 96 kS/s. — [Audio Precision](https://www.ap.com/news/selecting-appropriate-aes-17-pre-analyzer-filters-for-the-2700-series-analyzers); [TI TIDUEV2](https://www.ti.com/document-viewer/lit/html/TIDUEV2/GUID-90E40FB2-B032-41A5-BC24-270C9C21F66D)
- [LORE: user forum] An "AES17-2015 notch" option treats the power within one octave around the fundamental as fundamental power, which can lower THD+N slightly. — [Virtins forum](https://virtins.com/forum/viewtopic.php?p=3497)
- [ESTABLISHED] THD_F (relative to the fundamental) versus THD_R (relative to total RMS): THD_R ≤ 100% while THD_F is unbounded. IEC 61000-4-7, a power-systems standard, uses the fundamental as reference. — [Wikipedia: THD](https://en.wikipedia.org/wiki/Total_harmonic_distortion); [TI blog](https://e2e.ti.com/blogs_/archives/b/smartgrid/posts/quantifying-harmonic-distortion-options-for-calculating-thd)

**FFT practice: coherent sampling, windows**
- [VENDOR DOC: Analog Devices] Coherent sampling fits an integer number of input cycles into the record. The cycles/record ratio should be irreducible, and the cycle count odd or prime. Worked example: 8192-point record at 82 MSPS with prime 2503 cycles. Changing to the even count 2520 violates coherence and causes leakage. If coherence is impossible, use a window. — [ADI: Coherent vs window sampling](https://www.analog.com/en/resources/technical-articles/coherent-sampling-vs-window-sampling.html)
- [VENDOR DOC] Renesas AN9675: M (cycles) should be odd, and a prime M removes all common factors with N. TI: a prime bin number keeps harmonics from landing on top of each other. — [Renesas AN9675](https://www.renesas.com/eu/en/www/doc/application-note/an9675.pdf); [TI SLVAG04](https://www.ti.com/document-viewer/lit/html/SLVAG04/GUID-E24816EC-AFEC-4E23-86A0-C3734A88FB62)
- [PAPER] Window choice reference: F. J. Harris, "On the use of windows for harmonic analysis with the discrete Fourier transform", Proc. IEEE 66(1):51–83, Jan 1978. Nuttall later showed that some sidelobe levels reported by Harris are incorrect. A 4-term Blackman–Harris window has a 92 dB peak sidelobe (CMSIS-DSP documentation, secondary). — [Harris 1978 copy](https://amst.ece.iastate.edu/paper/comparative_study/window_1.pdf); [Nuttall correction (NASA ADS)](https://ui.adsabs.harvard.edu/abs/1980STIN...8028592N/abstract); [CMSIS-DSP BH 92 dB](https://arm-software.github.io/CMSIS-DSP/main/group__WindowBLACKMAN__HARRIS__92DB.html)

**Intermodulation**
- [STANDARD: SMPTE RP 120-2005, "Measurement of Intermodulation Distortion in Analog Audio Systems", revision of RP 120-1994, reaffirmed 2010, now "Stable"]
  - Test signal: a linear combination of a nominal 60 Hz low tone and a 7000 Hz high tone, with the HF amplitude 12 dB ± 1 dB below the LF.
  - Each frequency within ± 3% of nominal; neither source tone with more than 0.5% harmonic distortion.
  - The peak amplitude of the complex wave at the input or output must be stated with the results.
  - The analyzer reads percentage modulation of the HF component after removing the LF component, and its meter should respond to modulating frequencies of about 10–400 Hz.
  - Annex A: 7000 Hz replaced the original 2000 Hz.
  - IEC 60268-3 (2000-08) is listed in the bibliography.

  — [SMPTE RP 120-2005 (PDF)](https://pub.smpte.org/doc/rp120/20050406-pub/rp0120-2005_stable2015.pdf)
- [VENDOR DOC: Audio Precision, "More about IMD"] Implementations:
  - SMPTE: f1 removed, the residual band-pass filtered and AM-demodulated, then expressed as RMS relative to f2. This includes in-band noise and is insensitive to FM distortion. A PDF copy of this AP note cites RP120-1983 for the APx implementation, an older revision than the 2005 text above ([copy](https://convexoptimization.com/TOOLS/MoreAboutIMD.pdf)).
  - MOD IMD: the same stimulus, with the 2nd- and 3rd-order products measured selectively and combined arithmetically. It matches SMPTE when only AM distortion is present and noise is low.
  - CCIF (IMD ITU-R): defined in CCIF/UIR document no. 11 (March 1937). Two equal-level HF tones, default spacing 80 Hz. The 2nd- and 3rd-order products (also 4th and 5th in APx) are summed arithmetically and divided by a reference of 2 × the voltage of f2.
  - DFD (IEC 60118 and IEC 60268): the same stimulus and products, with results 6.02 dB lower than CCIF. The two differ only in amplitude calibration.

  — [Audio Precision](https://www.audioprecision.com/news/more-about-imd)
- [VENDOR DOC: RaneNote 145]
  - SMPTE: 60 Hz + 7 kHz at 4:1 (12 dB); sidebands at multiples of the LF tone are RMS-summed as a percentage of the HF tone; noise has little effect. DIN favours 250 Hz and 8 kHz.
  - CCIF/ITU-R: two equal-amplitude, closely spaced HF tones, commonly 1 kHz apart. Products are at f2 − f1, 2f1 − f2 and 2f2 − f1, and usually only the first two or three are measured; for the common 19 kHz/20 kHz pair, only the 1 kHz product is measured. The ratio is 1:1.

  — [RaneNote](https://personalpages.surrey.ac.uk/p.jackson/ee2.lab/S5_adm/AudioSpecifications.pdf)
- [Secondary, unverified by fetch] An NI table lists DIN as 250 Hz/8 kHz at 4:1 and ITU-R (CCIF) as 19/20 kHz at 1:1. — [NI IMD standards page (search excerpt only)](https://www.ni.com/docs/en-US/bundle/labview-sound-and-vibration-toolkit/page/intermodulation-distortion-standards.html)

**Multitone**
- [PAPER: Czerwinski, Voishvillo, Alexandrov, Terekhov (Cerwin-Vega), "Multitone testing of sound system components — some results and conclusions"] Part 1, History and Theory: JAES 49(11):1011–1048, Nov 2001 (correction in vol. 50, no. 1/2, 2002). Part 2, Modeling and Application: JAES 49(12):1181–1192, Dec 2001. From the abstracts: Part 1 reviews more than 100 years of literature and argues that a carefully constructed multitone both simulates music and allows a mathematical theory predicting the IM products; Part 2 models how sound-system components respond nonlinearly to multitone signals. — [AES e-lib Part 1](https://aes2.org/publications/elibrary-page/?id=10174); [AES e-lib Part 2](https://www.aes.org/e-lib/browse.cfm?elib=10168); [JAES Nov 2001 TOC](https://aes.org/journal/toc/AES-Nov2001TOC.html)

**Swept-sine nonlinear identification**
- [PAPER: A. Farina, "Simultaneous measurement of impulse response and distortion with a swept-sine technique", AES 108th Convention, Feb 2000, preprint 5093] An exponentially swept sine lets deconvolution separate the linear impulse response from separate impulse responses for each harmonic order. It applies to weakly nonlinear, approximately time-invariant systems. — [AES e-lib 10211](https://www.aes.org/e-lib/browse.cfm?elib=10211)
- [ACADEMIC NOTES: Stanford CCRMA REALSIMPLE] Exponential sweep with K = ω1·T/ln(ω2/ω1) and L = T/ln(ω2/ω1). The order-N harmonic response appears offset by `Δt_N = T·ln(N)/ln(ω2/ω1) = L·ln N`, a constant delay. Note: the fetched rendering showed s(n) = sin[K(e^{−n/(L fs)} − 1)]; the minus sign contradicts the page's own statement that the frequency increases and is probably an extraction artefact. The standard form is sin[K(e^{t/L} − 1)]. — [CCRMA Sine Sweep Measurement Theory](https://ccrma.stanford.edu/realsimple/imp_meas/Sine_Sweep_Measurement_Theory.html)
- [PAPER: A. Novak, P. Lotton, L. Simon, "Synchronized swept-sine: theory, application, and implementation", JAES 63(10):786–798, Oct 2015, DOI 10.17743/jaes.2015.0071] A synchronization procedure is needed to analyze higher harmonics correctly. The authors derive an analytic expression of the sweep spectrum, use it for deconvolution, give an improved generation formula, and provide Matlab code. — [AES e-lib 18042](https://www.aes.org/e-lib/browse.cfm?elib=18042)
- [AUTHOR PAGE: A. Novak] Synchronized sweep:
  - signal `x(t) = sin[2π f1 L exp(t/L)]`, with `L = T/ln(f2/f1)`
  - analytic spectrum `X(f) = ½·sqrt(L/f)·exp{ j2πfL[1 − ln(f/f1)] − jπ/4 }`
  - `h(t) = IFT{Y(f)/X(f)} = Σ_m h_m(t + Δt_m)`, with `Δt_n = L·ln(n)`
  - higher-harmonic frequency responses H_m(f) relate to the diagonal Volterra kernels (generalized Hammerstein) G_n(f) through `H_m(f) = Σ_n A_{n,m} G_n(f)`, where A_{n,m} ≠ 0 only if n ≥ m and n + m is even
  - non-integer delays are corrected in the frequency domain with exp(−jωΔt_rem)
  - example: f1 = 1 kHz, f2 = 20 kHz, T = 10 s, fs = 192 kHz

  — [ant-novak.com: Synchronized Swept-Sine](https://ant-novak.com/pages/sss/)
- [PAPER] Synchronized swept-sine applied to audio effects (overdrive pedals) for analysis, synthesis and classification: EURASIP J. Adv. Signal Process. 2010, article 793816. — [Springer](https://link.springer.com/article/10.1155/2010/793816)

**Aliasing measurement**
- [PAPER: J. Kahles, F. Esqueda, V. Välimäki, "Oversampling for nonlinear waveshaping: choosing the right filters", JAES 67(6):440–449, June 2019, DOI 10.17743/jaes.2019.0012] Method:
  - test signals: synthesized sinusoids covering the piano range 27.5–4186 Hz at fs = 44.1 kHz, 8× oversampling, through a hard clipper with threshold 0.1 (chosen to maximize aliasing)
  - SNR does not generally correlate with perceived aliasing, so the noise-to-mask ratio (NMR) is used instead: the energy ratio between the aliased components and a simplified masking threshold of the alias-free distorted signal
  - isolation: a 1 s fragment is windowed with a 120 dB Chebyshev window; magnitudes and phases at integer multiples of f0 are used to additively resynthesize a harmonic-only signal, scaled to match the first harmonic; this is subtracted from the distorted signal, and the residual energy is computed via Parseval
  - NMR was designed so that positive values flag audible disturbances; later listening tests put the audible/inaudible boundary at −10 dB; A-weighting before NMR gives ANMR
  - filters compared: passband within ±1 dB, ≥ 40 dB stopband from 28.1 kHz (the frequency that aliases to 16 kHz)
  - results: with zero-order-hold upsampling, aliasing becomes audible for fundamentals above 554 Hz; linear interpolation plus a high shelf works well for upsampling; for decimation, CIC was the only tested filter with perceptually sufficient suppression across the whole range

  — [Kahles et al. 2019 (open access PDF)](https://acris.aalto.fi/ws/portalfiles/portal/34665796/ELEC_Kahles2019_Oversampling_JAES.pdf)
- [PAPER: Carson, Wright, Bilbao, "Anti-aliasing of neural distortion effects via model fine tuning", DAFx25 / arXiv:2505.11375] Aliasing is isolated by removing non-harmonic components from the output spectra of sinusoidal inputs. The method was compared with 2× oversampling. — [arXiv](https://arxiv.org/abs/2505.11375)

**Dynamic behaviour / tone bursts**
- [STANDARD via press] CEA-2010 (subwoofer maximum output) uses 6.5-cycle tone bursts at 20, 25, 31.5, 40, 50 and 63 Hz. The drive is raised until a harmonic crosses its threshold, and the last passing level is reported. Secondary sources disagree on the thresholds: H2 at −10 dB re fundamental, H3 at −15 dB or −20 dB. The figure with the real thresholds is only in the paid standard. — [Sound & Vision primer](https://www.soundandvision.com/content/primer-cea-2010); [Sound & Vision article](https://www.soundandvision.com/content/cea-2010-good-baseline-bass); [ANSI/CEA-2010-A preview](https://webstore.ansi.org/preview-pages/CEA/preview_ANSI+CEA+2010-A+Final+2012.pdf)

### Inferences
- [ESTABLISHED, Parseval] One-sided amplitude of a coherent component with a rectangular window: `A_b = 2|X[b]|/N` (0 < b < N/2), power `P_b = A_b²/2`. With a window w: `P_component ≈ 2 Σ_{b∈lobe} |X_w[b]|² / (N·Σ_n w[n]²)`. A K-term cosine window (for example 4-term Blackman–Harris) has main-lobe zeros at ±K bins, so exclude ±K bins (plus a margin) around each tone in non-coherent THD+N.
- [Inference, number theory] Let N be a power of two and M (cycles of f0) prime, so gcd(M, N) = 1. In-band harmonic k sits at bin kM. Aliased harmonic k (kM > N/2) sits at bin `fold(kM mod N)`, where fold(b) = b if b ≤ N/2, else N − b. An alias can coincide with an in-band harmonic bin jM only if k ≡ ±j (mod N), which is impossible for practical orders (k ≪ N). So **harmonics and aliases are exactly separable by bin index** in a coherent digital measurement, with no masking model or resynthesis needed.
- [Inference] A digital plugin needs none of the analog-era hardware compromises (notch Q, AM demodulator bandwidth). The FFT form of each test can be defined exactly, and the analog definitions are kept only for comparability. The FFT form of SMPTE excludes noise and includes FM sidebands, unlike AP's demodulation method; report this difference.
- [Inference] At fs = 48 kHz, the CCIF 19/20 kHz twin tone also tests aliasing. 2f1 = 38 kHz aliases to 10 kHz, 2f2 = 40 kHz to 8 kHz, 3f1 = 57 kHz to 9 kHz and 3f2 = 60 kHz to 12 kHz. These are far from d2 = 1 kHz and from d3 = 18 and 21 kHz, so a single FFT separates IM products from alias products.
- [Inference] Swept-sine requires time invariance and a generalized-Hammerstein structure. Adaptive (ZHIA-driven) behaviour and level-dependent memory break these assumptions, so freeze adaptivity during ESS. Aliasing appears as non-harmonic energy that ESS does not separate cleanly, so measure aliasing with steady coherent tones, as Kahles and Carson et al. do.

### Gaps
- IEC 60268-3 (THD and IMD definitions, including DFD product sets) and the AES17 normative texts were not accessible. How AES17 normalizes THD+N (residual relative to total signal or to the fundamental) is unverified, so report both.
- RP 120 does not specify how many sidebands an FFT analogue must sum. It specifies only the analyzer's 10–400 Hz modulation range.
- The DIN amplitude ratio (4:1) is confirmed only by a secondary search excerpt.
- The exact product set and normalization of CCIF/DFD are known only from AP's description. Whether the 3rd-order term includes both 2f1 − f2 and 2f2 − f1 should be verified against IEC 60268-3.
- The full Czerwinski text (multitone signal design rules) was paywalled.
- The NMR masking-threshold model used by Kahles (from Brandenburg & Sporer) was not retrieved.
- Novak's rounding rule, which makes f1·L an integer so that harmonics stay phase-synchronous, is recalled from the 2015 paper and was not verified in this session. Check it against the paper's Matlab code.
- No standard for measuring aliasing exists; none was found.

---

## 4. Transient-preservation metrics

### Takeaway
No standardized "transient fidelity" metric was found. The closest validated perceptual measure is the "punch" model of Fenton, Lee and Wakefield (weighted transient loudness; Pearson r = 0.849 with listener punch ratings in the 2019 JAES version). Practical metrics for a distortion plugin are built from established parts: attack segmentation (weakest-effort or thresholds), peak and crest-factor deltas, onset-window energy ratios and envelope correlation. These compositions are hypotheses and need listening validation.

### Cited Findings
- [PAPER, abstract-level: Fenton, Lee, Wakefield, 139th AES Convention, 2015] An objective punch model that separates the signal into transient, steady-state and residual parts and analyzes the transient part. Parameters are onset time and frequency components across octave bands; the score is a weighted sum with coefficients from a large listening test. — [Huddersfield eprints 26288](https://eprints.hud.ac.uk/26288)
- [PAPER, abstract-level: Fenton et al., 138th AES Convention, 2015] A hybrid multi-resolution analysis: a QMF bank, then an STFT in each band. — [Huddersfield eprints 24358](https://eprints.hud.ac.uk/24358/1/AES%20138_Fenton_complete.pdf)
- [PAPER, abstract-level: Fenton et al., 141st AES Convention, 2016] The model correlates highly with subjective scores and was compared with crest factor, inter-band ratio (IBR), peak-to-loudness ratio (PLR) and loudness dynamic range (LDR). — [Huddersfield pure](https://pure.hud.ac.uk/en/publications/evaluation-of-a-perceptually-based-model-of-punch-with-music-mate/)
- [PAPER: Fenton, Lee, Wakefield, "A perceptual model of punch based on weighted transient loudness", JAES 67(6), 2019] The best output, PM95, gave Pearson r = 0.849 and Spearman ρ = 0.833 against subjective punch, from search abstracts. A VST/AU "Perceptual Punch Tool" is listed on Zenodo (2021); this was not verified. — [Huddersfield pure](https://pure.hud.ac.uk/en/publications/a-perceptual-model-of-punch-based-on-weighted-transient-loudness/)
- [PAPER: Peeters et al. 2011] Attack segmentation by the weakest-effort method (α = 3, thresholds 0.1–1.0), log-attack-time, attack slope (Gaussian-weighted local slopes centred on the 50% threshold) and temporal centroid. Fixed-threshold attack detection was found not robust. — [Peeters et al. 2011](https://www.mcgill.ca/mpcl/files/mpcl/peeters_2011_jasa.pdf)
- [PAPER: Dixon 2006; Bello 2005] Onset-matching tolerance of 50 ms in both evaluations. Best mean absolute timing error is 8.8 ms (spectral flux, piano). These bound how precisely a detector can align input and output transients. — [Dixon 2006](https://webspace.eecs.qmul.ac.uk/simond/pub/2006/dafx.pdf); [Bello 2005](https://www.cs.bu.edu/fac/snyder/cs583/Literature%20and%20Resources/bello_onset_tutorial.pdf)

### Inferences
- [HYPOTHESIS] Because the plugin knows its own latency, input and output can be aligned to the sample. Transient metrics should then be computed per onset on the aligned pair, which avoids relying on onset detectors' ±9 ms timing errors. Detect onsets on the input only and use the same windows on the output.
- [HYPOTHESIS] Level-match the output to the input (RMS or loudness over the file) before any transient metric. Otherwise loudness changes masquerade as transient changes.
- [HYPOTHESIS] A metric set (defined precisely in §6.5): ΔPeak, ΔCrest, ΔTER (attack/sustain energy ratio), Δt_attack, per-band envelope correlation ρ_env, and optionally ΔPunch once the Fenton model is implemented. Summarize each by median and IQR across onsets.

### Gaps
- The internals of the Fenton model (bands, windows, loudness model, weights) were not retrieved: the Huddersfield PDFs were behind a bot wall.
- No published validation was found for envelope correlation or attack-energy ratios as perceptual transient-fidelity measures.

---

## 5. Real-time safety of analysis (audio thread → analysis thread)

### Takeaway
The audio thread must only do bounded, non-blocking work: it computes O(1)-per-sample descriptors and pushes samples or descriptor packets into a pre-allocated single-producer/single-consumer lock-free FIFO, dropping data rather than blocking when the FIFO is full. FFT-based analysis, f0 estimation and verification run on a lower-priority background thread at 50–100 frames/s. Results return through atomics or a second SPSC FIFO, and the audio thread smooths them before use.

### Cited Findings
- [VENDOR DOC: JUCE AbstractFifo]
  - It manages read and write positions for a lock-free FIFO that the user backs with their own buffer, for one reader and one writer.
  - prepareToWrite/prepareToRead return up to two index ranges (wrap-around); finishedWrite/finishedRead commit them. Scoped read()/write() helpers commit automatically.
  - Capacity is buffer size − 1. setTotalSize() is not thread-safe.
  - If a request exceeds the free space or the ready data, the returned blocks are smaller than requested.

  — [JUCE AbstractFifo](https://docs.juce.com/master/classAbstractFifo.html)
- [Reference not retrievable in this session] Ross Bencina, "Real-time audio programming 101: time waits for nothing" (rossbencina.com, 2011): the widely cited rules against locks, memory allocation, blocking system calls and file I/O, and unbounded-time algorithms on the audio callback. The site refused connections, so it is cited by reference only. — [rossbencina.com](http://www.rossbencina.com/code/real-time-audio-programming-101-time-waits-for-nothing)
- [PAPER: de Cheveigné & Baskind 2003] YIN is unreliable above fs/4, so f0 analysis can run on a decimated signal: 4:1 from 48 kHz still covers f0 up to 3 kHz. — [ISCA](https://www.isca-archive.org/eurospeech_2003/cheveigne03_eurospeech.pdf)
- [PAPER: Dixon 2006] A 100 Hz detection-function frame rate is sufficient for onset detection at ≈ 9 ms timing precision. — [Dixon 2006](https://webspace.eecs.qmul.ac.uk/simond/pub/2006/dafx.pdf)

### Inferences
- [HYPOTHESIS/LORE] Do not signal the analysis thread from the audio thread with condition variables or mutex-protected semaphores, which can make system calls. Let the analysis thread wake on a timer (e.g. every 5–10 ms) and drain the FIFO.
- [HYPOTHESIS] FIFO sizing: about 2^15 samples per channel (≈ 0.68 s at 48 kHz) absorbs scheduling stalls. On overflow, drop the newest block, increment a counter and flag a discontinuity, so the analysis resets its overlap buffers instead of analysing spliced audio.
- [HYPOTHESIS] Use a single-value atomic for scalars read by the audio thread. For multi-field results use a triple buffer or an SPSC FIFO of POD structs stamped with the sample position. Never hand the audio thread a pointer it might have to free.
- [HYPOTHESIS, critical for reproducibility] Background-thread timing is nondeterministic. If background analysis results steer audio (ZHIA adaptation), realtime renders are not bit-reproducible. Rules:
  1. The audio-affecting control path should use only audio-thread descriptors, which are deterministic.
  2. Or, in offline/non-realtime rendering, run the background analysis synchronously at block-aligned frame boundaries. JUCE exposes a non-realtime flag (isNonRealtime); unverified in this session.
  3. Pure display and verification metrics may stay asynchronous.

  This directly serves the project rule that every measurement must be reproducible.
- [HYPOTHESIS] Allocate all analysis buffers (FFT plans, windows, rings) in prepareToPlay or on the analysis thread at start-up, never in processBlock. Measure the analysis cost (the project's "every optimization must be measured" rule) with a CPU-time histogram on the analysis thread and an audio-thread processBlock timing guard.

### Gaps
- Bencina's article could not be fetched.
- No measured overhead figures for SPSC FIFOs in plugin contexts were collected.
- JUCE's non-realtime flag semantics were not verified in this session.

---

## 6. Implications for ZYGOTE DISTORT

### Takeaway
Split analysis into a deterministic audio-thread layer (envelopes, crest factor, band energies, correlation, causal transient proxy) that may drive ZHIA control, and an asynchronous background layer (STFT descriptors, onsets and transient density, f0 with confidence, output harmonic profile, verification), which is informational unless rendered synchronously offline. Verify harmonic output with a coherent-sampling FFT test suite (Python reference, C++ mirror) in which harmonics, aliases and IM products sit on exact, distinct bins. Pass/fail is set against a high-oversampled golden model and against structural physics checks rather than invented absolute targets. Tie perceptual aliasing acceptance to Kahles' ANMR ≤ −10 dB.

### Cited Findings
Anchors used below:
- Timbre Toolbox definitions and frame settings — [Peeters et al. 2011](https://www.mcgill.ca/mpcl/files/mpcl/peeters_2011_jasa.pdf)
- Onset detection functions, peak picking and evaluation — [Bello et al. 2005](https://www.cs.bu.edu/fac/snyder/cs583/Literature%20and%20Resources/bello_onset_tutorial.pdf); [Dixon 2006](https://webspace.eecs.qmul.ac.uk/simond/pub/2006/dafx.pdf)
- YIN definitions and confidence — [de Cheveigné & Baskind 2003](https://www.isca-archive.org/eurospeech_2003/cheveigne03_eurospeech.pdf)
- pYIN defaults — [librosa](https://librosa.org/doc/0.10.2/_modules/librosa/core/pitch.html)
- THD/THD+N practice and IMD signals — [RaneNote](https://personalpages.surrey.ac.uk/p.jackson/ee2.lab/S5_adm/AudioSpecifications.pdf); [SMPTE RP 120](https://pub.smpte.org/doc/rp120/20050406-pub/rp0120-2005_stable2015.pdf); [Audio Precision IMD](https://www.audioprecision.com/news/more-about-imd)
- AES17 997 Hz and notch Q via secondary sources — [MathWorks](https://www.mathworks.com/help/audio/ug/thd-n-measurement-with-tone-tracking.html)
- Coherent sampling — [ADI](https://www.analog.com/en/resources/technical-articles/coherent-sampling-vs-window-sampling.html)
- Synchronized ESS — [Novak](https://ant-novak.com/pages/sss/)
- Aliasing method and threshold — [Kahles et al. 2019](https://acris.aalto.fi/ws/portalfiles/portal/34665796/ELEC_Kahles2019_Oversampling_JAES.pdf)
- Multitone rationale — [Czerwinski et al. 2001](https://aes2.org/publications/elibrary-page/?id=10174)
- Punch — [Fenton et al. 2019](https://pure.hud.ac.uk/en/publications/a-perceptual-model-of-punch-based-on-weighted-transient-loudness/)
- Lock-free FIFO — [JUCE](https://docs.juce.com/master/classAbstractFifo.html)

### Inferences

#### 6.1 Audio-thread descriptor set (deterministic; may drive ZHIA)
All smoothers: `y += (1−a)(u − y)`, `a = exp(−1/(τ·fs))`. Values are read once per block. Costs are per channel, per sample. Constants are [HYPOTHESIS] unless noted.

| Descriptor | Formula | Time constants | Cost |
|---|---|---|---|
| Peak envelope | `p = max(|x|, a_r·p)` | attack instantaneous; release τ_r = 50 ms (control) / 300 ms (display) | 1 abs, 1 mul, 1 compare |
| Mean square (fast/slow) | `m_f`, `m_s` on u = x² | τ_f = 5 ms; τ_s = 400 ms (EBU Tech 3341 0.4 s IIR alternative) | 1 mul + 2×(1 mul, 2 add) |
| Crest factor | `CF_dB = 20·log10((p+ε)/(sqrt(m_s)+ε))` | inherits | per block: 1 sqrt, 1 log |
| Band mean squares | m_b on LR-crossover band outputs (bands shared with the multiband engine) | τ = 5 ms and 400 ms | 2 smoothers/band (crossovers reused) |
| Causal transient proxy | `T_b = 10·log10((m_b,f+ε)/(m_b,s'+ε))`, with τ_s' ≈ 80 ms; an onset flag when T_b > θ_T with hysteresis | 5 ms / 80 ms | per block: 1 log/band |
| L/R correlation | `r = E[LR]/sqrt(E[L²]E[R²]+ε)` | τ = 300 ms (control), 600 ms (display; SOS practice) | 3 mul + 3 smoothers |
| M/S width | `w = E[S²]/(E[M²]+ε)` | 400 ms | ~6 flops |
| Clip/over counter | count of |y| > 1.0 after output stage | per block | 1 compare |

Notes:
- [ESTABLISHED] Cost per channel is under about 40 flops/sample plus the crossovers already present.
- [HYPOTHESIS] Use log-domain hysteresis (e.g. ±1 dB) on every value that switches behaviour, and per-sample parameter smoothing for any ZHIA parameter derived from these values.

#### 6.2 Background-thread descriptor set (asynchronous; informational unless rendered synchronously offline)
| Descriptor | Definition / settings | Rate | Cost estimate (inference) |
|---|---|---|---|
| STFT | Hann or Hamming, N = 2048 at 48 kHz (42.7 ms), hop 480 (10 ms); scale N, hop with fs (Dixon used N = 2048/hop 441 at 44.1 kHz) | 100 frames/s | real FFT ≈ 6×10⁴ flops/frame, ≈ 6 Mflop/s per channel |
| Centroid, spread | `μ1 = Σ f_k p_k`, `μ2 = sqrt(Σ (f_k−μ1)² p_k)` (Timbre Toolbox) | 100 Hz | O(N) |
| Flatness | full band plus per-band SFM in the log domain (Timbre Toolbox / Johnston) | 100 Hz | O(N) logs |
| Spectral crest | max/mean (Timbre Toolbox) | 100 Hz | O(N) |
| Roll-off | 95% energy frequency (Timbre Toolbox) | 100 Hz | O(N) |
| Onset strength | `SF(n) = Σ_k H(|X(n,k)| − |X(n−1,k)|)` (Dixon: L1, linear magnitude); alternative Y = log(1+γ|X|) (FMP). A/B both on the project corpus. | 100 Hz | O(N) |
| Onsets | Dixon peak picking: w = 3, m = 3, δ tuned, α optional; adds 3 frames (30 ms) of look-ahead, so analysis/statistics only | 100 Hz | O(1) |
| Transient density [HYPOTHESIS] | onsets/s over a 2 s sliding window, median over 3 windows | 10 Hz | negligible |
| f0 + confidence | YIN on mid (L+R)/2 decimated 4:1 to 12 kHz; W = 25 ms (300 samples), τ_max = 300 (40 Hz), hop 10 ms; outputs f0, d′_min, A_T, state (§6.3) | 100 Hz | ≈ 9 M MAC/s direct form; less with FFT autocorrelation |
| Output harmonic profile | when f0 confidence is high: a_h at h·f0, h = 1..10 (Blackman 100 ms, hop 25 ms, as in the Timbre Toolbox harmonic analysis); tristimulus, OER, noisiness E_N/E_T | 40 Hz | O(N) + peak interpolation |
| Added-distortion residual [HYPOTHESIS] | `r = y − ŷ_lin`, where ŷ_lin is the input through the chain's linear (small-signal) response, latency- and gain-aligned; `RDR_b = E_b[r²]/E_b[ŷ_lin²]` per band. This is f0-agnostic, works on polyphony, and measures harmonics, IMD and aliasing together. | 20–40 Hz | 1 extra FFT per frame |
| Inharmonic increase [HYPOTHESIS] | only when f0 confidence is high: energy outside ±Δ of h·f0 in the output minus the same in the input (relative to total) = online alias/IMD indicator | 40 Hz | O(N) |

#### 6.3 f0 confidence handling
- [PAPER-derived thresholds, HYPOTHESIS fusion] Per hop, compute:
  - `d′_min` (YIN dip value at the selected τ)
  - `A_T` (aperiodicity at T)
  - `SFM` (full band)
  - `L` (slow RMS in dBFS)
  - `stab` (number of consecutive hops with |Δf0| < 50 cents)
- Confidence: `c = clamp((0.35 − d′_min)/(0.35 − 0.10), 0, 1) · g_level · g_stab`, with:
  - g_level = 0 below −60 dBFS (ramping to 1 at −50 dBFS)
  - g_stab = min(stab/3, 1)

  0.10 is YIN's default threshold; 0.35 and the gates are hypotheses to tune on a labelled corpus.
- State output:
  - `SILENT` if L < −60 dBFS
  - `VOICED` if c ≥ 0.6
  - otherwise `NOISE` if SFM is high (e.g. > 0.5), or `AMBIGUOUS/POLYPHONIC` if SFM is low. A low SFM (tonal) with a shallow YIN dip suggests several periodicities or inharmonic partials.

  Apply ±0.1 hysteresis on c.
- Consumers rule: any f0-dependent behaviour (harmonic-targeted excitation, the harmonic profile view, inharmonicity metrics) must fall back to f0-agnostic band-based behaviour unless the state is VOICED. Fall back immediately on loss of VOICED, and re-enter only after stab ≥ 3. f0 is never extrapolated across unvoiced gaps.
- Test-suite calibration: compare against pYIN (librosa defaults above) on labelled monophonic stems and on polyphonic mixes. Report voicing precision/recall and median |Δf0| in cents. Polyphonic mixes should mostly yield NOISE or AMBIGUOUS, with a false-VOICED rate the team sets as acceptance.

#### 6.4 Automated test suite: exact procedures
General rules [HYPOTHESIS unless marked]:
- Analysis in Python (NumPy, float64), mirrored in C++ (double), with both checked on the same golden signals.
- Plugin rendered headless at fs ∈ {44.1, 48, 96} kHz, all adaptive (ZHIA) features frozen for static tests, noise/dither modelling off (or tested separately).
- Pre-roll ≥ reported latency + 0.5 s (and ≥ 10 × the longest internal time constant) is discarded before capture.
- Coherent sampling: N = 65536, M = prime cycle count, f = M·fs/N; rectangular window [ESTABLISHED/VENDOR DOC: ADI, Renesas, TI].
- Worked example (arithmetic): 48 kHz gives a bin width of 0.732421875 Hz; for 997 Hz, M = 1361 (prime), f = 996.826 Hz.
- Report amplitudes as `A_b = 2|X[b]|/N` and harmonic phases relative to the fundamental `φ_k − k·φ_1` (time-shift invariant).
- Fixed seeds for any random phases; golden results stored as versioned JSON.

**T0 — Analyzer self-validation**
- Synthetic float64 signals with known harmonics (e.g. H2 = −40, H3 = −60, H5 = −80, H7 = −100 dBc, random phases) plus a quantized-to-float32 version.
- Pass:
  - float64 recovery |ΔA| ≤ 0.001 dB for components ≥ −120 dBc
  - Python vs C++ agreement ≤ 0.01 dB
  - the analyzer floor (residual of a pure float32 sine) is recorded and used as the noise floor of all later tests
- Non-coherent path (4-term Blackman–Harris, ±K-bin exclusion, energy normalization via Σw²) validated against the coherent path; its tolerance comes from this self-test, not assumed.

**T1 — Bypass, null and latency**
- Signals: white noise and a coherent sine at −1 dBFS.
- Pass:
  - measured latency (cross-correlation peak) equals reported latency exactly
  - with all engines off (or mix = 0), max |y − x_aligned| ≤ 1e−6 (≈ −120 dBFS) for float32 paths, or bit-exact where the path is a pure pass-through

**T2 — Harmonics and THD (per engine, per curve, per drive)**
- Signals: coherent sines near 100 Hz, 997 Hz, 5 kHz and 10 kHz; levels −40, −20, −12, −6, 0 dBFS; drive sweep.
- Bins: fundamental M; in-band harmonics kM < N/2.
- Metrics:
  - H2–H10 in dBc with relative phase
  - DC (H0) in dBFS
  - `THD_F = sqrt(Σ_{k≥2, kf ≤ 20 kHz} A_k²)/A_1`, and `THD_R = THD_F / sqrt(1 + THD_F²)` (arithmetic identity); report the harmonic count
- Golden reference: the same curve evaluated offline in float64 at ≥ 64× oversampling with a high-attenuation decimator, giving ideal in-band harmonics.
- Pass:
  - |ΔH_k| ≤ 0.1 dB for H_k ≥ −80 dBc and k·f ≤ 0.8·fs/2
  - structural [ESTABLISHED physics]: odd-symmetric curves give even harmonics ≤ analyzer floor + 10 dB, and DC likewise; asymmetric/bias curves give an H2 that rises monotonically with the bias control
  - saturator THD is non-decreasing with drive (±0.1 dB tolerance)
  - after the DC blocker, DC ≤ −100 dBFS

**T3 — THD+N**
- Same captures as T2.
- `THD+N_F = sqrt(Σ_{b∈B, b≠0, b≠M} P_b)/sqrt(P_M)`, with B = bins in [20 Hz, 20 kHz] (AES17-style 20 kHz band; also report full band to Nyquist at 96 kHz). Also report THD+N_R and an "AES17-2015-style" variant that excludes [f/√2, f·√2] (secondary source).
- Pass:
  - bypass THD+N ≤ −120 dB [HYPOTHESIS, tie to the T0 floor]
  - per preset: regression within ±0.2 dB of golden

**T4 — SMPTE IMD (RP 120 analogue)**
- Signals: f1 at prime bin 83 (60.79 Hz at 48 kHz/N = 65536, within RP 120's ±3%), f2 at prime bin 9551 (6995.4 Hz), with A2 = A1/4 (−12.04 dB, inside RP 120's 12 ± 1 dB). Peak level stated (e.g. −6 and 0 dBFS peak).
- Metric (FFT analogue of the 10–400 Hz modulation range): `IMD_SMPTE = sqrt(Σ_{k=1}^{6} (A²_{M2+kM1} + A²_{M2−kM1})) / A_{M2}`, with K = floor(400/60.79) = 6. Also report d2 = (A_{M2±M1}) and d3 = (A_{M2±2M1}) separately, as in AP's MOD-IMD idea.
- Pass:
  - regression within ±0.2 dB of golden
  - structural: odd-symmetric curves give d2 ≤ floor + 10 dB

**T5 — DIN IMD**
- Signals: 250 Hz + 8 kHz at 4:1 (frequencies from RaneNote; ratio per a secondary source), on prime bins.
- Same sideband sum as T4 with K = 1 (only 250 Hz falls inside a 400 Hz modulation band); extended K reported for information.
- Pass: regression ±0.2 dB.

**T6 — CCIF/ITU-R twin tone and DFD**
- Signals: two equal tones, each −6 dBFS amplitude (0 dBFS peak sum), near 19 and 20 kHz on prime bins; plus an 80 Hz-spacing variant (AP default) centred at e.g. 5 kHz and 12 kHz.
- Metric: `IMD_CCIF = (A_{f2−f1} + A_{2f1−f2} + A_{2f2−f1}) / (2·A_{f2})`, following AP's description. The product set is to be verified against IEC 60268-3. DFD = CCIF − 6.02 dB (AP).
- Separately report the twin-tone alias products. At 48 kHz these are 2f1 → 10 kHz, 2f2 → 8 kHz, 3f1 → 9 kHz and 3f2 → 12 kHz (computed per fs by folding).
- Pass:
  - regression ±0.3 dB
  - alias products below each quality mode's T9 target

**T7 — Multitone (Czerwinski rationale; design is HYPOTHESIS)**
- Tones: about 31 tones at 1/3-octave spacing, 25 Hz–20 kHz. Each on a distinct bin b ≡ 1 (mod 4) of N = 65536: 2nd-order products b_i ± b_j are then ≡ 0 or 2 (mod 4) and never hit a tone bin. Check and nudge so that 3rd-order difference products (2b_i − b_j, b_i + b_j − b_k) avoid tone bins.
- Fixed-seed random phases; crest factor recorded; RMS levels −20 and −10 dBFS.
- Metrics:
  - `TD+N = 10·log10(Σ_{non-tone b ∈ [20 Hz, 20 kHz]} P_b / Σ_tones P)`
  - per-1/3-octave distortion spectrum
  - the same with plugin bypassed as floor reference
- Pass: regression ±0.3 dB. Also report whether TD+N stays consistent with single-tone THD trends across drive (informational).

**T8 — Synchronized exponential swept sine (frequency-dependent harmonics)**
- Signal: `x(t) = sin(2π f1 L e^{t/L})`, f1 ≈ 20 Hz, f2 = 20 kHz (≤ 0.9·fs/2), T ≈ 10 s, with f1·L made an integer (Novak synchronization; rounding rule to be verified). Short fades at the ends; levels −20 and −6 dBFS.
- Deconvolution with the analytic X(f) (Novak). Extract h_n at −L·ln(n), with a window shorter than the order spacing L·ln((n+1)/n) (inference). H_n(f) for n = 1..5 gives THD(f) curves.
- Pass:
  - THD(f) at 100 Hz, 1 kHz and 5 kHz agrees with T2 within ±0.5 dB [HYPOTHESIS]
  - run only with adaptivity frozen (Farina/Novak assumptions)

**T9 — Aliasing (steady tones)**
- Signals: coherent sines on a 1/6-octave grid from 27.5 Hz to 4186 Hz (Kahles range), extended to 16 kHz; 0 dBFS and −12 dBFS; maximum drive; harshest curve per engine; every oversampling/quality mode.
- Bins:
  - harmonic set `H = {kM : kM < N/2}`
  - alias set `A = {fold(kM mod N) : kM ≥ N/2, k ≤ K_max}`, with K_max where the golden model's harmonic amplitude falls below the T0 floor
  - all distinct (§3 inference)
- Metrics:
  - `ASR = 10·log10(Σ_{b∈A} P_b / P_M)` (predicted-alias-bin sum)
  - worst single alias (dBc)
  - inharmonic residual ratio `IRR = 10·log10((P_band − P_0 − Σ_{b∈H} P_b − P_floor)/P_M)` (Kahles-like, catches non-predicted spurious content)
  - A-weighted variants
  - ANMR once a masking model is implemented (Kahles/Brandenburg–Sporer NMR)
- Pass:
  - perceptual: in modes marketed as anti-aliased, ANMR ≤ −10 dB at every f0 from 27.5 to 4186 Hz (Kahles' audibility threshold) [PAPER threshold; applying it as acceptance is HYPOTHESIS]
  - regression: ASR not worse than golden by > 1 dB
  - in-band harmonics still pass the T2 tolerance, so anti-alias filters do not bend the harmonic profile
  - absolute ASR targets per mode are to be set after first measurements, not promised beforehand (a hard clip's harmonics decay slowly, so unweighted aliasing at high f0 can remain high even with 8× oversampling)

**T10 — Dynamic behaviour (bursts and steps)**
- Signals:
  - Hann-windowed 6.5-cycle bursts at 40, 100, 1000 Hz (CEA-2010-style shape)
  - level steps of a coherent ≈ 997 Hz tone: 2 s at −30 dBFS → 2 s at 0 dBFS → 2 s at −30 dBFS
  - 10-cycle gated bursts at 10% duty
- Analysis: short-time harmonic analysis, either period-synchronous DFT or Blackman 100 ms/25 ms hop as in the Timbre Toolbox, giving H_k(t) and THD(t); output-envelope overshoot; settling time to within 0.1 dB of steady-state THD.
- Pass:
  - stateless engines: H_k(t) constant within ±0.05 dB from the 2nd period on
  - stateful/adaptive engines: settling times within ±10% of documented time constants
  - two offline renders bit-identical (determinism)

**T11 — Transient fidelity** (metrics in §6.5): per preset category on a fixed drum/percussive/vocal corpus.

#### 6.5 Transient metrics (all HYPOTHESIS compositions of cited building blocks)
Setup:
- Align input and output by the reported latency; level-match by whole-file RMS (or integrated loudness).
- Detect onsets O on the input offline: SF with Dixon peak picking, non-causal allowed.
- For each onset o: attack window W_o = [o − 5 ms, o + 50 ms] and sustain window S_o = [o + 50 ms, o + 250 ms].

Metrics:
- `ΔPeak_o = 20·log10(peak_out(W_o)/peak_in(W_o))` (sample peak; true-peak optional)
- `ΔCF_o = CF_out(W_o ∪ S_o) − CF_in(W_o ∪ S_o)` (crest factor in dB; crest factor appears among Fenton's comparison measures)
- `TER_o = 10·log10(E(W_o)/E(S_o))`, and `ΔTER_o = TER_out − TER_in`
- `Δt_att,o` = difference of attack durations from weakest-effort segmentation (α = 3, thresholds 0.1–1.0; Timbre Toolbox) on a 1 ms-hop RMS envelope
- `ρ_env,b` = Pearson correlation between input and output log-envelopes (10 ms RMS, dB) over ∪(W_o ∪ S_o), per crossover band b
- Optional `ΔPunch` = Fenton PM95 (out − in) once implemented

Reporting:
- Median and IQR across onsets (Timbre Toolbox practice).
- Suggested pass for "transparent/glue" presets: median ΔCF ≥ −1 dB, median ρ_env ≥ 0.98, |median Δt_att| ≤ 1 ms.
- "Crush/drive" presets document their values; CI then tests regression only (±0.2 dB, ±0.01 ρ).
- All thresholds need listening validation before being treated as quality claims.

#### 6.6 In-plugin verification engine
- [HYPOTHESIS] "Measure" mode: the background thread renders T2, T3 and T9 signals at reduced N (e.g. 16384) through a **cloned DSP graph** built from a parameter snapshot and allocated off the audio thread. It never touches the live path. Results are labelled with exact settings (fs, N, levels), so the user's view of THD, harmonics and aliasing for the current preset is reproducible and matches the CI suite.
- [HYPOTHESIS] Live monitoring on music: the added-distortion residual RDR_b (f0-agnostic) and, only when the f0 state is VOICED, the harmonic profile and inharmonic increase. Classic THD/THD+N figures are shown only for synthetic test signals, never for music, because they are undefined without a single test tone.

### Gaps
- All pass/fail numbers above are proposals. No standard defines acceptance criteria for distortion plugins, and the AES17 and IEC 60268-3 normative texts were not accessed.
- ANMR needs a masking-threshold model that was not retrieved; until it is implemented, aliasing acceptance relies on ASR/IRR regression.
- The multitone design rules from Czerwinski et al. are behind a paywall; the mod-4 bin rule is this researcher's derivation.
- The Novak synchronization rounding rule, the MPM k value and the YIN JASA step details need confirming from primary texts before coding.
- The f0-confidence thresholds (0.35, −60 dBFS, 3-hop stability) and the transient-metric thresholds require tuning and listening validation on a labelled corpus.
