# Psychoacoustics of harmonic distortion, saturation and excitation (research notes for ZYGOTE DISTORT)

Compiled 2026-12-20. Claim labels: **[ESTABLISHED]** = standard/textbook consensus or a mathematical identity; **[PAPER: …]** = peer-reviewed article or convention paper; **[VENDOR DOC]** = patents, manufacturer or trade-press descriptions; **[HYPOTHESIS]** = inference or design proposal not directly tested in the cited work; **[LORE]** = audio-industry folklore or practitioner anecdote. "unverified" = could not be confirmed in this session.

Access note: full texts were read for Tan, Moore & Zacharov (JAES 2003), Lee & Geddes (AES 115th, paper 5891), ITU-R BS.1116-3, BS.1534-3, BS.1770-5, ECMA-418-2 (4th ed.), Mores et al. (AES 126th), Moliner et al. (DAFx 2020), Ronan et al. (ICMC|SMC 2014) and Kates & Arehart (HAAQI, 2016). Everything else was read at abstract level or through secondary sources, and is marked as such. Many AES E-Library pages returned HTTP 403, so the full texts of the Rnonlin paper, the GedLee theory paper, Temme et al. and Fenton & Lee could not be read.

---

## 1. Perception of nonlinear distortion: low- vs high-order products, intermodulation, masking, perceptual metrics (GedLee, DS, Rnonlin), and why THD correlates poorly

### Takeaway
Perceived distortion depends on **where in amplitude** the nonlinearity acts (near zero vs only on peaks), **where in frequency** the products land relative to the signal's own components (masking), and **whether the products are inharmonic** (intermodulation). A single-level THD or IMD percentage captures none of these. In a controlled test, THD and IMD had no significant correlation with ratings. Perceptually motivated measures (GedLee Gm, the multitone "DS" score, auditory-filterbank Rnonlin) explained most of the variance for artificial distortions, but less for real transducers.

### Cited Findings
- **[PAPER: Tan, Moore & Zacharov 2003, JAES 51(11):1012–1031]** Mechanisms. Perception is not closely related to %THD or %IMD; it depends on the frequencies of the products relative to the primaries. Products close to a primary may be masked; products remote from the primaries are heard more easily. Products can also interact with primaries to create temporal effects (AM/FM), and the audibility of these depends on frequency separation and relative phase. Percentage metrics ignore both frequency and phase, and sine-based tests may not represent amplitude-fluctuating music or speech. The authors also note that nonlinear distortion is typically described as harshness, roughness, crackles or clicks. — [Tan et al. 2003 (PDF)](https://convexoptimization.com/TOOLS/Tuan.pdf)
- **[PAPER: Tan et al. 2003]** Design of Experiment 1:
  - **Listeners:** 10 (aged 15–35, thresholds ≤20 dB HL), on Sennheiser HD580 earphones.
  - **Distortions (32 conditions):** hard and soft clipping, both symmetrical and asymmetrical (positive peaks only), clipping 0.5–10 % of the time; soft-clip threshold defined as the input where a sine's output is 2 dB below linear; centre clipping at 0.5–10 % of RMS; "full-range" power-law distortion |x|^α with α = 0.5–2.
  - **Scale:** 1–10, where 10 = clean.
  - **Level control:** every stimulus was set to roughly constant loudness (86.4 phons, binaural) using the Moore et al. loudness model, which included the earphones' diffuse-field response.
  - **Playback chain:** the earphones' own distortion was verified to be negligible (2nd harmonic ≥70 dB and 3rd ≥84 dB below the primary, up to 90 dB SPL). — [Tan et al. 2003](https://convexoptimization.com/TOOLS/Tuan.pdf)
- **[PAPER: Tan et al. 2003]** Results of Experiment 1:
  - Soft clipping, and centre clipping up to 2 %, had little effect.
  - Hard symmetrical clipping 10 % of the time gave mean ratings of about 3.5 (speech) and 3.1 (music).
  - Full-range distortion with α = 0.5 or 2 gave means close to 1.
  - Group means were highly reproducible across sessions (r = 0.988 speech, 0.985 music). The across-subject SD was about 1.3 scale units.
  - Even small distortions never averaged above 9.2 (speech) or 9.0 (music), which reflects listeners avoiding the scale ends. — [Tan et al. 2003](https://convexoptimization.com/TOOLS/Tuan.pdf)
- **[PAPER: Tan et al. 2003]** Experiment 2, frequency-specific distortion (bands 0–606, 606–1973, 1973–5583 and 5583–22050 Hz):
  - When the products were free to spread ("prefiltering"), ratings were lower when the distortion originated in the **low** bands, because the harmonics covered a wide range including the upper bands.
  - When post-filtering confined the products to their band, ratings were higher overall and more uniform across bands.
  - Exception: for full-range α = 0.7, the two middle bands (606–5583 Hz) were rated significantly worse than the lowest and highest bands (p < 0.001). — [Tan et al. 2003](https://convexoptimization.com/TOOLS/Tuan.pdf)
- **[PAPER: Tan et al. 2003]** The objective "DS" score:
  - **Measurement:** output spectrum of each nonlinear system for a 10-component multitone, log-spaced from 50 to 15 000 Hz, with RMS equal to the programme input level. Analysed in 30-ms frames over 1 s.
  - **Experiment 1:** inverse correlation of DS with ratings 0.98 (speech) and 0.97 (music).
  - **Experiment 2:** 0.87 and 0.80.
  - **Windowing:** reduced the correlations. The authors attribute this to very-low-level products being perceptually irrelevant (masked by primaries or below threshold). — [Tan et al. 2003](https://convexoptimization.com/TOOLS/Tuan.pdf)
- **[PAPER: Tan et al. 2003]** Experiment 3 used real miniature transducers (13–20 mm, 15 systems × 2 levels; band-passed 301–15 900 Hz):
  - Overall DS correlation: 0.64 (speech) and 0.595 (music).
  - Artificial distortions alone: −0.91 and −0.86.
  - Real-transducer distortions alone: −0.60 and −0.67.
  - The authors state that, for the distortions studied, the intermodulation components are often not harmonically related to the signal and always degraded quality. They cite Larsen & Aarts as a case where specific distortion can raise quality. — [Tan et al. 2003](https://convexoptimization.com/TOOLS/Tuan.pdf)
- **[PAPER: Lee & Geddes 2003, AES 115th Conv., paper 5891]** Method:
  - **Listeners:** 34 normal-hearing (19–39 years, mean 21).
  - **Stimuli:** 21 stimuli made from one 15-s orchestral and vocal excerpt by applying static, memoryless transfer functions with no frequency dependence. Three families: Taylor series; a dead-zone/discontinuity type; Fourier series.
  - **Playback and scale:** Etymotic ER-4 earphones; a 7-point scale from "better than reference" to "intolerable".
  - **Repetitions:** at least 3 per stimulus, extended up to 5 if the across-repetition SD was greater than 1.
  - **Reference metrics:** THD measured with a sine (level not stated); IMD with 100 Hz + 6 kHz at 4:1. — [Lee & Geddes 2003 (PDF)](https://cdn.shopify.com/s/files/1/0142/2848/8292/files/12465.pdf); [AES listing](https://www.aes.org/e-lib/browse.cfm?elib=12465)
- **[PAPER: Lee & Geddes 2003]** Correlations with mean ratings (21 stimuli):
  - THD: r = −0.423 (p = 0.06).
  - IMD: r = −0.345 (p = 0.13).
  - GedLee Gm: r = 0.68 (p < 0.001).
  - After post-hoc exclusion of the 3 stimuli with Gm > 10, Gm reached r = 0.95 and regression R² = 0.9 (F(1,16) = 138.8). — [Lee & Geddes 2003](https://cdn.shopify.com/s/files/1/0142/2848/8292/files/12465.pdf)
- **[PAPER: Lee & Geddes 2003]** Illustrative stimuli from the paper's tables (higher rating = more perceived distortion):

  | Stimulus | THD | IMD | Gm | Mean rating |
  |---|---|---|---|---|
  | 16 | 51 % | 126 % | 2.2 | 0.37 |
  | 9 | 0.10 % | 0.30 % | 8.5 | 3.28 |
  | 10 | 0.02 % | — | 12.2 | 2.31 |
  | 17 | 6 % | 6 % | 9.4 | 4.18 (worst) |

  The authors state that Gm < 1.0 can be expected to be "imperceptible", and Gm < 3.0 "barely perceptible but not annoying". — [Lee & Geddes 2003](https://cdn.shopify.com/s/files/1/0142/2848/8292/files/12465.pdf)
- **[PAPER: Lee & Geddes 2003]** The Gm definition (their eq. 4):
  - **Form:** the square root of an integral over the normalized input range [−1, +1] of the squared second derivative (curvature) of the transfer function T(x), weighted by cos²(πx/2).
  - **What the weighting does:** it equals 1 at x = 0 and 0 at |x| = 1, so curvature at low signal amplitudes counts most and curvature at full scale counts least. A linear T(x) gives Gm = 0.
  - **Discontinuities:** these make the integral singular, so the authors lightly smoothed them.
  - **Caveats:** exponent placement is partly garbled in our text extraction. A 2006 Stereophile follow-up discusses a correction concerning the overall square root (unverified). The masking rationale is in the companion theory paper (AES paper 5890), which was not read. — [Lee & Geddes 2003](https://cdn.shopify.com/s/files/1/0142/2848/8292/files/12465.pdf); [Geddes & Lee theory paper listing](https://aes.org/publications/elibrary-page/?id=12464); [Stereophile follow-up](https://stereophile.com/content/euphonic-distortion-naughty-nice-follow-july-2006)
- **[PAPER: Lee & Geddes 2003]** Limitations visible in the paper:
  - one excerpt and one level;
  - static curves only;
  - the overall level was set once for comfort and not re-matched per stimulus, so compressive curves may differ in loudness;
  - the r = 0.95 figure depends on a post-hoc exclusion;
  - the authors call Gm less appropriate for extreme distortion. — [Lee & Geddes 2003](https://cdn.shopify.com/s/files/1/0142/2848/8292/files/12465.pdf)
- **[PAPER: Tan, Moore, Zacharov & Mattila 2004, JAES 52(7/8):699–711; abstract-level]** Rnonlin uses a gammatone auditory filterbank. For each filter, it cross-correlates the outputs for the original and distorted signals over brief frames, then sums the per-filter maxima with weights. The abstract reports higher correlations with ratings than DS. — [AES listing](https://www.aes.org/e-lib/browse.cfm?elib=13013)
- **[PAPER: Kates & Arehart 2016, IEEE/ACM TASLP 24(2):354–365 (HAAQI); secondary for Tan 2004]**
  - **Tan et al. 2004 model, as reported here:** correlations of 0.98 (broadband distortion), 0.95 (narrowband) and 0.92 (lab distortions mixed with cell-phone receiver outputs). Tan's distortions were mild (peak clipping on at most 10 % of samples).
  - **HAAQI:** its nonlinear term reached r = 0.962 with clipping up to 70 %.
  - **PEAQ:** the neural-network version performed poorly (r = 0.446), saturating near −4 for low-quality conditions; a linear-fit version reached 0.913.
  - **HASQI v2:** 0.910 on music. — [Kates & Arehart 2016 (PMC)](https://pmc.ncbi.nlm.nih.gov/articles/PMC4849486)
- **[PAPER: Moore, Tan, Zacharov & Mattila 2004, JAES 52(12):1228–1244; abstract-level]** The model was extended to combined linear plus nonlinear distortion, with prediction correlations above 0.85 (speech) and above 0.90 (music). — [AES listing](https://aes2.org/publications/elibrary-page/?id=13034)
- **[PAPER: Temme, Olive, Tatarunis, Welti & McMullin 2014, AES 137th Conv., paper 9118; abstract and secondary]**
  - Five headphones were equalized to the same frequency response before distortion and preference were compared. — [AES listing](https://www.aes.org/e-lib/browse.cfm?elib=17441)
  - A testing-lab summary written with Sean Olive reports that distortion metrics correlated weakly with preference. Non-coherent distortion measured with music correlated best.
  - The lab's own detection tests found headphone distortion became audible only at about 104–112 dBA (secondary source). — [RTINGS](https://www.rtings.com/headphones/learn/research/distortion-audibility)
- **[LORE/historical]** Weighted THD schemes:
  - **Shorter (1950):** "The influence of high order products in non-linear distortion", Electronic Engineering 22(266):152–153. Each harmonic amplitude is multiplied by n²/4 (as described by Stereophile), and harmonics weaker than 0.03 % are neglected (AES reference text, poorly OCR'd).
  - **RCA (1942):** the Radiotron handbook proposed a similar high-order emphasis.
  - No modern listening-test validation of these weightings was found. — [Stereophile (Howard 2006)](https://stereophile.com/content/euphonic-distortion-naughty-nice); [AES document citing Shorter](https://www.aes.org/e-lib/download.cfm/17812.pdf?ID=17812)

### Inferences
- **[HYPOTHESIS]** Three variables, not one number, predict how objectionable distortion is:
  1. how much of the time and at what signal amplitudes the curve is non-linear (Tan's "% of time clipped" gave orderly ratings; Gm weights low-level curvature);
  2. how hard or smooth the knee is (soft ≪ hard clipping);
  3. how far the products fall from masking primaries, including whether they are inharmonic IMD.

  THD measured with one sine at one level ignores (1) and (3) entirely. That is why a 0.1 %-THD dead zone was rated worse than a 51 %-THD smooth compressive curve.
- **[HYPOTHESIS]** For the plugin's own QA, measure distortion with a multitone at programme RMS (Tan's 10-component, 50 Hz–15 kHz DS recipe) and with music-based residuals, not with THD.
- **[HYPOTHESIS]** "High-order harmonics are worse" holds mostly because high-order products land far above the masking pattern of their parent and crowd into the same critical bands (see Section 3). It is a frequency-distance effect, not a magic property of the harmonic number. Low-register material is the critical case: its harmonics span the most sensitive region (Tan Exp. 2).
- **Possible tension.** Tan found centre clipping up to 2 % of RMS nearly harmless. Gm, by contrast, heavily penalizes low-level (dead-zone) curvature, and in Lee & Geddes the dead-zone stimuli ranged from imperceptible to annoying. The two studies parameterized dead zones differently (relative to RMS vs absolute δ on a full-scale axis), so magnitude probably reconciles them. This is not settled.
- **[HYPOTHESIS]** Post-filtering that confines products to a band improved ratings in Tan Exp. 2. This directly supports multiband saturation and pre/post-filtered exciter topologies as a way to control the perceptual cost.

### Gaps
- Exact Rnonlin coefficients and the 2004 paper's own correlation table were not read (paywall). A search snippet claimed an independent study found Rnonlin correlated poorly and proposed a normalization; the source could not be verified.
- No modern controlled study was found giving audibility or annoyance thresholds **per harmonic order** for music; classic loudspeaker-distortion threshold studies were not retrieved.
- All of these studies use static (memoryless) nonlinearities. Distortion with memory (bias shift, sag, hysteresis) is not covered.
- The GedLee theory paper (rationale and exact formula) was not read; verify it before implementing Gm.

---

## 2. Even vs odd harmonics: what controlled studies show, what is anecdotal, and the role of asymmetry and DC

### Takeaway
No controlled, peer-reviewed listening study isolating **harmonic parity** as the cause of "warmth" was found. The idea traces to Hamm's 1973 overload measurements, combined with descriptive timbre labels and later informal listening. What is evidenced is narrower: smooth (soft) nonlinearities with low-order, decaying spectra are less objectionable than hard, high-order ones. Parity is confounded with knee hardness, level and intermodulation. Parity does matter in one specific case: missing-fundamental bass synthesis, where an even-only series shifts the perceived pitch up an octave.

### Cited Findings
- **[PAPER: Hamm 1973, JAES 21(4):267–273; measurement paper with anecdotal perceptual claims]**
  - Tubes, transistors and op-amps were compared in **overload**, driven up to 12 dB past a 1 % third-harmonic point with harmonics plotted to the 7th, and fell into distinct harmonic groupings.
  - Timbre descriptors were attached by analogy: odd 3rd/5th sound "stopped/covered", even 2nd/4th/6th "choral/singing".
  - These are labels, not controlled listening results (details from reprints, not verified against the JAES original). — [AES listing](https://www.aes.org/e-lib/browse.cfm?elib=1980); [reprint, part 2](https://www.butleraudio.com/tubesvstrans2.html)
- **[LORE / informal test: Howard, Stereophile 2006; secondary summary]**
  - The author synthesized harmonic patterns and judged that a full complement of even plus odd harmonics was preferable to odd-only or even-only patterns.
  - He characterized the evidence for "euphonic" distortion as anecdotal and the supporting arguments as weak.
  - He describes Hiraga's thesis that an ideal pattern has progressively decreasing harmonic amplitudes, even orders included.
  - Single-author, informal listening. — [Stereophile](https://stereophile.com/content/euphonic-distortion-naughty-nice)
- **[Informal, not peer-reviewed: Archimago 2020 online blind tests]** Respondents tended to choose samples with **less** added distortion as "better". The harmonic types were not isolated. — [Archimago, part II](https://archimago.blogspot.com/2020/06/blind-test-results-part-ii-is-high.html)
- **[PAPER: Tan et al. 2003]** Symmetrical (odd-only) and asymmetrical (positive-peak-only, even plus odd) hard and soft clipping were both tested. The paper's stated conclusions concern knee hardness and distortion type (soft and centre: small effects; hard and full-range: large effects), not parity. No parity advantage is claimed in the text we read. — [Tan et al. 2003](https://convexoptimization.com/TOOLS/Tuan.pdf)
- **[PAPER: Oo, Gan & Hawksford 2011, JAES 59(11):804–824; abstract-level]** In virtual-bass systems, nonlinear devices graded with Rnonlin suggested the ideal transfer function is **asymmetric**, with a negative second derivative over the input range 0–1. This is context-specific evidence that asymmetric curves can grade well. — [AES listing](https://www.aes.org/e-lib/browse.cfm?elib=16149)
- **[PAPER: Moliner, Rämö & Välimäki 2020, DAFx-20 pp. 86–93]** A half-wave rectifier, being asymmetric, generates even harmonics, and the missing-fundamental percept then lands at 2f0, an octave too high. The authors therefore cascade another function to restore odd harmonics. — [Moliner et al. 2020](https://acris.aalto.fi/ws/portalfiles/portal/51973173/Eloi2020_Virtual_bass_DAFx2020.pdf)
- **[Preprint, low evidential weight: Vallejo Reyes 2023, Univ. of York]** Restates that asymmetric clipping yields mixed odd and even harmonics. Its own "clean soft clipping" conclusion rests on Tan et al. 2003 plus spectrogram inspection; it ran no listening test. — [White Rose preprint](https://eprints.whiterose.ac.uk/208893/)
- **[ESTABLISHED — trigonometric identities]**
  - **Second-order term:** squaring A·sin ωt gives A²/2 (DC) minus (A²/2)·cos 2ωt. An even-order term therefore always creates DC plus the 2nd harmonic, and the DC tracks the signal envelope.
  - **Two tones through a second-order term:** they produce f1 + f2 and |f2 − f1|, which are inharmonic unless the tones are harmonically related.
  - **Third-order term:** produces 3f, plus 2f1 ± f2 and 2f2 ± f1 for two tones. The 2f1 − f2 and 2f2 − f1 products lie close to the primaries.

### Inferences
- **[LORE] "Even harmonics sound warm, odd harmonics sound harsh."** The cited sources give no controlled support. A plausible physical reading: 2nd and 4th harmonics are octaves of a single tone and fuse with it. On polyphonic material, however, the same even-order term also generates **difference tones** (low, inharmonic "mud") and sum tones. Parity alone cannot predict pleasantness on chords. **[HYPOTHESIS]**
- **[HYPOTHESIS]** Better control variables than parity: knee smoothness; the slope of the harmonic decay (Hiraga-like monotonic decay); the order at which the spectrum falls below masking; and the inharmonic (IMD) share.
- **[ESTABLISHED, math → design]** Asymmetric curves produce static and **envelope-modulated DC**, i.e. a subsonic component that follows the dynamics. A DC-blocking high-pass after asymmetric stages is mandatory for headroom and to avoid low-frequency "thumps". Whether moderate envelope-DC is audible on full-range playback was not found in the literature (unverified).
- **[HYPOTHESIS]** Bias-shifted curves (adding DC before a symmetric curve) move curvature toward the zero crossing for one polarity. Gm predicts this raises perceptual cost faster than THD suggests.

### Gaps
- No controlled even-vs-odd perception study was found. AES E-Library papers that might contain one were not accessible.
- No data were found on the audibility of envelope-dependent DC shift, or of tube-style bias shift (memory effects).
- A 2023 Max Planck Institute study on the pleasantness of nonlinear distortion in synthetic triads, which varies roughness and spectral centroid, could not be fetched (HTTP 403). It is likely relevant to the chord-type × distortion interaction. — [MPI PDF (not read)](https://pure.mpg.de/pubman/item/item_3525507_1/component/file_3525508/mus-23-bal-01-pleasantness.pdf)

---

## 3. Roughness, sharpness/brightness, harshness (2–6 kHz) and sibilance: measurable correlates and how added harmonics shift them

### Takeaway
**Roughness** and **sharpness** are standardized, computable correlates:
- **Roughness:** envelope fluctuations of roughly 20–300 Hz within a critical band, maximal near 70 Hz, measured in asper. Standards: ECMA-418-2; the Daniel & Weber model.
- **Sharpness:** measured in acum (DIN 45692). Sharpness and the spectral centroid track brightness.

Distortion products that create closely spaced partials (IMD, aliasing, crowded high-order harmonics) raise roughness. Added high-frequency harmonics raise sharpness and centroid. "Harshness" and "warmth" have **no standardized metric**. The best evidence-based proxy for harshness is an increase in sharpness plus roughness in the mid/high bands. Tan's data show that distortion confined to about 0.6–5.6 kHz was especially degrading for one distortion type.

### Cited Findings
- **[ESTABLISHED: ECMA-418-2, 4th ed., June 2025]** Roughness and fluctuation strength:
  - **Fluctuation strength:** slow variations (typically below 20 Hz), maximal near 4 Hz.
  - **Roughness:** faster variations up to about 500 Hz, maximal near 70 Hz. Envelope rates of 20–300 Hz are perceived as rough; "R-roughness" appears near 20 Hz. Either AM or FM can produce it.
  - **Where it comes from:** a time-varying envelope within one critical band, e.g. two or more tonal components of similar frequency.
  - **Effect:** rising roughness makes sounds more attention-grabbing, aggressive and annoying, with no change in loudness or dBA.
  - **Calibration:** a 1 kHz, 60 dB SPL sinusoid amplitude-modulated at 70 Hz equals 1 asper; validation uses 100 % modulation.
  - **"Prominent roughness" threshold:** the single-value roughness exceeds 0.2 asper (defined for ITT equipment noise).
  - **Accuracy:** the model stays within ±0.1 asper of reference curves for carriers from 125 Hz to 8 kHz. — [ECMA-418-2 (PDF)](https://ecma-international.org/wp-content/uploads/ECMA-418-2_4th_edition_june_2025.pdf)
- **[PAPER: Mores, Smit & Wiese 2009, AES 126th Conv.]**
  - **Design:** a re-run of Aures' 1984 roughness-matching experiment, whose original panel was 8 people, with 50 participants (49 retained).
  - **Sensitivity:** greatest around 1 kHz (1–2 kHz), declining toward higher carriers, and toward lower carriers (more steeply at higher modulation rates).
  - **Agreement with Aures:** the medians were roughly confirmed, but not Aures' precision. The authors caution against over-relying on any single roughness dataset.
  - **Musicians vs non-musicians:** only minor differences. — [Mores et al. 2009 (PDF)](https://mores.mt.haw-hamburg.de/paper/126th_AES_Munich_Roughness.pdf)
- **[ESTABLISHED: implementations]** The open-source MOSQITO library implements DIN 45692 sharpness, Daniel & Weber roughness, ECMA-418-2 roughness, and ISO 532-1:2017 loudness (stationary and time-varying). — [MOSQITO docs](https://mosqito.readthedocs.io/en/latest/source/reference/mosqito.sq_metrics.html)
  - Daniel & Weber (1997), "Psychoacoustical roughness: implementation of an optimized model", Acustica 83:113–123: bibliographic details not re-verified in this session.
  - A 2024 paper (Wanty, Glesser et al.; abstract-level via search) reports that parts of the ECMA-418-2 roughness procedure are open to interpretation or underspecified. — [listing](https://ai.updf.com/paper-detail/ECMA-418-2-roughness,-a-challenging-implementation-wanty-glesser-2424c69489717508c43912aad89dbf4bc3c2a32f)
- **[ESTABLISHED: sensory dissonance of partial pairs]** Sethares' parameterization of the Plomp–Levelt curve:
  - **Formula:** d(f1, f2) = A1·A2·[e^(−b1·s·Δf) − e^(−b2·s·Δf)], with s = d*/(s1·f_min + s2).
  - **Parameters (paper):** b1 ≈ 3.5, b2 = 5.75, d* = 0.24, s1 ≈ 0.021, s2 ≈ 19.
  - **Parameters (common code):** 3.51, 5.75, 0.0207 and 18.96.
  - The original Plomp & Levelt (1965) curve was fit to pure-tone pairs. — [Sethares paper (PDF)](https://minds.wisconsin.edu/bitstream/handle/1793/9494/file_1.pdf?sequence=1); [reference implementation](https://gist.github.com/endolith/3066664); [Plomp & Levelt 1965 (PDF, not re-read)](https://www.math.miami.edu/~armstrong/592sp15/Plomp_Levelt_1965.pdf)
- **[ESTABLISHED: DIN 45692:2009-08]** "Measurement technique for the simulation of the auditory sensation of sharpness" is the current German standard for sharpness. The von Bismarck (1974) and Aures (1985) sharpness variants and their weighting constants were not re-verified here. — [DIN Media listing](https://www.dinmedia.de/en/standard/din-45692/117635111)
- **[PAPER: Marui & Martens, AES conventions 2003–2005; abstract-level, mapping of claims to specific IDs not verified]**
  - Perceived sharpness was a salient attribute that varied with distortion-effect parameters.
  - The standard sharpness formula (a weighted first moment of the specific-loudness distribution) is insensitive to low-frequency spectral-envelope changes.
  - A timbre space of distorted guitar tones matched for Zwicker sharpness had three dimensions. The first related to sharpness; the second and third separated the processor types (e.g. fuzz vs overdrive vs distortion).
  - "Dark–bright" ratings correlated best with Zwicker sharpness, whereas "sharp–dull" correlated best with spectral skewness. — [AES 12520](https://aes.org/publications/elibrary-page/?id=12520); [AES 13288](https://aes.org/publications/elibrary-page/?id=13288); [AES 13202](https://aes.org/publications/elibrary-page/?id=13202); [AES 11269](https://aes2.org/publications/elibrary-page/?id=11269)
- **[PAPER: Schubert & Wolfe 2006, Acta Acustica united with Acustica 92:820–825]** Perceived brightness tracked the **absolute** spectral centroid (r = 0.513, p ≤ 0.01), not the centroid divided by F0 (r = 0.030, p = 0.441). — [Schubert & Wolfe (PDF)](https://www.phys.unsw.edu.au/jw/reprints/SchubertWolfe06.pdf)
- **[PAPER: Marozeau & de Cheveigné 2007, JASA; abstract-level]** F0 also affects the brightness dimension; the authors suggest a corrective factor. — [DTU listing](https://orbit.dtu.dk/en/publications/the-effect-of-fundamental-frequency-on-the-brightness-dimension-o/)
- **[PAPER: Tan et al. 2003]** With distortion products confined to their band, full-range α = 0.7 distortion in the 606–1973 and 1973–5583 Hz bands was rated significantly worse than in the lowest or highest band. This is the closest controlled evidence found for a mid/upper-mid "harshness-sensitive" region for distortion. — [Tan et al. 2003](https://convexoptimization.com/TOOLS/Tuan.pdf)
- **[Thesis, weak evidence]** A real-time "warmth" descriptor built on Williams & Brookes' "warmth region" idea was tested with 51 participants. Warmth ratings correlated with spectral centroid, but listeners did not reliably notice warmth reductions. — [U. Porto thesis (PDF)](https://repositorio-aberto.up.pt/bitstream/10216/111170/2/257745.pdf)
- **[VENDOR DOC / trade press: Sound On Sound, P. White, Feb 1995]** Excessive exciter processing yields a harsh, fatiguing sound. Over-processing the top end can aggravate sibilance, expose existing distortion and raise noise. — [SOS "How Enhancers Work"](https://www.soundonsound.com/techniques/how-enhancers-work)

### Inferences
How added harmonics shift these attributes:
- **Brightness and sharpness:** any process that adds energy above the existing centroid (exciters; saturating low and mid sources whose harmonics spread upward) raises centroid and DIN sharpness. **[ESTABLISHED by definition of the metrics]**
- **Roughness:** this rises when nonlinear products land within one critical band of each other or of the primaries. Typical causes are third-order IMD (2f1 − f2 next to f1), high-order harmonics of low notes (where adjacent harmonics are closely spaced relative to the critical bandwidth at high frequencies), difference tones in chords, and aliasing. **[HYPOTHESIS grounded in the ECMA-418-2 definition and Plomp–Levelt/Sethares]**
- **"Harshness" [LORE as a term]:** this is best operationalized as ΔSharpness plus ΔRoughness, weighted toward about 1–6 kHz. That region is supported indirectly by peak roughness sensitivity near 1–2 kHz (Mores) and Tan's middle-band result. The 2–6 kHz framing is engineering lore without a dedicated study found. **[HYPOTHESIS]**
- **"Warmth":** no validated metric exists. The working hypothesis is a lower centroid and more relative low and low-mid energy, *plus* the absence of HF roughness and sharpness increases. Standard sharpness cannot capture low-frequency envelope changes (Marui & Martens), so a separate low-band descriptor is needed. **[HYPOTHESIS]**
- **"Density" [LORE as a term]:** no metric found. Plausible correlates are reduced crest factor, more partials per critical band (spectral fill) and higher loudness at equal peak. Each must be tested. **[HYPOTHESIS]**

### Gaps
- No validated psychoacoustic metric or threshold for "harshness", "warmth" or "density" in music was found.
- ECMA-418-2's 0.2-asper threshold is defined for ITT equipment noise, not music.
- The von Bismarck and Aures sharpness formulas and the Zwicker & Fastl "sensory pleasantness" formula were not re-verified.
- The sibilance frequency range and de-essing evidence were not researched to source level.
- Plomp's (1964) result that only about the first 5–8 harmonics are individually resolvable is widely cited but **unverified** in this session.

---

## 4. Loudness: how saturation and clipping raise perceived loudness, the "louder is better" bias, and evidence-based level matching for A/B (LUFS vs RMS vs peak)

### Takeaway
Saturation and clipping remove peaks while barely changing energy-based loudness. Under a fixed peak ceiling, the processed signal can therefore be played louder, and louder versions tend to be judged better. Fair comparisons must be **loudness-matched**, not peak- or RMS-matched. ITU-R BS.1770 (K-weighted, gated LUFS) is the validated objective baseline (r ≈ 0.98 vs subjective loudness on broadcast material). The ITU test standards then require expert-panel consensus on relative excerpt levels, and Tan et al. matched distorted stimuli with a loudness model. Evidence that sub-0.5 dB mismatches bias judgments is practitioner-level only.

### Cited Findings
- **[ESTABLISHED: ITU-R BS.1770-5 (11/2023)]**
  - **K-weighting:** a stage-1 shelving filter models the head as a rigid sphere; stage 2 is the RLB high-pass.
  - **Gating:** 400-ms blocks with 75 % overlap; an absolute gate at −70 LKFS, then a relative gate 10 dB below the first-pass level.
  - **Validation:** Leq(RLB) vs subjective loudness r = 0.982 (mono). The final measure gave r = 0.979 and 0.985 on two mono datasets and 0.980 on a mono/stereo/multichannel dataset.
  - **Stated uncertainty:** measured loudness is an estimate whose uncertainty depends on listeners, material and listening conditions.
  - **Context:** the annex notes that dynamics processing significantly affects perceived loudness and is used in music to maximize it. — [BS.1770-5 (PDF)](https://www.itu.int/dms_pubrec/itu-r/rec/bs/R-REC-BS.1770-5-202311-I!!PDF-E.pdf)
- **[PAPER: Soulodre 2004, AES 116th Conv., paper 6161; abstract-level]** Ten candidate loudness meters were evaluated against a subjective database collected at five sites. Leq(RLB), a weighted mean square, performed best for mono programme. — [AES listing](https://aes2.org/publications/elibrary-page/?id=12790)
- **[ESTABLISHED: ISO 532-1:2017 (Zwicker loudness, stationary and time-varying)]** Implemented in MOSQITO. The Moore–Glasberg standard ISO 532-2 is cited from memory, **unverified** here. — [MOSQITO docs](https://mosqito.readthedocs.io/en/latest/source/reference/mosqito.sq_metrics.html)
- **[PAPER: Tan et al. 2003]** Precedent for distortion tests: each distorted stimulus was adjusted to about 86.4 phons using the Moore et al. loudness model, including the earphone response. — [Tan et al. 2003](https://convexoptimization.com/TOOLS/Tuan.pdf)
- **[PAPER: Lee & Geddes 2003]** Counter-example: the overall level was set once for comfort and not equalized per stimulus. This is a possible loudness confound when comparing compressive curves. — [Lee & Geddes 2003](https://cdn.shopify.com/s/files/1/0142/2848/8292/files/12465.pdf)
- **[ESTABLISHED: ITU-R BS.1116-3 and BS.1534-3]**
  - **Relative levels:** the loudness of each excerpt is adjusted subjectively by a panel of skilled listeners, who reach consensus on relative levels and on the absolute reproduction level.
  - **Loudspeaker calibration:** each channel is set to 78 ± 0.25 dBA (slow) at the −18 dBFS alignment level.
  - **Headphone calibration:** set to equal loudness with the reference loudspeaker field.
  - **Listener-adjusted levels:** if listeners change the level, this must be reported. — [BS.1116-3 (PDF)](https://www.itu.int/dms_pubrec/itu-r/rec/bs/R-REC-BS.1116-3-201502-I!!PDF-E.pdf); [BS.1534-3 (PDF)](https://www.itu.int/dms_pubrec/itu-r/rec/bs/R-REC-BS.1534-3-201510-I!!PDF-E.pdf)
- **[PAPER (review): Ronan, Sazdov & Ward 2014, ICMC|SMC]**
  - The loudness-war rationale rests on identical material played louder being perceived as better. The authors argue that preference follows musical content, while sound-quality judgments are biased by loudness, which is why loudness is strictly controlled in perceptual tests.
  - **[LORE]** The claim that expert listeners perceive more spaciousness and depth at level differences as small as **0.2 dB** is attributed to mastering engineer Bob Katz, as cited in Vickers (AES 129th, 2010). It is a practitioner report, not a controlled result. — [Ronan et al. 2014 (PDF)](https://speech.di.uoa.gr/ICMC-SMC-2014/images/VOL_2/0920.pdf)
- **[PAPER: Wagenaars, Houtsma & van Lieshout 1986, JAES 34(1/2):10–18; via Ronan et al.]** Compressed music was moderately preferred **only under noisy conditions**; perceived quality fell as compression increased. — [cited in Ronan et al. 2014](https://speech.di.uoa.gr/ICMC-SMC-2014/images/VOL_2/0920.pdf)
- **[PAPER: Vickers 2011, JAES 59(5):346–351; via Ronan et al.]** Listeners' purchase choices were more sensitive to musical content than to loudness; louder, hypercompressed records did not demonstrably sell better. — [cited in Ronan et al. 2014](https://speech.di.uoa.gr/ICMC-SMC-2014/images/VOL_2/0920.pdf)
- **[PAPER: Hjortkjær & Walther-Hansen 2014, JAES 62(1/2):37–41; abstract-level]** Comparing originals with more-compressed remasters showed no evidence of an effect on preference or perceived depth cues. Compression had little perceptual effect beyond increased loudness, plus clipping at high compression levels. A forum critique notes that other processing in the remasters was not controlled. — [DTU listing](https://orbit.dtu.dk/en/publications/perceptual-effects-of-dynamic-range-compression-in-popular-music-/)

### Inferences
- **[ESTABLISHED, by construction]** LUFS is a K-weighted mean-square measure, so clipping or saturating peaks changes it little while the true peak drops. At a fixed output ceiling, make-up gain then raises loudness. This is the mechanism by which saturation "sounds better" in unmatched A/B.
- **Which measure to match:**
  1. **Peak matching** systematically favours the more clipped version: it gets more loudness at the same peak.
  2. **Unweighted RMS** ignores frequency weighting. It under-counts added high-frequency harmonics (exciters), which K-weighting's high shelf boosts, and over-counts sub-bass.
  3. **BS.1770 LUFS** is the validated default.
  4. **A loudness model** (ISO 532-1 time-varying, or Moore–Glasberg as in Tan) is useful for validation on spectra that differ strongly.

  **[HYPOTHESIS, ranked by the cited evidence]**
- **[HYPOTHESIS]** Matching tolerance:
  - No standard gives a between-stimulus dB tolerance; the standards use panel consensus. The closest figure, ±0.25 dB, is for absolute calibration.
  - A conservative engineering target is |ΔL| ≤ 0.1 LU (≤0.25 LU maximum), followed by an expert-panel check, as BS.1116/1534 prescribe.
  - The 0.2 dB "audible quality change" claim should be treated as lore and tested inside ZYGOTE's own panel (see Implications).

### Gaps
- No controlled study was found that quantifies preference bias as a function of sub-1 dB level mismatch.
- The JND for level was not re-verified (unverified).
- BS.1770 accuracy on heavily distorted, spectrally altered material is not documented in the standard's validation sets.
- ISO 532-2/-3 details were not verified.

---

## 5. Transients and punch: attack perception, clipping of transients, and published punch metrics

### Takeaway
A published, validated **punch** metric exists: Fenton & Lee (JAES 2019). It separates the transient component, measures onset time and octave-band content, and combines them with regression weights fitted to listening tests (r = 0.849 with perceived punch on music). Crest factor and peak-to-loudness ratio (PLR) are simpler but cruder proxies. Clipping and saturation act first on transients. Separating transient and steady-state paths is an established strategy in harmonic-generation systems.

### Cited Findings
- **[PAPER: Fenton & Lee 2019, "A perceptual model of 'punch' based on weighted transient loudness", JAES 67(6):429–439, DOI 10.17743/jaes.2019.0017; abstract-level]**
  - **Model:** separates the signal's transient component and measures onset time and octave-band frequency content. The weights were derived from listening tests with noise bursts, and the punch score is a regression-weighted sum.
  - **Validation:** against pairwise-comparison tests on varied music, the best variant (PM95) reached Pearson r = 0.849 and Spearman ρ = 0.833 (p < 0.01), outperforming the other computational models compared. — [Univ. Huddersfield listing](https://pure.hud.ac.uk/en/publications/a-perceptual-model-of-punch-based-on-weighted-transient-loudness/)
- **[PAPER: Fenton, Lee & Wakefield 2016, AES 141st Conv.; abstract-level]** Evaluated the punch model on music against objective measures including crest factor and peak-to-loudness ratio. — [Huddersfield listing](https://pure.hud.ac.uk/en/publications/evaluation-of-a-perceptually-based-model-of-punch-with-music-mate/)
- **[PAPER: Moliner, Rämö & Välimäki 2020]**
  - Phase-vocoder harmonic generation works well on steady tones but performs poorly on transients because of frame-based temporal smearing.
  - Nonlinear devices (NLDs) suit transients but create IMD on tonal material.
  - A median-filter soft separation into transient, tonal and noise parts (Fitzgerald-style) enabled hybrid processing that scored best in a MUSHRA test.
  - A band-pass filter after the NLD was used to control the sharpness of the generated harmonics. — [Moliner et al. 2020 (PDF)](https://acris.aalto.fi/ws/portalfiles/portal/51973173/Eloi2020_Virtual_bass_DAFx2020.pdf)
- **[PAPER: Hjortkjær & Walther-Hansen 2014; abstract-level]** Perceptual effects of commercial compression appeared mainly as loudness, plus clipping artefacts at high compression levels. — [DTU listing](https://orbit.dtu.dk/en/publications/perceptual-effects-of-dynamic-range-compression-in-popular-music-/)
- **[VENDOR DOC: Sound On Sound 1995]** Aphex-type exciters add a small amount of processed sidechain signal, described as reinforcing and emphasizing transient detail without much added level. — [SOS](https://www.soundonsound.com/techniques/how-enhancers-work)

### Inferences
- **[ESTABLISHED, by construction]** Symmetric or asymmetric clipping and saturation reduce the peak relative to energy. Crest factor and PLR (true peak minus integrated loudness) therefore fall, and the onset's peak "edge" is shortened. Whether *perceived* punch rises (through loudness) or falls (through lost onset contrast) depends on how much the transient's loudness, not its peak, changes. That is exactly what Fenton & Lee's weighted transient-loudness model measures. **[HYPOTHESIS for the direction]**
- **[HYPOTHESIS]** Practical punch-preservation metrics:
  - **ΔPLR and Δcrest factor** per 3-s window: cheap but crude.
  - **Transient-loudness ratio:** the K-weighted energy of the separated transient component in the first tens of milliseconds after detected onsets, per octave band, processed vs dry, measured at matched integrated loudness. This approximates the inputs of the Fenton & Lee model.

### Gaps
- The Fenton & Lee band weights, onset windows and regression coefficients were not read (paywall).
- No controlled study was found on how clipping or saturation specifically changes perceived punch.
- No study was found on attack-time JNDs for distorted music.

---

## 6. Exciters and harmonic enhancement; psychoacoustic bass enhancement (missing fundamental) and its artefacts

### Takeaway
**HF exciters** (the Aphex type) high-pass a sidechain, generate low-order harmonics above a tunable threshold, and mix a small amount back. Their "presence/brightness" gain is consistent with raised sharpness and centroid and with K-weighted loudness. No peer-reviewed perceptual study of HF exciters was found; descriptions are patents and trade press. **Psychoacoustic bass** is well grounded in residue (virtual) pitch: the dominant harmonics for pitch are about the 3rd–5th for F0 of 100–400 Hz. Its artefacts are intermodulation on tonal and polyphonic content, octave errors from even-only series, and transient smearing in frequency-domain methods.

### Cited Findings
- **[VENDOR DOC: US Patent 4,150,253, "Signal distortion circuit and method of use", K. A. Knoppel, assigned to Aphex Systems]** High-pass filter means feed "harmonic creator" means, which create low-order harmonics above a preselected frequency threshold. The full claims text was not read (Google Patents returned 503). — [Google Patents](https://patents.google.com/patent/US4150253A)
- **[VENDOR DOC: Sound On Sound, Paul White, Feb 1995]** Mechanisms of three enhancer types:
  - **Aphex:** most of the signal passes unchanged; a high-passed sidechain gets phase shift and synthesized harmonics, and a small amount is mixed back. The high-pass prevents low-frequency "muddy" products.
  - **BBE-type:** adds **no** harmonics but delays bands: below 150 Hz by about 2.5 ms, 150–1200 Hz by about 0.5 ms; above 1200 Hz there is dynamic level control.
  - **Dynamic-EQ enhancers:** cannot synthesize missing harmonics.
  - **Caution:** overuse gives a harsh, fatiguing sound and aggravates sibilance. — [SOS](https://www.soundonsound.com/techniques/how-enhancers-work)
- **[VENDOR DOC, secondary]** Trade-press descriptions put the Aphex tune range "usually somewhere between 3 and 8 kHz". A later Aphex patent (US 8,290,169) adds delays so the generated harmonics are not masked by lower frequencies. Both come from search summaries and are **unverified** against the originals. — [Justia: Aphex patents](https://patents.justia.com/assignee/aphex-llc); [SOS enhancers](https://www.soundonsound.com/sound-advice/enhancers)
- **[PAPER: Larsen & Aarts 2002, "Reproducing low-pitched signals through small loudspeakers", JAES 50(3):147–164; abstract-level]** Psychoacoustic phenomena (the missing fundamental) are exploited to extend perceived bass on small loudspeakers. The required nonlinear processing is studied for several implementations. — [TU/e listing](https://research.tue.nl/en/publications/reproducing-low-pitched-signals-through-small-loudspeakers/); [AES listing](https://www.aes.org/e-lib/browse.cfm?elib=11088)
- **[PAPER: Moliner, Rämö & Välimäki 2020]** Literature summary:
  - Larsen & Aarts wrote the first textbook on audio bandwidth extension, analysing NLDs psychoacoustically (title and publisher of the book **not re-verified**).
  - MaxxBass used a feedback multiplier.
  - Gan & Oo (AES 124th, 2008) analysed the harmonic and IMD behaviour of NLDs.
  - Phase-vocoder virtual bass allows precise harmonic weighting but smears transients; hybrids split the transient and steady parts. — [Moliner et al. 2020](https://acris.aalto.fi/ws/portalfiles/portal/51973173/Eloi2020_Virtual_bass_DAFx2020.pdf)
- **[PAPER: Moliner et al. 2020]** MUSHRA results:
  - 18 listeners (web, headphones); 7 were excluded by the BS.1534 post-screening rule, leaving 11.
  - All processed items scored relatively low against the full-band reference.
  - The hybrid scored best. The phase vocoder was close except on jazz, where transient smearing hurt it.
  - Their harmonic weighting used envelope-slope bounds of 10 dB/oct (low) and 3 dB/oct (high). — [Moliner et al. 2020](https://acris.aalto.fi/ws/portalfiles/portal/51973173/Eloi2020_Virtual_bass_DAFx2020.pdf)
- **[PAPER: Oo, Gan & Hawksford 2011; abstract-level]** Rnonlin-based grading of NLDs for virtual bass favoured asymmetric transfer functions with a negative second derivative over 0–1. — [AES listing](https://www.aes.org/e-lib/browse.cfm?elib=16149)
- **[PAPER: Ritsma 1967, JASA; abstract/secondary]** For F0 between 100 and 400 Hz, the 3rd–5th harmonics dominate pitch perception. Later work reports a region that slides with F0 and varies between individuals. — [PubMed 6052077](https://pubmed.ncbi.nlm.nih.gov/6052077/)
- **[PAPER: Tan et al. 2003]** Cites Larsen & Aarts as an example where specific nonlinear processing can increase sound quality, in contrast to the degrading clipping-type distortions they studied. — [Tan et al. 2003](https://convexoptimization.com/TOOLS/Tuan.pdf)

### Inferences
- **[HYPOTHESIS]** A defensible exciter architecture is HPF → NLD → band-pass or low-pass (to control sharpness) → small mix. The perceptual result is predictable from ΔSharpness, ΔCentroid and ΔLUFS. Exciter A/B tests are therefore especially vulnerable to loudness bias, because K-weighting's HF shelf counts the added energy.
- **[HYPOTHESIS]** For a "virtual bass/sub" mode:
  - generate harmonics 2–5 (dominance region 3–5);
  - avoid even-only series unless an octave-up percept is intended;
  - handle tonal content in a way that limits IMD (per-partial or phase-vocoder synthesis) and transients with NLDs, following the hybrid evidence.
- **[HYPOTHESIS]** Delaying or aligning the direct and harmonic paths (as in the later Aphex patent) is a plausible way to reduce masking of the added harmonics, but is unvalidated.

### Gaps
- No peer-reviewed listening study of HF exciters (Aphex type) was found.
- The details of the Larsen & Aarts NLD comparison and of the bandwidth-extension book were not read.
- MaxxBass evaluation papers were not retrieved.

---

## 7. Listening-test methodology appropriate for distortion processors (BS.1116, BS.1534/MUSHRA, ABX, level alignment, listeners and trials, programme material)

### Takeaway
**BS.1116-3** suits small impairments and transparency claims; **BS.1534-3 (MUSHRA)** suits intermediate quality; **ABX** answers binary detection; **attribute and preference scaling** is needed for creative distortion, where the unprocessed reference is not "ideal".

| | BS.1116-3 | BS.1534-3 (MUSHRA) |
|---|---|---|
| **Use** | small impairments, transparency claims | intermediate quality |
| **Format** | double-blind triple-stimulus with hidden reference; continuous 5-grade impairment scale | hidden reference plus 3.5 kHz and 7 kHz low-pass anchors; continuous 0–100 quality scale |
| **Listeners** | about 20 often sufficient | no more than 20 often sufficient |
| **Material** | critical material, 10–25 s excerpts | loops of about 10–12 s, ≤12 signals per trial |
| **Screening** | post-screening | post-screening |

Distortion tests also need loudness alignment (panel consensus, ideally with BS.1770 or a loudness model first), strict control of context effects (scale use shifts with the stimulus range), and adequate statistical power (small-N ABX tests miss real differences).

### Cited Findings
- **[ESTABLISHED: ITU-R BS.1116-3 (02/2015)]**
  - **Method:** double-blind triple-stimulus with hidden reference ("A" is the known reference; the hidden reference and the object are randomly assigned to "B" and "C"), graded on the continuous five-grade impairment scale (BS.1284). Any difference must be graded as an impairment.
  - **Panel size:** data from 20 subjects are often sufficient under tight control; more are needed if systems are near-transparent or control is loose. Expert listeners, pre- and post-screening, and group familiarization or training are required.
  - **Programme:** only **critical material** that stresses the systems, sought explicitly for each test. A "null" result is valid only if experimental insensitivity is ruled out.
  - **Excerpts:** a reasonable number is about 1.5 × the number of systems (minimum 5); typically 10–25 s each.
  - **Levels:** relative excerpt loudness is set by a panel of skilled subjects. Calibration is 78 ± 0.25 dBA per loudspeaker at −18 dBFS alignment; headphone levels are matched for loudness to that field; listener-adjusted levels must be reported. — [BS.1116-3 (PDF)](https://www.itu.int/dms_pubrec/itu-r/rec/bs/R-REC-BS.1116-3-201502-I!!PDF-E.pdf)
- **[ESTABLISHED: ITU-R BS.1534-3 (10/2015), MUSHRA]**
  - **Trial format:** a hidden reference plus a low anchor (3.5 kHz low-pass) and a mid anchor (7 kHz low-pass); non-standard anchors should resemble the systems' artefacts; at most 12 signals per trial.
  - **Excerpts:** sequences of about 10 s, preferably ≤12 s; loops of at least 500 ms with 5-ms raised-cosine envelopes.
  - **Panel size:** data from no more than 20 assessors are often sufficient.
  - **Post-screening:** exclude assessors who rate the hidden reference below 90 on more than 15 % of items, or the mid anchor above 90 on more than 15 % of items. If more than 25 % of assessors rate the mid anchor above 90 on an item, do not exclude anyone on that item.
  - **Levels:** relative loudness of excerpts is adjusted by consensus of skilled assessors. — [BS.1534-3 (PDF)](https://www.itu.int/dms_pubrec/itu-r/rec/bs/R-REC-BS.1534-3-201510-I!!PDF-E.pdf)
- **[PAPER: Moliner et al. 2020]** Post-screening attrition in practice: an unsupervised web and headphone MUSHRA lost 7 of 18 listeners (39 %) to the hidden-reference rule. — [Moliner et al. 2020](https://acris.aalto.fi/ws/portalfiles/portal/51973173/Eloi2020_Virtual_bass_DAFx2020.pdf)
- **[PAPER: Tan et al. 2003]**
  - **Panel size:** with 10 screened listeners and a clear task, group means were very stable (session-to-session r = 0.985–0.988).
  - **Context effect:** band-passed but undistorted stimuli scored 7.94 (speech) and 7.22 (music) in Experiment 3, whereas similar high-pass filtering scored 2.1 and 2.2 in the authors' earlier linear-distortion study. Listeners re-calibrate the scale to the range of stimuli presented.
  - **Playback chain:** its distortion was verified to be far below the test distortions. — [Tan et al. 2003](https://convexoptimization.com/TOOLS/Tuan.pdf)
- **[PAPER: Lee & Geddes 2003]** Adaptive repetition: at least 3 repetitions, extended up to 5 when the within-listener SD exceeded 1. A 7-point impairment scale with "better than reference" was allowed. — [Lee & Geddes 2003](https://cdn.shopify.com/s/files/1/0142/2848/8292/files/12465.pdf)
- **[PAPER: Leventhal 1986, "Type 1 and Type 2 errors in the statistical analysis of listening tests", JAES 34(6):437–453; abstract-level]** Small-N listening tests analysed at α = 0.05 carry a large risk of missing real audible differences (Type II error); the paper tables both risks. A 1987 exchange with Clark (co-developer of the ABX comparator) and others followed (JAES 35:567–572). — [AES listing](https://secure.aes.org/forum/pubs/journal/?elib=5265); [Stereophile summary of the debate](https://stereophile.com/content/highs-lows-double-blind-testing-page-5)
- **[ESTABLISHED — exact one-tailed binomial, computed for these notes]** ABX criteria and power (pc = a listener's true probability of a correct answer):

  | Trials | Criterion | α | Power at pc = 0.7 | Power at pc = 0.8 |
  |---|---|---|---|---|
  | 10 | ≥9 correct | 0.011 | 0.15 | 0.38 |
  | 16 | ≥12 correct | 0.038 | 0.45 | 0.80 |
  | 20 | ≥15 correct | 0.021 | 0.42 | 0.80 |
  | 32 | ≥22 correct | 0.025 | 0.64 | 0.96 |
  | 40 | ≥26 correct | 0.040 | 0.81 | 0.99 |

  Computed with the Python standard library (`math.comb`).

### Inferences
- **[HYPOTHESIS]** Choosing the method for a distortion plugin:
  1. **Transparency claims** ("clean" modes, oversampling or anti-aliasing quality, bypass null): ABX (≥32 trials per listener for useful power) or BS.1116 hidden-reference tests with ≥20 screened experts.
  2. **Artefact grading** (aliasing, IMD between algorithm variants): MUSHRA with artefact-resembling anchors, e.g. a non-oversampled hard clipper, plus the standard anchors.
  3. **Character and preference** of creative settings: paired comparisons or multi-stimulus attribute scales (warmth, brightness, harshness, roughness, density, punch, overall preference), **without** assuming the dry signal is the 100-point ideal.
- **[HYPOTHESIS]** Because preference is sensitive to loudness, every condition should be loudness-matched (BS.1770, then panel trim), and residual loudness bias should be measured with deliberate level-offset control conditions (see Implications).

### Gaps
- Clark's original ABX paper (often cited as JAES 1982) was **not verified**.
- No standard gives a numeric between-stimulus loudness tolerance for ABX/MUSHRA.
- No published listening-test protocol specific to *creative* distortion (as opposed to impairment) was found.

---

## Implications for ZYGOTE DISTORT (concrete, measurable design targets)

### Takeaway
ZYGOTE should govern its four engines with **measured perceptual quantities**, not THD or parity folklore:
- a masking- and loudness-weighted "harmonic energy budget" that separates harmonic from inharmonic (IMD and aliasing) energy;
- curvature-placement rules for static curves (Gm);
- real-time roughness and sharpness guards for harshness;
- strict BS.1770 loudness-matched bypass and A/B;
- transient-loudness (punch) preservation metrics;
- a staged listening-test protocol whose results calibrate every threshold, since most thresholds below are **[HYPOTHESIS]** until ZYGOTE's own panel data exist.

### Cited Findings
Evidence anchors from Sections 1–7:
- **THD/IMD** were non-predictive, while Gm and multitone DS were predictive. — [Lee & Geddes 2003](https://cdn.shopify.com/s/files/1/0142/2848/8292/files/12465.pdf); [Tan et al. 2003](https://convexoptimization.com/TOOLS/Tuan.pdf)
- **Band confinement:** post-filtering that confines distortion products raises quality ratings. — [Tan et al. 2003](https://convexoptimization.com/TOOLS/Tuan.pdf)
- **Roughness:** 20–300 Hz envelope rates, maximal near 70 Hz; 1 asper calibration; 0.2-asper prominence for ITT noise. — [ECMA-418-2](https://ecma-international.org/wp-content/uploads/ECMA-418-2_4th_edition_june_2025.pdf)
- **Loudness:** LUFS validated at r ≈ 0.98; panel-consensus loudness alignment in BS.1116/1534. — [BS.1770-5](https://www.itu.int/dms_pubrec/itu-r/rec/bs/R-REC-BS.1770-5-202311-I!!PDF-E.pdf); [BS.1116-3](https://www.itu.int/dms_pubrec/itu-r/rec/bs/R-REC-BS.1116-3-201502-I!!PDF-E.pdf); [BS.1534-3](https://www.itu.int/dms_pubrec/itu-r/rec/bs/R-REC-BS.1534-3-201510-I!!PDF-E.pdf)
- **Punch:** the weighted transient-loudness model (r = 0.849). — [Fenton & Lee 2019](https://pure.hud.ac.uk/en/publications/a-perceptual-model-of-punch-based-on-weighted-transient-loudness/)
- **Hybrid processing:** transient and tonal separation for harmonic generation. — [Moliner et al. 2020](https://acris.aalto.fi/ws/portalfiles/portal/51973173/Eloi2020_Virtual_bass_DAFx2020.pdf)
- **Metric choice:** PEAQ (neural-network version) saturates on low-quality signals; HAAQI handled clipping up to 70 %. — [Kates & Arehart 2016](https://pmc.ncbi.nlm.nih.gov/articles/PMC4849486)

### Inferences (design targets; all numeric targets are [HYPOTHESIS] unless tied to a cited standard)

**A. Harmonic energy budget (HEB), computed per analysis frame (about 30 ms, mirroring Tan's DS frames; 10 ms hop; control-rate, not audio-rate)**
1. **Residual extraction.** Remove the linear part, r = y − ĥ∗x, where ĥ is a short least-squares (or coherence-based) per-band linear fit covering gain, EQ and delay. Only nonlinear products remain.
2. **Decomposition.** Split r into a *harmonic* part (energy near k·F0 of tracked partials of x), an *inharmonic* part (IMD, plus aliasing estimated against an oversampled reference path in test builds), and a noise-like remainder.
3. **Three reported weightings:**
   - **W-mask (audibility):** a per-critical-band distortion-to-mask ratio, DMR_b = E_r,b / M_b, where M_b comes from the spreading-function excitation of the linear part. This implements "products close to primaries are masked" and Tan's observation that low-level products are irrelevant.
   - **W-loud (loudness cost):** HEB_LU = L_K(y) − L_K(y − r), with L_K the BS.1770 K-weighted loudness.
   - **W-annoy (prior):** inharmonic energy counts more than harmonic energy (Tan's statement on IMD). An optional "vintage n²/4" order weighting is offered as a **[LORE]**-labelled, user-selectable lens, not as truth.
4. **Initial targets to calibrate in listening tests:**
   - **SATURATOR "transparent density" presets:** DMR ≤ 0 dB in ≥90 % of band-frames, and an inharmonic share ≤ a calibrated limit.
   - **EXCITER:** ΔLUFS ≈ 0 after auto-gain, with ΔSharpness bounded (see C).
   - **DISTORTION/DRIVER:** meters only, with no hard limits.
5. **Architecture.** Multiband and pre/post-filtered topologies are the primary tool for keeping inharmonic IMD and low-band harmonic spread in budget, since band confinement raised ratings in Tan Exp. 2. Report "harmonic vs inharmonic ratio" so the UI can explain why drive is being reduced on dense chords.

**B. Static transfer-curve rules (DRIVER/SATURATOR curves)**
1. **Compute Gm offline** for every curve at nominal drive (input normalized to the curve's full-scale range). Targets: Gm < 1 for "clean/transparent" modes and Gm < 3 for "subtle" modes (Lee & Geddes thresholds, valid only for their test conditions). Creative modes have no target. Verify the formula against AES paper 5890 before relying on it.
2. **Keep curves C²-smooth and linear around zero.** Put curvature near the peaks. Forbid dead zones or slope kinks near zero in non-creative modes. Evidence: soft clipping ≪ hard clipping (Tan); a 0.1 %-THD dead zone rated "annoying" (Lee & Geddes).
3. **Offer drive expressed as "% of time in the non-linear region"**, measured on the actual input, as Tan parameterized it. This should be a more perceptually consistent control across programme levels than dB of gain.
4. **Asymmetry or bias options** must include a DC blocker after the nonlinearity. They should be flagged as raising low-level curvature for one polarity. The UI copy must not claim "even = warm".

**C. Real-time harshness and roughness guard**
1. **ΔRoughness** (wet minus dry, at matched loudness): a lightweight Daniel & Weber or ECMA-418-2-style model (critical-band filterbank; envelope modulation weighted 20–300 Hz with peak near 70 Hz; calibrated so a 1 kHz, 60 dB, 70 Hz, 100 % AM tone = 1 asper).
   - Use ECMA's 0.2 asper only as an initial reference for "prominent" *added* roughness; music needs its own calibration.
   - A cheap tonal-material proxy is Sethares pairwise dissonance over the top-N spectral peaks, used to detect IMD-induced roughness on chords.
2. **ΔSharpness** (DIN 45692, acum) and **ΔCentroid**, restricted to about 1–6 kHz specific loudness for the harshness index H = a·ΔS + b·ΔR. The weights a and b are to be fitted from the attribute-rating test in F.
3. **Explainable actions.** When H exceeds a user threshold, apply band-limited drive reduction or post-NLD low-pass/de-harsh dynamic EQ, and show the cause (e.g. "ΔS +0.3 acum in 2–6 kHz → −2 dB drive, band 3"). Run the analysis at control rate to keep CPU low.
4. **Separate low-band descriptor.** Standard sharpness ignores low-frequency envelope changes (Marui & Martens). "Warmth" and "body" meters need their own descriptor (relative low/low-mid loudness, centroid), labelled experimental.

**D. Loudness-matched bypass and A/B**
1. **Compensation.** Use BS.1770 K-weighted loudness: integrated (gated) over the audition loop for A/B, short-term (3 s) for continuous auto-gain, with slow smoothing and bounds. Apply the gain to the wet path and display ΔLU.
2. **Match tolerance:** target |ΔL| ≤ 0.1 LU, maximum 0.25 LU. This is a design choice; the standards' ±0.25 dB applies to absolute calibration, and the 0.2 dB perceptual claim is **[LORE]** pending ZYGOTE's own test.
3. **Never peak- or RMS-match by default.** Peak matching rewards clipping; RMS under-weights exciter HF. Offer ISO 532-1 time-varying loudness as a validation option for spectrally extreme settings.
4. **Switching:** sample-aligned and latency-compensated, with short raised-cosine crossfades (BS.1534-3 uses 5-ms envelopes on loops). Freeze auto-gain while toggling. Display ΔPLR alongside ΔLU, so users see that "louder" came from crest-factor reduction.

**E. Transient-preservation metrics**
1. **ΔPLR** (true peak minus integrated loudness) and **Δcrest factor** per 3-s window.
2. **Transient-loudness ratio (TLR):** split transient and steady parts (median-filter HPSS soft masks, as in Moliner et al.), then take the K-weighted energy of the transient part in the first ~50 ms after each onset, per octave band, processed vs dry, at matched integrated loudness. This is a proxy for Fenton & Lee's inputs and should be validated against their published model or tool.
3. **Target for "transient-safe" modes:** TLR ≥ −1 dB, while PLR reduction comes mostly from the steady part. Calibrate in F.
4. **Architecture option:** route transient and sustain components to different family settings (e.g. saturate sustain, pass or excite transients), mirroring the hybrid virtual-bass evidence.

**F. Listening-test protocol (to calibrate A–E and to validate presets)**
1. **Stage 0, objective screening:** Gm (static curves); a DS-style 10-tone multitone (50 Hz–15 kHz, RMS = programme level); HEB/DMR; ΔR; ΔS; ΔPLR; TLR. Confirm the playback chain's distortion is far below the test distortion (Tan verified ≥70 dB down).
2. **Stage 1, pilot:** about 10 listeners, to select **critical** items (BS.1116 §6) and check scale use. Candidate items:
   - solo voice with sibilants;
   - piano or acoustic guitar with major/minor thirds (exposes IMD and roughness);
   - DI bass with sustained low notes (low-band harmonics spread upward, as in Tan Exp. 2);
   - drum loop (transients, punch);
   - dense full mix (masking);
   - power chords vs triads through distortion.

   Sine and multitone signals are for diagnostics only.
3. **Stage 2, detection and transparency:** ABX with ≥32 trials per listener (criterion ≥22/32, α = 0.025, power 0.64–0.96 for pc = 0.7–0.8), or BS.1116 hidden-reference tests with ≥20 post-screened expert listeners.
4. **Stage 3, artefact grading:** MUSHRA (BS.1534-3) with hidden reference, standard anchors plus an artefact-matched anchor, ≤12 stimuli per trial, 10–12 s loops, and the post-screening rules. Expect about 40 % attrition for unsupervised web runs, so recruit accordingly.
5. **Stage 4, character and preference:** loudness-matched multi-stimulus or paired comparisons, rating warmth, brightness, harshness, roughness, density, punch and overall preference separately. Regress the ratings on ΔS, ΔR, ΔCentroid, HEB components, ΔPLR and TLR to fit the guard weights (C2) and confirm the meters.
   - Include **deliberate level-offset controls** (the same stimulus at, e.g., +0.2 and +0.5 dB) to measure ZYGOTE's residual loudness bias directly and to test the 0.2 dB lore.
6. **Logistics:**
   - loudness matched (BS.1770 ≤0.1 LU, then panel trim); fixed absolute level set by panel consensus (BS.1116: 78 ± 0.25 dBA per loudspeaker at −18 dBFS; headphones matched for loudness);
   - randomized blind labels; training on the full stimulus range;
   - keep the stimulus range constant across sessions (Tan's context effect);
   - report means with 95 % CIs and mixed-effects models, plus listener-level ABX scores and power.

**G. Claims policy for UI, manual and presets (evidence vs folklore)**

| Claim | Status | Basis |
|---|---|---|
| "THD measures how distorted it sounds" | **Contradicted** | THD r = −0.42, n.s. (Lee & Geddes); multitone DS and Gm work better |
| "Soft clipping sounds cleaner than hard clipping" | **Supported** | Tan et al. 2003 |
| "Low-level (crossover/dead-zone) nonlinearity is worse than peak curvature" | **Supported** | Lee & Geddes (Gm); magnitude-dependent per Tan |
| "Inharmonic IMD/aliasing degrades more than harmonics" | **Supported for clipping-type distortion** | Tan et al. 2003 statement; mechanism via masking and roughness |
| "Even harmonics = warm, odd = harsh" | **[LORE]** | Hamm 1973 descriptors, informal listening; no controlled parity study found |
| "Exciters add presence via HF harmonics" | **[VENDOR DOC]**, mechanism plausible (ΔSharpness/ΔLUFS) | Patent, trade press; no peer-reviewed perceptual test found |
| "Louder sounds better" | **Supported as a bias to control** | Standards' loudness alignment; 0.2 dB figure is **[LORE]** |
| "Virtual bass works via missing fundamental" | **Supported** | Residue pitch, dominance of 3rd–5th harmonics; artefacts: IMD, octave error, smearing |

### Gaps
- Every numeric guard threshold (DMR, H, TLR, ΔS) needs calibration with ZYGOTE's own Stage 4 data. No published music-specific thresholds were found for roughness or sharpness *increases* caused by processing.
- Gm's exact formula and its behaviour on dynamic (memory) nonlinearities and multiband chains are unverified.
- BS.1770's accuracy on heavily distorted or excited spectra is undocumented. Validate against ISO 532-1 and panel matches.
- No validated metrics exist for "warmth" or "density". These meters must ship labelled experimental until panel regressions support them.
- An independent replication of Rnonlin performance was reported but not verified. HAAQI is a candidate offline objective metric for heavy clipping, but it is hearing-aid oriented and intrusive (needs a reference), so it is unsuitable for real-time control.
