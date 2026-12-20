# Multiband crossovers, equalizer filter design, stereo/mid-side processing and loudness measurement for ZYGOTE DISTORT

Scope: implementation-grade notes (C++, no external DSP library) for a 1–8 band crossover with selectable slopes and phase behaviour, pre/post parametric EQ, 10/15/31-band graphic EQ, dynamic EQ, M/S and stereo processing with correlation metering, and ITU-R BS.1770 loudness and true-peak metering for level-matched A/B.

Label legend: [ESTABLISHED] textbook or provable fact (where marked "derived/computed here", the result was derived or numerically checked by this researcher; method stated so it can be reproduced in unit tests); [PAPER: …] peer-reviewed or conference paper; [STANDARD] ITU/EBU/IEC/ISO document; [VENDOR DOC] manufacturer or tool documentation, or an open-source implementation; [HYPOTHESIS] reasoned design inference not yet validated; [LORE] forum or practice knowledge without formal validation.

Numerical checks in this file were run with NumPy in double precision (and float32 where stated). Frequency responses were evaluated on a 20,000-point log grid from 5 Hz to 23.9 kHz at fs = 48 kHz, using the RBJ/BLT formulas quoted below.

---

## 1. Multiband crossovers: Linkwitz-Riley sums, all-pass compensation in N-band trees, Butterworth and linear-phase alternatives, measurable criteria

### Takeaway
A Linkwitz-Riley (LR) crossover of order 2n is a squared n-th-order Butterworth pair. Its two outputs are −6.02 dB at fc and in phase, and their sum is an exact all-pass: LR4 sums to a 2nd-order all-pass with Q = 1/√2 at fc, and LR8 sums to a 4th-order all-pass. When n is odd (LR2, LR6), one output must be polarity-inverted. In a multiband tree, every band must also be passed through the all-pass equivalent of each crossover it did not go through. Without that compensation the summed response dips: computed here, −3.6 dB for an LR4 3-band split at 500 Hz/1 kHz and −2.4 dB for a 7-crossover cascade. Linear-phase FIR complementary crossovers reconstruct exactly to a pure delay. The price is latency (tens of milliseconds for low crossover frequencies) and pre-ringing.

### Cited Findings
**Linkwitz-Riley basics**
- [PAPER: Linkwitz 1976, via Cecchi et al. 2023] Linkwitz proposed cascading two identical Butterworth filters to form even-order LP/HP crossover filters and credited Riley with the idea, hence "Linkwitz-Riley" or "squared Butterworth". The listed properties are a flat on-axis sum and minimal LP/HP phase difference, but the sum is not linear-phase. Original: S. H. Linkwitz, "Active Crossover Networks for Noncoincident Drivers," *J. Audio Eng. Soc.* 24(1):2–8, Feb. 1976. — [Cecchi et al., "Crossover Networks: A Review," JAES 71(9):526–551, 2023, open access](https://iris.univpm.it/bitstream/11566/322173/3/Crossover_networks_a_review.pdf) (DOI 10.17743/jaes.2022.0100)
- [VENDOR DOC: Linkwitz Lab website] The outputs are 6 dB down at the crossover frequency. LR2 outputs are "180 degrees out of phase at all frequencies", so one driver must be polarity-reversed. LR4 outputs are "360 degrees offset", i.e. in phase. Section Q values: LR2 = 0.5; LR4 = 0.71, 0.71; LR6 = 0.5, 1.0, 1.0; LR8 = 0.54, 1.34, 0.54, 1.34. Slopes: 12/24/36/48/60 dB/oct for LR2–LR10. Orders above LR4 are judged "probably not useful" for loudspeakers because of a growing group-delay peak around f0. — [linkwitzlab.com/filters.htm](https://www.linkwitzlab.com/filters.htm)

**Requirements and complementarity (Cecchi et al. 2023)**
- [PAPER: Cecchi et al. 2023] Four crossover requirements, stated for loudspeakers:
  - (I) flat combined on-axis magnitude within ±1.5 dB;
  - (II) steepness of at least −12 dB/oct;
  - (III) symmetric polar response;
  - (IV) sufficiently linear phase: about 2 ms group-delay deviation tolerated at mid frequencies, about 3 ms at 500 Hz and about 5 ms at 250 Hz.

  Implementation cost and latency must also be considered. — [Cecchi et al. 2023](https://iris.univpm.it/bitstream/11566/322173/3/Crossover_networks_a_review.pdf)
- [PAPER: Cecchi et al. 2023] Definitions:
  - all-pass complementary: |H_L + H_H| = 1;
  - power complementary: |H_L|² + |H_H|² = 1;
  - magnitude complementary: |H_L| + |H_H| = 1.

  Filters with the same phase at all frequencies (as in LR) are all-pass and magnitude complementary. Filters that are all-pass and power complementary are in quadrature, which raises the polar peak by 3 dB and tilts it (Linkwitz's analysis). — [Cecchi et al. 2023](https://iris.univpm.it/bitstream/11566/322173/3/Crossover_networks_a_review.pdf)

**Multiway trees**
- [PAPER: Cecchi et al. 2023] Extending the parallel two-way structure to three or more ways is "nontrivial". An all-pass overall response may not be obtained, especially when crossover frequencies are close. The usual solution is a tree of cascaded two-way splits. In a tree the high band is H_1,HP·H_SYNC, where the synchronization filter H_SYNC is an all-pass, or in the simplest case a copy of the second crossover's high-pass. Without it a notch appears around the upper crossover; their example uses LR8 at 500 Hz/3 kHz, fs = 48 kHz. — [Cecchi et al. 2023](https://iris.univpm.it/bitstream/11566/322173/3/Crossover_networks_a_review.pdf)
- [PAPER: D'Appolito 1987/1984, via Cecchi et al. 2023] D'Appolito extended LR to multiway all-pass crossovers using a binary tree of Butterworth-based two-way crossovers plus synchronization filters as phase compensators. Under certain conditions the synchronization filters can be removed and a subtractive structure used. J. A. D'Appolito, "Active Realization of Multiway All-Pass Crossover Systems," *JAES* 35(4):239–245, Apr. 1987; also AES 76th Conv., paper 2125, 1984. — [Cecchi et al. 2023](https://iris.univpm.it/bitstream/11566/322173/3/Crossover_networks_a_review.pdf)
- [LORE] Forum practice agrees: with three or more bands, the lower bands must be filtered with the same all-pass response as the upper branch. — [KVR Audio forum thread](https://www.kvraudio.com/forum/viewtopic.php?p=3985874) (search-result summary)

**Butterworth and other alternatives**
- [PAPER: Cecchi et al. 2023, citing Thiele 1975] A Butterworth filter is −3.01 dB at fc. Even-order Butterworth crossovers show a 3 dB bump at fc in the sum. Odd-order Butterworth crossovers can sum flat with smooth group delay (Thiele) but have an asymmetric polar response. A. N. Thiele, "Optimum Passive Loudspeaker Dividing Networks," *Proc. IREE Australia* 36(7):220–224, 1975. — [Cecchi et al. 2023](https://iris.univpm.it/bitstream/11566/322173/3/Crossover_networks_a_review.pdf)
- [PAPER: Lipshitz & Vanderkooy 1983, via Cecchi et al. 2023]
  - A subtractive HP (input minus LP) has a low roll-off rate. Adding a time delay gives a class of linear-phase, high-slope crossovers.
  - A later "in-phase" variant replaces the delay with an all-pass; LR is a particular case of it.
  - S. P. Lipshitz and J. Vanderkooy, "A Family of Linear-Phase Crossover Networks of High Slope Derived by Time Delay," *JAES* 31(1/2):2–20, Feb. 1983.

  — [Cecchi et al. 2023](https://iris.univpm.it/bitstream/11566/322173/3/Crossover_networks_a_review.pdf)
- [PAPER: Reviriego et al. 1998, via Cecchi et al. 2023] An all-pass-decomposition crossover with G(z) = [A0(z) + A1(z)]/2 and A0(z) = z^−N. It beats LR8 on complexity and peak group-delay deviation, at the cost of a wider transition band. It generalizes to multiway. P. Reviriego, J. Parera, R. Garcia, "Linear-Phase Crossover Design Using Digital IIR Filters," *JAES* 46(5):406–411, 1998. — [Cecchi et al. 2023](https://iris.univpm.it/bitstream/11566/322173/3/Crossover_networks_a_review.pdf)

**Linear-phase FIR crossovers**
- [PAPER: Cecchi et al. 2023] FIR complementary (subtractive) structure: H_H(z) = z^(−N/2) − H_L(z), with H_L a symmetric even-order low-pass. The sum is exactly z^(−N/2): flat magnitude, linear phase. Cascading an IIR Butterworth with its time-reversed, truncated version also gives linear phase, but with "very long latency" if truncation error is kept small. FIR impulse responses rise slowly when the specification is strict and the order very high, which "may cause an undesired pre-ringing effect". — [Cecchi et al. 2023](https://iris.univpm.it/bitstream/11566/322173/3/Crossover_networks_a_review.pdf)
- [PAPER: Palestini et al., as tabulated in Cecchi et al. 2023, Table 3] Four-way crossovers at 44.1 kHz with similar stop-band attenuation: FIR orders ≈ 5,000 / 1,700 / 400 for transition bands 60–100 / 250–350 / 2,800–3,200 Hz. A hybrid structure (IIR for the low bands, FIR for the high bands) reduces delay. The latency column in the extracted text read about 81 ms (FIR) against about 37 ms (hybrid), but the column alignment was garbled in extraction, so treat that mapping as unverified. — [Cecchi et al. 2023](https://iris.univpm.it/bitstream/11566/322173/3/Crossover_networks_a_review.pdf)

**Perceptual thresholds**
- [PAPER: Korhola & Karjalainen 2009, via Cecchi et al. 2023] Magnitude-error JNDs are about 1 dB. Phase distortion is more audible on headphones and with impulsive sounds. In most cases no degradation was perceived with LR filters up to order 8 or with FIR filters up to order 600. H. Korhola, M. Karjalainen, "Perceptual Study and Auditory Analysis on Digital Crossover Filters," *JAES* 57(6):413–429, 2009. — [Cecchi et al. 2023](https://iris.univpm.it/bitstream/11566/322173/3/Crossover_networks_a_review.pdf)
- [PAPER: Møller et al. 2007; Liski et al. 2021, via Cecchi et al. 2023] The JND of group-delay deviation is 1.6 ms (Møller et al., "On the Audibility of All-Pass Phase in Electroacoustical Transfer Functions," *JAES* 55(3):113–134, 2007). Deviations as small as 0.6 ms may be audible between 500 Hz and 4 kHz for synthetic clicks (Liski, Mäkivirta, Välimäki, "Audibility of Group-Delay Equalization," *IEEE/ACM TASLP* 29:2189–2201, 2021). — [Cecchi et al. 2023](https://iris.univpm.it/bitstream/11566/322173/3/Crossover_networks_a_review.pdf)

**Multiband processing context**
- [PAPER: Cecchi et al. 2023] Multiband compressors and band-split effects need a flat overall magnitude when processing is deactivated. Cited multiband-effects work:
  - P. Fernández-Cid, F. J. Casajús-Quirós, "Multiband Approach to Digital Audio FX," *Proc. IEEE ICME* 2000, vol. 3, pp. 1747–1750;
  - A. Serrano, "Multiband Distortion Pedal," *Proc. 22nd ICA*, paper 488, 2016.

  — [Cecchi et al. 2023](https://iris.univpm.it/bitstream/11566/322173/3/Crossover_networks_a_review.pdf)
- [PAPER: Vickers 2010] Multiband compressors "create unwanted magnitude peaks at the band boundaries" for a swept sine. Their frequency response also "continually changes", which may shift long-term spectral balance. The proposed remedy is slow spectral-balance compensation. E. Vickers, AES 129th Conv., paper 8211, 2010. — [AES E-Library abstract](https://www.aes.org/e-lib/browse.cfm?elib=15633) (abstract via search summary)
- [PAPER: Cecchi et al. 2023, Table 4] Per-output-sample cost: parallel LR IIR needs 3N_I additions and 2N_I multiplications. Wilson's subtractive FIR needs (M−1)(N_F+1) of each. Their conclusion recommends "an all-pass-filter–based Linkwitz-Riley crossover network" when a computationally efficient minimum-phase solution is wanted. — [Cecchi et al. 2023](https://iris.univpm.it/bitstream/11566/322173/3/Crossover_networks_a_review.pdf)

**Derivations and numerical checks (this researcher)**
- [ESTABLISHED — derived here] Why LR sums are all-pass. For Butterworth B_n, |B_n(jω)|² = 1 + ω^(2n), so B_n(s)·B_n(−s) = 1 + (−1)^n·s^(2n). With LP_2n = 1/B_n² and HP_2n = s^(2n)/B_n²:
  - n even (LR4, LR8): LP + HP = B_n(−s)/B_n(s), an all-pass.
  - n odd (LR2, LR6): LP − HP = B_n(−s)/B_n(s), so one output must be inverted.

  The bilinear transform is an algebraic substitution, so the identity holds exactly for the digital BLT filters. Hence the digital LR4 sum equals the RBJ all-pass biquad with Q = 1/√2 at fc, and the LR8 sum equals the product of RBJ all-passes with Q = 0.5412 and 1.3066.
- [ESTABLISHED — computed here] Numerical confirmation at fs = 48 kHz, fc = 1 kHz:

  | Check | Result |
  |---|---|
  | LR4 sum, max deviation from 0 dB | 3.6e−13 dB |
  | LR4 sum vs RBJ all-pass (Q = 0.7071), max \|difference\| | 3.9e−14 |
  | LR8 sum, max deviation from 0 dB | 6.2e−13 dB |
  | Each LR4 output at fc | −6.021 dB |
  | LR2 LP + HP | notch (−89 dB at the grid point nearest fc) |
  | LR2 LP − HP, max deviation | 3e−14 dB |
  | Butterworth-2 LP + HP at fc | notch |
  | Butterworth-2 LP − HP | +3.01 dB bump |
- [ESTABLISHED — derived and computed here] Group delay of the all-pass sum.
  - A 2nd-order all-pass with ω0 and Q has τ(0) = 2/(Q·ω0) and τ(ω0) = 4Q/ω0. These are equal for Q = 1/√2.
  - LR4 sum: 4.50 ms at fc = 100 Hz, 0.45 ms at 1 kHz.
  - LR8 sum: τ(0) = 8.32 ms at 100 Hz, 0.83 ms at 1 kHz.
  - LR2 sum (first-order all-pass, τ(0) = 2/ω0): 3.18 ms at 100 Hz.
  - Cascaded all-passes add their group delays. An 8-band LR4 tree with crossovers at 60, 150, 400, 1k, 2.5k, 6k, 12k Hz has a total low-frequency group delay of 12.4 ms.
- [ESTABLISHED — computed here] Need for compensation, LR4 3-band tree with low = LP1, mid = HP1·LP2, high = HP1·HP2:

  | Crossovers | Uncompensated minimum of sum | With all-pass AP(f2) on the low band |
  |---|---|---|
  | 200 Hz / 2 kHz | −0.11 dB | flat to 6e−12 dB |
  | 500 Hz / 1 kHz | −3.56 dB | flat to 1e−12 dB |
  | 300 / 600 Hz | −3.57 dB | flat |

  An 8-band cascade (crossovers above) with no compensation dips to −2.39 dB.
- [ESTABLISHED — computed here] Two compensation layouts, both flat to about 1e−10 dB:
  - cascade tree with per-band compensation: (N−1)(N−2)/2 all-passes, i.e. 21 for N = 8;
  - balanced binary tree with branch-level compensation: 10 all-passes for N = 8.
- [ESTABLISHED — computed here] A subtractive LR4 high-pass, HP4 = AP(fc, Q = 1/√2) − LP4, equals the direct HP4 to 4e−14. This saves one biquad per split.
- [ESTABLISHED — computed here] Precision. LR4 sum flatness, impulse-response test, 32,768 samples:

  | Precision | Structure | fc = 60 Hz | fc = 1 kHz |
  |---|---|---|---|
  | double | DF2T biquad | 4e−11 dB | 6e−14 dB |
  | double | Simper SVF | 3e−13 dB | 3e−14 dB |
  | float32 | DF2T biquad | 1.6e−3 dB | 6.8e−5 dB |
  | float32 | Simper SVF | 2.3e−4 dB | 2.6e−6 dB |
- [ESTABLISHED — derived here] First-order (6 dB/oct) splits are exactly complementary: LP1 + HP1 = 1/(1+s) + s/(1+s) = 1. Any tree built from them reconstructs the input exactly, with zero latency and no compensation.
- [ESTABLISHED: Kaiser window estimate, computed here] The length of a linear-phase FIR with stop-band attenuation A (dB) and transition width Δω (rad/sample) is about N ≈ (A − 8)/(2.285·Δω) (J. F. Kaiser, "Nonrecursive digital filter design using the I0-sinh window function," *Proc. IEEE ISCAS* 1974, pp. 20–23; bibliographic details not re-verified online). At A = 80 dB and fs = 48 kHz:

  | Transition width | FIR order | Latency (N/2 samples) |
  |---|---|---|
  | 40 Hz | ≈ 6,000 | ≈ 62.7 ms |
  | 100 Hz | ≈ 2,400 | ≈ 25 ms |
  | 400 Hz | ≈ 600 | ≈ 6.3 ms |

  This is consistent with the Palestini/Cecchi figures above.

### Inferences
- For an effect plugin the polar-response requirement (III) does not apply. The criteria that matter are:
  - neutral-sum flatness and phase;
  - band steepness, which limits how much of a neighbouring band enters each nonlinearity and so limits cross-band intermodulation;
  - latency;
  - transient smearing, through group delay and pre-ringing;
  - CPU.
- In a 3-band or larger LR tree, the compensation all-passes on the lower bands sit well above those bands' passbands. There, the all-pass phase is close to linear (group delay ≈ τ(0)), so it acts almost like a pure delay. Inserting compensation before the per-band nonlinearity therefore changes the band waveform very little, mostly time-aligning it. [HYPOTHESIS: verify by measuring band crest factor before and after compensation.]
- LR2 and LR6 need an inverted band. If the inverted band feeds an asymmetric nonlinearity, its even harmonics change sign compared with processing the non-inverted band. Process every band in positive polarity and apply the sign at the summing node. [HYPOTHESIS, derived from the odd/even symmetry of waveshapers.]
- If each band is oversampled for its nonlinearity, every band must use the same up/down-sampling filters, or delay-compensate to the same total latency and phase. Otherwise the neutral sum is no longer all-pass. [HYPOTHESIS, derived: a common LTI factor in all bands factors out of the sum; differing factors do not.]
- A balanced binary tree with branch-level compensation is the cheapest exact minimum-phase layout found here: 10 instead of 21 compensation all-passes at N = 8.

### Gaps
- No DAFx/AES paper devoted specifically to all-pass phase compensation in multiband effects (as opposed to loudspeakers) was retrieved. Patents describing it (US 4,412,100; US 7,711,510) appeared in search results but were not read.
- Traore et al., "Compensation of Crossover Region Overshoot in Multiband Compression" (AES 136th Conv., e-Brief 139, 2014) was found only as a citation.
- Quantitative audibility of FIR pre-ringing for band-split distortion (as opposed to loudspeaker crossovers) was not found.
- The Palestini latency figures need checking against the original paper.

---

## 2. Equalizer filters: RBJ biquads, cramping near Nyquist and fixes, TPT/SVF and modulation safety, tilt, resonant and higher-order slopes

### Takeaway
The RBJ cookbook (W3C Note, 2021) gives closed-form BLT biquads for every EQ shape needed. The BLT compresses the frequency axis near Nyquist ("cramping"): bells narrow and become asymmetric, low-pass/high-pass slopes steepen, and shelves are forced to unity at Nyquist. Closed-form fixes exist:
- Orfanidis's prescribed Nyquist gain (peaking EQ);
- Vicanek's matched biquads (impulse-invariant poles plus magnitude-matched zeros, designed for fast modulation);
- Massberg (matched low-pass);
- oversampling.

For anything modulated (dynamic EQ, automation, adaptive control), the trapezoidal-integrated SVF (Simper/Zavalishin TPT) is the robust choice. Its time-varying stability has been proven.

### Cited Findings
**RBJ cookbook**
- [VENDOR DOC: W3C Working Group Note "Audio EQ Cookbook", 8 June 2021, ed. R. Toy, adapted from R. Bristow-Johnson] Definitions:
  - A = 10^(dBgain/40) (peaking and shelving only); ω0 = 2π·f0/Fs; α = sin ω0/(2Q);
  - in bandwidth form, α = sin ω0 · sinh((ln 2/2)·BW·ω0/sin ω0), with BW in octaves;
  - in shelf-slope form, α = (sin ω0/2)·√((A + 1/A)(1/S − 1) + 2).
  - Digital Q–BW relation: 1/Q = 2·sinh((ln 2/2)·BW·ω0/sin ω0). The ω0/sin ω0 factor is the BLT bandwidth correction.
  — [w3.org/TR/audio-eq-cookbook](https://www.w3.org/TR/audio-eq-cookbook/)
- [VENDOR DOC: W3C cookbook] Coefficients, with H(z) = (b0 + b1 z⁻¹ + b2 z⁻²)/(a0 + a1 z⁻¹ + a2 z⁻²), normalised by a0:
  ```
  LPF:   b = [(1−cosω0)/2, 1−cosω0, (1−cosω0)/2]       a = [1+α, −2cosω0, 1−α]
  HPF:   b = [(1+cosω0)/2, −(1+cosω0), (1+cosω0)/2]    a = [1+α, −2cosω0, 1−α]
  BPF (0 dB peak):   b = [α, 0, −α]                    a = [1+α, −2cosω0, 1−α]
  Notch: b = [1, −2cosω0, 1]                           a = [1+α, −2cosω0, 1−α]
  APF:   b = [1−α, −2cosω0, 1+α]                       a = [1+α, −2cosω0, 1−α]
  Peak:  b = [1+αA, −2cosω0, 1−αA]                     a = [1+α/A, −2cosω0, 1−α/A]
  LowShelf:  b0 = A((A+1)−(A−1)cosω0+2√Aα)  b1 = 2A((A−1)−(A+1)cosω0)  b2 = A((A+1)−(A−1)cosω0−2√Aα)
             a0 = (A+1)+(A−1)cosω0+2√Aα     a1 = −2((A−1)+(A+1)cosω0)  a2 = (A+1)+(A−1)cosω0−2√Aα
  HighShelf: b0 = A((A+1)+(A−1)cosω0+2√Aα)  b1 = −2A((A−1)+(A+1)cosω0) b2 = A((A+1)+(A−1)cosω0−2√Aα)
             a0 = (A+1)−(A−1)cosω0+2√Aα     a1 = 2((A−1)−(A+1)cosω0)   a2 = (A+1)−(A−1)cosω0−2√Aα
  ```
  — [W3C cookbook](https://www.w3.org/TR/audio-eq-cookbook/)
- [VENDOR DOC: W3C cookbook] For the peaking EQ, BW is measured between the midpoint (dBgain/2) gain frequencies. A·Q is the "classic EE Q". An N dB boost followed by an N dB cut with the same Q and f0/Fs gives a precisely flat "wire". The page does not discuss cramping. — [W3C cookbook](https://www.w3.org/TR/audio-eq-cookbook/)

**Cramping and its fixes**
- [PAPER/NOTE: Vicanek 2016] BLT warping towards Nyquist makes a resonant low-pass fall off more steeply than its nominal 12 dB/oct and narrows the resonant peak. Similar effects affect the other types. Oversampling fixes this "at a high CPU cost". — [M. Vicanek, "Matched Second Order Digital Filters," 14 Feb 2016](https://www.vicanek.de/articles/BiquadFits.pdf)
- [PAPER/NOTE: Vicanek 2016] Matched design, with u_n = b0 x_n + b1 x_{n−1} + b2 x_{n−2} − a1 u_{n−1} − a2 u_{n−2}. Let ω0 be in rad/sample and q = 1/(2Q).
  ```
  Poles (impulse invariance):
    a1 = −2·e^(−qω0)·cos(√(1−q²)·ω0)   if q ≤ 1
    a1 = −2·e^(−qω0)·cosh(√(q²−1)·ω0)  if q > 1
    a2 = e^(−2qω0)
  Magnitude form:
    |H|² = (B0φ0 + B1φ1 + B2φ2)/(A0φ0 + A1φ1 + A2φ2)
    φ0 = 1 − sin²(ω/2),  φ1 = sin²(ω/2),  φ2 = 4φ0φ1
    A0 = (1+a1+a2)²,  A1 = (1−a1+a2)²,  A2 = −4a2
    B0 = (b0+b1+b2)², B1 = (b0−b1+b2)², B2 = −4b0b2
  Minimum-phase numerator from B's:
    W = ½(√B0 + √B1);  b0 = ½(W + √(W² + B2));  b1 = ½(√B0 − √B1);  b2 = −B2/(4b0)
  Low-pass (b2 = 0, unity at DC, |H(ω0)| = Q):
    B0 = A0;  R1 = (A0φ0 + A1φ1 + A2φ2)·Q²  [φ at ω0];  B1 = (R1 − B0φ0)/φ1
    b0 = ½(√B0 + √B1);  b1 = √B0 − b0
  High-pass (double zero at DC, |H(ω0)| = Q):
    b0 = √(A0φ0 + A1φ1 + A2φ2)·Q/(4φ1);  b1 = −2b0;  b2 = b0
  Band-pass (unity peak at ω0):
    R1 = A0φ0 + A1φ1 + A2φ2;  R2 = −A0 + A1 + 4(φ0−φ1)A2
    B2 = (R1 − R2φ1)/(4φ1²);  B1 = R2 + 4(φ1−φ0)B2
    b1 = −½√B1;  b0 = ½(√(B2 + b1²) − b1);  b2 = −b0 − b1
  Peaking EQ (prototype (ω0² + sω0√G/Q + s²)/(ω0² + sω0/(√G·Q) + s²), unity DC, |H(ω0)| = G, extremum at ω0):
    B0 = A0;  R1 = (A0φ0 + A1φ1 + A2φ2)G²;  R2 = (−A0 + A1 + 4(φ0−φ1)A2)G²
    B2 = (R1 − R2φ1 − B0)/(4φ1²);  B1 = R2 + B0 + 4(φ1−φ0)B2;  then numerator from B's (above)
  ```
  The matched LP and HP "require double precision". The "even simpler fits" (match at DC and Nyquist, less sensitive numerically) use f0 = ω0/π:
  ```
  LP: r0 = 1+a1+a2;  r1 = (1−a1+a2)·f0²/√((1−f0²)² + f0²/Q²);  b0 = (r0+r1)/2, b1 = r0−b0, b2 = 0
  HP: r1 = (1−a1+a2)/√((1−f0²)² + f0²/Q²);  b0 = r1/4, b1 = −2b0, b2 = b0
  BP: r0 = (1+a1+a2)/(π f0 Q);  r1 = (1−a1+a2)(f0/Q)/√((1−f0²)² + f0²/Q²);
      b1 = −r1/2, b0 = (r0−b1)/2, b2 = −b0−b1
  ```
  Vicanek states that closed-form matched coefficients are "suitable for modulation where fast coefficients updating is needed". — [Vicanek 2016](https://www.vicanek.de/articles/BiquadFits.pdf)
- [PAPER: Orfanidis 1997, as reproduced in Vicanek 2016 eqs. 13–16] Peaking EQ with prescribed Nyquist gain G1. Inputs: ω0, Δω, DC gain G0, Nyquist gain G1, peak gain G, band-edge gain GB.
  ```
  Ω0 = tan(ω0/2)
  W² = √((G²−G1²)/(G²−G0²)) · Ω0²
  ΔΩ = (1 + √((GB²−G0²)/(GB²−G1²)) · W²) · tan(Δω/2)
  C = ΔΩ²·|GB²−G1²| − 2W²·(|GB²−G0G1| − √((GB²−G0²)(GB²−G1²)))
  D = 2W²·(|G²−G0G1| − √((G²−G0²)(G²−G1²)))
  A = √((C+D)/|G²−GB²|),   B = √((G²C + GB²D)/|G²−GB²|)
  b0 = (G1 + G0W² + B)/(1+W²+A)   b1 = −2(G1 − G0W²)/(1+W²+A)   b2 = (G1 + G0W² − B)/(1+W²+A)
  a1 = −2(1 − W²)/(1+W²+A)        a2 = (1 + W² − A)/(1+W²+A)
  ```
  The square roots require G0 < G1 < GB < G for a boost (reversed for a cut). In practice the centre must sit at least half a bandwidth below Nyquist: f0 < (1 − 1/(2Q))·f_Ny. Vicanek's simplification takes G0 = 1, Δω = ω0/Q, GB = √G. Original: S. J. Orfanidis, "Digital Parametric Equalizer Design With Prescribed Nyquist-Frequency Gain," *JAES* 45(6):444–455, June 1997. — [Vicanek 2016](https://www.vicanek.de/articles/BiquadFits.pdf)
  The ΔΩ line was reconstructed from garbled PDF text. The bracketing used here is the one that reduces to the standard BLT result ΔΩ = (1 + Ω0²)·tan(Δω/2) when G1 = G0; check it against Orfanidis 1997 before relying on it (see Gaps).
- [PAPER: Välimäki & Reiss 2016] Orfanidis's peak/notch design does not force unity gain at Nyquist; it matches the analog EQ's gain there. This reduces asymmetry at high centre frequencies. Remedies for BLT warping:
  - oversampling, which adds latency and needs anti-aliasing filters;
  - numerical optimisation, which is costly and usually off-line;
  - analog-matched closed-form designs that allow the crossover frequency above Nyquist.

  High-order shelving: Holters & Zölzer (Butterworth shelving) and Orfanidis (high-order designs). The Regalia–Mitra all-pass-based structure suits digital shelving and parametric EQs (P. A. Regalia, S. K. Mitra, "Tunable digital frequency response equalization filters," *IEEE TASSP* 35(1):118–120, 1987; citation verified via [Välimäki & Rämö 2019 references](https://acris.aalto.fi/ws/portalfiles/portal/40860405/V_lim_ki_Neurally_Controlle_Graphic_Equalizer.08809819_1.pdf)). — [V. Välimäki, J. D. Reiss, "All About Audio Equalization: Solutions and Frontiers," *Appl. Sci.* 6(5):129, 2016](https://www.mdpi.com/2076-3417/6/5/129)
- [PAPER: Massberg 2011, via Vicanek 2016] Analog-matched magnitude low-pass. Massberg starts from a shelving prototype and matches the prototype's gain at Nyquist, g1 = 1/√((1 − (π/ω0)²)² + (π/(Qω0))²). M. Massberg, "Digital Low-Pass Filter Design with Analog-Matched Magnitude Response," AES 131st Conv., 2011. — [Vicanek 2016](https://www.vicanek.de/articles/BiquadFits.pdf)

**SVF and modulation safety**
- [VENDOR DOC: Simper/Cytomic technical paper, 2013, updated 2016, with formulas confirmed against an implementation stated to be taken almost literally from it]
  ```
  g = tan(π fc/fs);  k = 1/Q;  a1 = 1/(1 + g(g+k));  a2 = g·a1;  a3 = g·a2
  per sample:  v3 = v0 − ic2eq;  v1 = a1·ic1eq + a2·v3;  v2 = ic2eq + a2·ic1eq + a3·v3
               ic1eq = 2v1 − ic1eq;  ic2eq = 2v2 − ic2eq;   out = m0·v0 + m1·v1 + m2·v2
  LP (0,0,1)  BP (0,1,0)  HP (1,−k,−1)  Notch (1,−k,0)  Peak (1,−k,−2)  AllPass (1,−2k,0)
  Bell:       A = 10^(dB/40), k = 1/(Q·A):       (1, k(A²−1), 0)
  Low shelf:  g = tan(π fc/fs)/√A,  k = 1/Q:     (1, k(A−1), A²−1)
  High shelf: g = tan(π fc/fs)·√A,  k = 1/Q:     (A², k(1−A)A, 1−A²)
  ```
  The paper's bell prototype is H(s) = (s² + kA·s + 1)/(s² + (k/A)·s + 1). m0, m1, m2 scale the input, band-pass and low-pass outputs. The shelves move the cutoff by ÷√A (low shelf) or ×√A (high shelf) so the half-gain frequency stays fixed. The paper says the filter remains "stable and smooth even with audio rate modulation", but aliasing results if the modulation sidebands exceed Nyquist. Note: the open-source gist uses m1 = k for band-pass (RBJ-style unity peak), where the paper gives 1. — [Simper, SvfLinearTrapOptimised2.pdf](https://cytomic.com/files/dsp/SvfLinearTrapOptimised2.pdf); [hollance gist](https://gist.github.com/hollance/2891d89c57adc71d9560bcf0e1e55c4b)
- [PAPER: Wishnick, DAFx-14] Surveys time-varying digital filters for music. Proposes the state-variable filter with "a novel proof of its stable time-varying behavior". Finds a class of speech-coding time-varying techniques unsuitable for music. A. Wishnick, "Time-Varying Filters for Musical Applications," Proc. DAFx-14, Erlangen, 2014. — [DAFx archive](https://dafx.de/paper-archive/details/yfd4LbdXr2Cywsqxfby8ug) (abstract via search summary; the site timed out on direct fetch)
- [VENDOR DOC/BOOK: Zavalishin] *The Art of VA Filter Design*, rev. 2.1.0 (28 Oct 2018), built around the TPT (zero-delay-feedback) method, with a state-variable-filter chapter. — [native-instruments.com PDF](https://www.native-instruments.com/fileadmin/ni_media/downloads/pdf/VAFilterDesign_2.1.0.pdf) (existence and revision via search summary)

**Higher-order slopes**
- [VENDOR DOC: EarLevel Engineering, N. Redmon, 29 Sep 2016] A Butterworth of order n is a cascade of biquads, plus one first-order section for odd n. For a pole at angle θ, Q = 1/(2cos θ), with pole spacing π/n. Listed values: n = 2: 0.7071; n = 3: 1.0 (+ one-pole); n = 4: 0.541196, 1.306563. — [earlevel.com](https://www.earlevel.com/main/2016/09/29/cascading-filters/)
- [ESTABLISHED — computed here from that formula] Butterworth biquad Q values:

  | Order | Section Q values |
  |---|---|
  | 2 | 0.7071 |
  | 3 | 1.0 + first-order section |
  | 4 | 0.5412, 1.3066 |
  | 5 | 0.6180, 1.6180 + first-order section |
  | 6 | 0.5176, 0.7071, 1.9319 |
  | 8 | 0.5098, 0.6013, 0.9000, 2.5629 |

  Even n: Q_k = 1/(2cos((2k−1)π/(2n))). Odd n: Q_k = 1/(2cos(kπ/n)). An LR_2n filter uses each section twice.

**Tilt**
- [PAPER/NOTE: J. O. Smith III & H. F. Smith] Constant-slope "spectral tilt" filters use real, alternating poles and zeros, exponentially spaced (uniform on a log axis). Sliding the zero array relative to the pole array sets the slope dynamically without changing the spacing. Accuracy improves with denser pairs and a wider span. A FAUST `spectral_tilt(N, f0, bw, alpha)` exists. — [CCRMA spectral tilt summary](https://ccrma.stanford.edu/~jos/spectilt/Summary_Results.html); [arXiv 1606.06154](https://arxiv.org/pdf/1606.06154) (via search summary)

**Resonant filters**
- [PAPER/NOTE: Vicanek 2016] For the analog 2nd-order low-pass/high-pass prototypes, the magnitude at the cutoff equals Q. This is the matching target used in the matched designs, so high-Q RBJ/SVF low-pass and high-pass sections are the resonant filters. — [Vicanek 2016](https://www.vicanek.de/articles/BiquadFits.pdf)

### Inferences
- [ESTABLISHED — derived here] First-order shelves and tilt, analog, with midpoint gain √G at ω_c, consistent with the qualitative definition in Välimäki & Reiss 2016:
  ```
  H_LS(s) = (s + ω_c√G)/(s + ω_c/√G)        (G at DC, 1 at HF)
  H_HS(s) = G/H_LS(s)                        (1 at DC, G at HF)
  Pivot tilt of T dB (−T/2 at DC, +T/2 at HF, 0 dB at pivot ω_p), with G = 10^(T/20):
  H_tilt(s) = √G·(s + ω_p/√G)/(s + ω_p√G)
  ```
  Digitise with the prewarped BLT, Ω = tan(ω_p/2), s → (1 − z⁻¹)/(1 + z⁻¹). The pivot tilt is the classic "tilt EQ". A constant dB/oct tilt across the whole band needs the Smith spectral-tilt cascade.
- Recommended split:
  - static bells: Vicanek matched peaking EQ, or Orfanidis, wherever f0 > ~fs/8 or the bell is wide;
  - plain RBJ: acceptable at low f0;
  - all automatable or dynamic bands: Simper SVF, with the bell coefficients of Section 4;
  - processing inside an oversampled block reduces cramping naturally.

  [HYPOTHESIS: thresholds to be set by measured error against the analog prototype.]
- Direct-form biquads with per-sample coefficient interpolation are widely reported to produce transients or instability under fast modulation. The SVF has a proof of time-varying stability (Wishnick). [LORE for the direct-form claim; see Gaps.]

### Gaps
- Orfanidis's original paper was not accessed. The formulas above come from Vicanek's reproduction. The exact paper formula for G1 (the analog gain at Nyquist) is unverified. A safe implementation sets G1 = |H_analog(jπ)|, with ω in rad/sample, from the chosen prototype.
- Laroche, "On the stability of time-varying recursive filters" (JAES, 2007) is often cited for direct-form instability; not verified in this session.
- The text of Simper's PDF code listing could not be extracted (Mathematica fonts). The formulas rely on an open-source reproduction plus the paper's prose. Check them against the PDF rendered in a viewer.
- Holters & Zölzer high-order shelving formulas were not retrieved.

---

## 3. Graphic equalizers: ISO 266 / IEC 61260 band centres, band interaction, accurate cascade designs

### Takeaway
Use IEC 61260-1 base-10 band centres, f_m = 1000·10^(3x/(10b)) Hz for 1/b-octave bands, labelled with the ISO 266 nominal values. A naive cascade of constant-Q peaking filters overshoots by several dB because adjacent bands interact. The accurate cascade graphic equalizer (ACGE) fixes this with one second-order modified-Orfanidis peaking filter per band plus least-squares gain optimisation through an interaction matrix:
- octave: band bandwidth 1.5·ω_c, edge gain 0.3 of the peak dB gain, 17 dB prototype, one iteration, error within ±1 dB;
- third-octave (symmetric-filter variant): c = 0.38, 11 dB prototype, 0.81 dB maximum error over ±12 dB random settings.

### Cited Findings
**Band centres**
- [STANDARD via secondary implementation: IEC 61260-1:2014] f_r = 1000 Hz, octave ratio G = 10^(3/10). Exact mid-band frequency: f_m = f_r·G^(x/b) for odd b, and f_m = f_r·G^((2x+1)/(2b)) for even b. Band edges: f_1 = f_m·G^(−1/(2b)), f_2 = f_m·G^(+1/(2b)).
  - Nominal octave centres: 31.5, 63, 125, 250, 500, 1000, 2000, 4000, 8000, 16000 Hz.
  - Nominal third-octave centres, 25 Hz–20 kHz: 25, 31.5, 40, 50, 63, 80, 100, 125, 160, 200, 250, 315, 400, 500, 630, 800, 1000, 1250, 1600, 2000, 2500, 3150, 4000, 5000, 6300, 8000, 10000, 12500, 16000, 20000 Hz.

  — [acoustic-toolbox IEC 61260-1:2014 module docs](https://acoustic-toolbox.readthedocs.io/en/latest/standards/iec_61260_1_2014/) (secondary; the IEC preview was not read)
- [STANDARD citation] "Acoustics—Preferred Frequencies," ISO 266:1997, cited as the source of octave centre frequencies in Välimäki & Rämö 2019. — [Välimäki & Rämö 2019](https://acris.aalto.fi/ws/portalfiles/portal/40860405/V_lim_ki_Neurally_Controlle_Graphic_Equalizer.08809819_1.pdf)
- [PAPER: Välimäki & Reiss 2016] Octave GEQs usually have 10 bands from ~31 Hz to 16 kHz. Third-octave GEQs usually have 30 bands from 25 Hz to 20 kHz, following ISO. Bands are spaced by ratio R (2 for octave, 2^(1/3) for third-octave), with Q ≈ √R/(R−1): 1.41 for octave and 4.32 for third-octave. — [Välimäki & Reiss 2016](https://www.mdpi.com/2076-3417/6/5/129)
- [VENDOR DOC, via search summary] 15-band units use 2/3-octave ISO spacing from 25 Hz to 16 kHz: Ashly MQX-2150 architect spec, Nady GEQ-215 ("Constant Q"), Behringer FBQ1502 retail listings. One Behringer spec sheet says 20 Hz–16 kHz, an outlier. — search results ([Behringer FBQ1502 listing](https://www.fullcompass.com/prod/505728-behringer-fbq1502hd-dual-channel-15-band-graphic-eq), [Nady GEQ-215](https://www.musicarts.com/nady-geq-215-2-channel-15-band-graphic-equalizer-main0004490))
- [ESTABLISHED — computed here] Exact base-10 centres:

  | Bands | Formula | Exact centres (Hz) |
  |---|---|---|
  | Octave (10) | 1000·10^(0.3x), x = −5…4 | 31.62, 63.10, 125.89, 251.19, 501.19, 1000, 1995.26, 3981.07, 7943.28, 15848.93 |
  | 2/3-octave (15) | 1000·10^(0.2x), x = −8…6 | 25.12, 39.81, 63.10, 100, 158.49, 251.19, 398.11, 630.96, 1000, 1584.89, 2511.89, 3981.07, 6309.57, 10000, 15848.93 |
  | Third-octave (31) | 1000·10^(0.1x), x = −17…13 | 19.95 … 19952.62 |

  2/3-octave nominal labels: 25, 40, 63, 100, 160, 250, 400, 630, 1k, 1.6k, 2.5k, 4k, 6.3k, 10k, 16k. Q ≈ √R/(R−1) gives 1.4142 (octave), 2.1449 (2/3-octave) and 4.3185 (third-octave).

**Band interaction and earlier accurate designs**
- [PAPER: Välimäki & Reiss 2016] Changing one command gain affects a wide band, which "complicates the design of accurate graphic equalizers". An uncompensated cascade example overshoots by about 5 dB.
  - Abel & Berners interaction-matrix method: ĥ = B·g, g_opt = B⁻¹·g, with B measured with all filter gains at 10 dB and divided by 10. Example maximum error 0.5 dB at 125 Hz, about 2 dB ripple.
  - Oliver & Jot reduce the ripple by setting G0 to the median command gain.
  - Parallel GEQ of Rämö et al.: fixed poles plus least squares, largest command-point deviation 0.64 dB.

  — [Välimäki & Reiss 2016](https://www.mdpi.com/2076-3417/6/5/129). Citations:
  - J. S. Abel, D. P. Berners, ICMC 2004, pp. 1–4;
  - R. J. Oliver, J.-M. Jot, AES 139th Conv., paper 9406, 2015;
  - J. Rämö, V. Välimäki, B. Bank, *IEEE/ACM TASLP* 22(12):1894–1904, 2014;
  - M. Holters, U. Zölzer, DAFx-06, pp. 37–40.

  (all verified in the [Välimäki & Rämö 2019 reference list](https://acris.aalto.fi/ws/portalfiles/portal/40860405/V_lim_ki_Neurally_Controlle_Graphic_Equalizer.08809819_1.pdf))

**ACGE, octave (Välimäki & Liski 2017, as described in Välimäki & Rämö 2019)**
- [PAPER] Original: V. Välimäki, J. Liski, "Accurate cascade graphic equalizer," *IEEE Signal Process. Lett.* 24(2):176–180, Feb. 2017. Design details as reported in V. Välimäki, J. Rämö, "Neurally Controlled Graphic Equalizer," *IEEE/ACM TASLP* 27(12), Dec. 2019, DOI 10.1109/TASLP.2019.2935809, CC-BY 4.0:
  - One modified-Orfanidis biquad per band, H_m(z) = b0,m·(1 + b1,m z⁻¹ + b2,m z⁻²)/(1 + a1,m z⁻¹ + a2,m z⁻²), with
    ```
    b0,m = (1 + G_m·β_m)/(1 + β_m)
    β_m  = √(|G_B,m² − 1| / |G_m² − G_B,m²|) · tan(B_m/2)   if G_m ≠ 1
    β_m  = tan(B_m/2)                                     if G_m = 1
    b1,m = −2cos(ω_c,m)/(1 + G_m β_m)     b2,m = (1 − G_m β_m)/(1 + G_m β_m)
    a1,m = −2cos(ω_c,m)/(1 + β_m)         a2,m = (1 − β_m)/(1 + β_m)
    G0   = Π b0,m   (pulled out of the sections, saving M−1 multiplies)
    ```
  - Edge gain g_B,m = c·g_m in dB, with c = 0.30, so 30% of each band's dB gain leaks to its neighbours' centres.
  - Bandwidth B_m = 1.5·ω_c,m. At fs = 44.1 kHz the top three bands were corrected to B8 = 1.395·ω_c, B9 = 1.170·ω_c, B10 = 0.760·ω_c because of warping.
  - Centres: base-2 octaves 31.25, 62.5, 125, 250, 500, 1000, 2000, 4000, 8000, 16000 Hz.
  - Interaction matrix: built with every command at a prototype gain of 17 dB; dB responses normalised by the prototype gain; size (2M − 1) × M = 19 × 10, i.e. the centres plus their geometric midpoints (44.19, 88.39, … 11,314 Hz).
  - Solve by least squares (pseudo-inverse), then run one iteration that rebuilds the matrix from the first optimised gains. Goal: error below ±1 dB.

  — [Välimäki & Rämö 2019](https://acris.aalto.fi/ws/portalfiles/portal/40860405/V_lim_ki_Neurally_Controlle_Graphic_Equalizer.08809819_1.pdf)
- [PAPER: Välimäki & Rämö 2019] A 20-neuron network reproduces the ACGE filter gains within ±0.1 dB and about 250× faster, with overall error still below 1 dB. — [same](https://acris.aalto.fi/ws/portalfiles/portal/40860405/V_lim_ki_Neurally_Controlle_Graphic_Equalizer.08809819_1.pdf)

**Third-octave designs**
- [PAPER: Rämö, Liski, Välimäki 2020] Third-octave "SGE3" uses symmetric second-order band filters (Orfanidis-based, unity DC gain, adjustable Nyquist gain):
  - centres 19.69, 24.80, 31.25, … 16,000, 20,160 Hz (31 bands);
  - B_m = (2^(1/3) − 2^(−1/3))·ω_c,m ≈ 0.4662·ω_c,m, reduced near Nyquist;
  - c = 0.38; prototype gain 11 dB; one iteration; 61 × 31 matrix; fs = 44.1 kHz.

  Results on 10,000 random settings within ±12 dB:

  | Design | Max error | Mean max error |
  |---|---|---|
  | SGE3 | 0.81 dB | 0.50 dB |
  | ACGE3 (DAFx-17) | 0.97 dB | 0.53 dB |

  MATLAB timing for SGE3: 534 µs per full update. — [J. Rämö, J. Liski, V. Välimäki, "Third-Octave and Bark Graphic-Equalizer Design with Symmetric Band Filters," *Appl. Sci.* 10(4):1222, 2020](https://www.mdpi.com/2076-3417/10/4/1222); third-octave ACGE: J. Liski, V. Välimäki, "The quest for the best graphic equalizer," DAFx-17, pp. 95–102.

### Inferences
- For 15 bands (2/3-octave), the same neighbour-to-neighbour bandwidth rule gives B_m = (2^(2/3) − 2^(−2/3))·ω_c ≈ 0.957·ω_c, mirroring 1.5·ω_c for octave and 0.4662·ω_c for third-octave. No published c or prototype gain exists for 2/3-octave; tune both by the published protocol (10,000 random ±12 dB settings, error at centres and midpoints) to reach ≤ 1 dB. [HYPOTHESIS]
- A 19 × 10 or 61 × 31 least-squares solve per slider change is negligible at UI or control rate in C++. The neural shortcut is unnecessary, which is consistent with the project rule against unjustified ML.
- The published parameters assume fs = 44.1 kHz. High-band bandwidth corrections must be re-derived for 48, 96 and 192 kHz, or the GEQ can run inside the oversampled domain. [HYPOTHESIS]

### Gaps
- The ACGE target values at the midpoint design frequencies were not stated in the retrieved text; the average of neighbouring command gains is likely. The original SPL paper was not read directly.
- The IEC 61260-1 and ISO 266 texts were not accessed directly; only secondary reproductions were used.

---

## 4. Dynamic EQ: designs and pitfalls

### Takeaway
A dynamic EQ is a parametric band whose gain follows a dynamics curve:
- detection on a band-limited (or external) sidechain;
- a compressor/expander gain computer with threshold, ratio or range, and knee;
- attack/release smoothing in the dB domain;
- a modulation-safe filter structure.

The main pitfalls:
- amplitude/phase modulation sidebands when the gain moves fast, worst at low frequencies;
- bell phase changing with gain;
- a continually changing long-term spectral balance (as shown for multiband compressors);
- instability or zipper noise if the coefficient updates are not modulation-safe.

### Cited Findings
- [PAPER: Välimäki & Reiss 2016] A dynamic equalizer adds threshold, attack and release to an EQ so the curve varies with input level. Wise's General Dynamic Parametric Equalizer gives each band gain, threshold, attack and release, and can act as a conventional EQ, a compressor or a multiband compressor. — [Välimäki & Reiss 2016](https://www.mdpi.com/2076-3417/6/5/129)
- [PAPER: Wise 2007/2009] D. K. Wise, "The Concept, Design, and Implementation of a General Dynamic Parametric Equalizer," AES 123rd Conv., paper 7171, Oct 2007; also *JAES* 57(1/2):16–28, 2009. Dynamics are designed to operate with the building blocks of a parametric EQ, modifying a stage's boost or cut over time along a dynamics curve. — [AES E-Library](https://aes.org/publications/elibrary-page/?id=14229); [JAES record](https://aes2.org/publications/elibrary-page/?id=14804) (via search summary)
- [VENDOR DOC: FabFilter Pro-Q 4]
  - Detection: a band-limited copy of the input matched to the band's frequency range by default ("Band" triggering). "Free" triggering exposes trigger low-cut and high-cut filters, and an external sidechain is band-limited the same way.
  - Dynamic range: −30 to +30 dB, positive for expansion and negative for compression; available on bell, shelf and flat-tilt bands.
  - Auto mode: the threshold tracks the band-limited trigger level, and attack/release are program-dependent; a soft knee is used internally.
  - In linear-phase mode attack/release behave slightly differently, and dynamics are unavailable at the highest resolutions.

  — [fabfilter.com/help/pro-q/using/dynamic-eq](https://www.fabfilter.com/help/pro-q/using/dynamic-eq)
- [VENDOR DOC: MathWorks Audio Toolbox, citing Zölzer 2008 and Giannoulis et al. 2012] Soft-knee compressor static curve, threshold T, ratio R, knee width W, in dB:
  ```
  x_sc = x                                  if x < T − W/2
  x_sc = x + (1/R − 1)(x − T + W/2)²/(2W)   if |x − T| ≤ W/2
  x_sc = T + (x − T)/R                      if x > T + W/2
  g_c = x_sc − x
  ```
  Smoothing on the dB gain: g_s[n] = α_A·g_s[n−1] + (1−α_A)·g_c[n] if g_c[n] ≤ g_s[n−1], else α_R in place of α_A. With α = exp(−ln 9/(Fs·T_A or R)), attack and release are 10%→90% times. Make-up gain is applied after smoothing. (The fraction bars were lost in extraction; the 10–90% definition is quoted.) — [mathworks.com dynamic-range-control](https://www.mathworks.com/help/audio/ug/dynamic-range-control.html)
- [PAPER citation] D. Giannoulis, M. Massberg, J. D. Reiss, "Digital Dynamic Range Compressor Design—A Tutorial and Analysis," *JAES* 60(6):399–408, June 2012. — [AES E-Library](https://www.aes.org/e-lib/browse.cfm?elib=16354) (the full text was not accessible here: the QMUL copy returned 404)
- [PAPER: Vickers 2010] Multiband compressors produce magnitude peaks at band boundaries for a swept sine and a continually changing frequency response that may shift long-term spectral balance. The proposed fix is slow spectral-balance compensation. — [AES E-Library](https://www.aes.org/e-lib/browse.cfm?elib=15633)
- [PAPER: Wishnick DAFx-14; VENDOR DOC: Simper; NOTE: Vicanek] On modulation:
  - SVF time-varying stability has been proven (Wishnick).
  - The Simper SVF stays stable and smooth under audio-rate modulation, but sidebands above Nyquist alias.
  - Vicanek's matched closed forms target "near sample rate updating".

  — [Wishnick](https://dafx.de/paper-archive/details/yfd4LbdXr2Cywsqxfby8ug), [Simper](https://cytomic.com/files/dsp/SvfLinearTrapOptimised2.pdf), [Vicanek](https://www.vicanek.de/articles/BiquadFits.pdf)

### Inferences
- [ESTABLISHED — derived here] Two band structures behave differently under modulation.
  - (a) SVF bell with gain-dependent k = 1/(Q·A). A gain change also moves the pole damping, so the filter state dynamics change with gain; this is the "proportional-Q" behaviour.
  - (b) "Fixed-filter parallel" form y = x + (A(t)² − 1)·k_0·BP(x), with the BP section's g and k frozen. Only a mixing coefficient moves, so modulation is pure amplitude modulation of the band component. The response is a bell whose peak gain is A², but whose bandwidth at a given dB depends on gain: at the frozen k_0 = 1/Q, k(A²−1) = k_0(A²−1) gives a numerator coefficient k_0·A² while the denominator keeps k_0, so it is not the RBJ constant-midpoint-BW bell.

  Choose (b) for fast dynamics with minimal artefacts and (a) for static or slowly varying accuracy. [HYPOTHESIS for the audible trade-off]
- With gain modulation at rate f_m, a component at f gets sidebands at f ± f_m (AM theory). Very short attack (a few ms) on bands below ~200 Hz therefore modulates within a few signal periods, which is audible as distortion. Tie the minimum attack to the band centre, e.g. a few periods of f_c, or use lookahead. [HYPOTHESIS: thresholds to validate in listening tests]
- Smooth in the log (dB) domain, as in MathWorks and Giannoulis, and derive detection from the same band shape as the processed band (FabFilter default). Freeze dynamic gain when the input is below an absolute floor to avoid noise-floor pumping. [VENDOR DOC-based design choice]

### Gaps
- The Giannoulis et al. 2012 full text (detector topology recommendations, feed-forward vs feedback, stereo linking) was not accessed. Only the citation and vendor reproductions were.
- No peer-reviewed quantitative study of dynamic-EQ modulation artefacts (sideband levels vs attack time vs band frequency) was found.

---

## 5. Stereo: mid/side conventions, correlation metering, mono compatibility, nonlinear L/R vs M/S vs linked processing

### Takeaway
Two M/S conventions are in use:
- unity-sum: M = (L+R)/2, S = (L−R)/2, L = M+S, R = M−S;
- orthonormal (power-preserving): M = (L+R)/√2, S = (L−R)/√2, inverse with 1/√2.

Mixing conventions between encode and decode causes 3–6 dB errors. The correlation meter shows the normalised zero-lag cross-correlation, typically integrated over about 0.6 s. No formal standard defining its window was found. Independent L/R nonlinear processing preserves centred sources but reshapes panned sources. Processing in M/S puts cross-products of left and right material into the centre.

### Cited Findings
- [VENDOR DOC/magazine, via search summary] Conventions in use: M = (L+R)/2, S = (L−R)/2 with L = M+S, R = M−S, an exact round trip ([gist](https://gist.github.com/devin-dominguez/f1c33f8e99471bf170364bd8a594c776)). Repeated L/R→M/S→L/R conversion without correction ends up about 6 dB louder, so Sound On Sound suggests 3 dB attenuation per matrix stage ([Sound On Sound](https://www.soundonsound.com/sound-advice/q-how-does-mid-sides-recording-actually-work)). The power-preserving 1/√2 pair appears in [cmuse](https://www.cmuse.org/?p=71860) and [arXiv 2211.14378](https://arxiv.org/pdf/2211.14378). — search-result summaries; pages not fetched
- [VENDOR DOC/magazine: H. Robjohns, Sound On Sound, Oct 2016] The phase-correlation meter shows the cosine of the inter-channel phase difference:
  - +1: identical channels;
  - 0: uncorrelated, or a 90° average difference (the widest image);
  - −1: polarity-inverted.

  Integration is "typically around 600 milliseconds". Normal stereo fluctuates between +1 and 0. A steady negative reading means reduced mono compatibility; brief small negative excursions are usually insignificant. — [soundonsound.com](https://www.soundonsound.com/sound-advice/q-what-are-my-phase-correlation-meters-telling-me)
- [STANDARD: BS.1770-5, Attachment 1 to Annex 1] The loudness algorithm sums per-channel loudness, not signals, so it "does not depend on inter-channel phase or correlation". A stereo loudness reading therefore says nothing about mono-fold-down loss, which must be measured separately on the mono sum. — [ITU-R BS.1770-5](https://www.itu.int/dms_pubrec/itu-r/rec/bs/R-REC-BS.1770-5-202311-I!!PDF-E.pdf)
- [STANDARD: EBU Tech 3341] The abbreviations M and S are also used for Momentary and Short-term loudness; alternatives such as MLK/SLK have been suggested where ambiguity is likely. — [EBU Tech 3341 (2023)](https://tech.ebu.ch/docs/tech/tech3341.pdf)

### Inferences
- [ESTABLISHED — derived here] Correlation definition and an M/S identity. Over a window, r = ⟨L·R⟩/√(⟨L²⟩⟨R²⟩). With the unity-sum matrix:
  - ⟨M²⟩ − ⟨S²⟩ = ⟨LR⟩ and ⟨M²⟩ + ⟨S²⟩ = (⟨L²⟩ + ⟨R²⟩)/2;
  - so (⟨M²⟩ − ⟨S²⟩)/(⟨M²⟩ + ⟨S²⟩) = 2⟨LR⟩/(⟨L²⟩ + ⟨R²⟩).

  This equals r only when the channels have equal power; otherwise its magnitude is smaller. Implement r directly with one-pole averages of LR, L² and R² (τ ≈ 0.3–0.6 s), and gate it when ⟨L²⟩ + ⟨R²⟩ falls below a floor.
- [ESTABLISHED — derived here] Independent L/R waveshaping f(·). A centred source (L = R) gives identical outputs, so its image is unchanged. A panned source L = g_L·s, R = g_R·s gives f(g_L s) and f(g_R s). The louder channel is driven harder, so for a compressive curve the inter-channel level difference shrinks with drive and the image moves toward the centre. Harmonics are also generated mainly on the louder side. Hard-panned sources never intermodulate with each other.
- [ESTABLISHED — derived here] M-only processing, M' = f(M), S unchanged. Distortion products are mono, which is mono-compatible. But M = (L+R)/2 contains both sides, so cross-products of left-only and right-only sources (intermodulation) appear in the centre of both channels: image bleed.
- With the unity-sum convention, a centred source has M = L = R. Switching between L/R and M/S modes then keeps the drive into the nonlinearity identical for centred material. With 1/√2 the M path runs 3 dB hotter and distorts more. Prefer the unity-sum convention around nonlinear stages. [HYPOTHESIS: design rationale]
- Crossovers are LTI and identical per channel, so the M/S matrix commutes with them. The order (M/S then split, or split then M/S) does not matter, and per-band choice of L/R or M/S mode is free. [ESTABLISHED]

### Gaps
- No IEC/ITU/AES standard defining correlation-meter integration time or formula was found. The 600 ms figure is typical practice, not a specification.
- No peer-reviewed study quantifying image shift from independent L/R distortion was found; the analysis above is derived.
- Stereo-linking recommendations for dynamics (Giannoulis 2012) were not accessed.

---

## 6. Loudness: ITU-R BS.1770-5 K-weighting at any sample rate, momentary/short-term/integrated, gating, EBU R128/Tech 3341, true-peak, and level-matched A/B

### Takeaway
BS.1770-5 (11/2023) defines:
- K-weighting as two biquads, with coefficients given only for 48 kHz; other rates must reproduce the same response;
- mean square per channel, channel weights, and L = −0.691 + 10·log10(Σ G_i·z_i);
- 400 ms gating blocks with 75% overlap, an absolute gate at −70 LKFS and a relative gate at −10 LU;
- a 4× oversampled true-peak estimate.

EBU Tech 3341 fixes Momentary (0.4 s), Short-term (3 s), update rates and ±0.1 LU test tolerances. True-peak tests allow +0.2/−0.4 dB. An analog prototype (from libebur128) plus the BLT reproduces the 48 kHz coefficients to 1e−15, and within 0.005 dB at 44.1 kHz. For A/B level matching, K-weighted loudness is the defensible measure, with known caveats.

### Cited Findings
**BS.1770-5 core algorithm**
- [STANDARD: ITU-R BS.1770-5 (11/2023), history 2006–2023] Scope:
  - Annex 1: up to 5 main channels (mono, stereo, 3/2);
  - Annex 2: true-peak;
  - Annex 3: advanced sound systems (BS.2051 layouts, position-dependent weights);
  - Annex 4: object-based or mixed audio. Render to a BS.2051 loudspeaker layout, then measure with Annexes 1/3, and report the layout and renderer used. Whether Annex 4 is new in revision 5 is unverified; the PDF has no change summary.

  Measured loudness "is an estimation of subjective loudness and involves some degree of uncertainty". — [BS.1770-5 PDF](https://www.itu.int/dms_pubrec/itu-r/rec/bs/R-REC-BS.1770-5-202311-I!!PDF-E.pdf)
- [STANDARD: BS.1770-5 Tables 1–2] K-weighting at 48 kHz:
  - stage 1 (spherical-head shelving): b0 = 1.53512485958697, b1 = −2.69169618940638, b2 = 1.19839281085285, a1 = −1.69065929318241, a2 = 0.73248077421585;
  - stage 2 (RLB high-pass): b = [1.0, −2.0, 1.0], a1 = −1.99004745483398, a2 = 0.99007225036621.

  "Implementations at other sampling rates will require different coefficient values, which should be chosen to provide the same frequency response." Performance is "not sensitive to small variations in these coefficients". — [BS.1770-5](https://www.itu.int/dms_pubrec/itu-r/rec/bs/R-REC-BS.1770-5-202311-I!!PDF-E.pdf)
- [STANDARD: BS.1770-5 eqs. 1–7, Table 3]
  - z_i = (1/T)∫y_i² dt;
  - L_K = −0.691 + 10·log10(Σ G_i z_i) LKFS;
  - G = 1.0 for L, R, C and 1.41 (~+1.5 dB) for Ls, Rs; LFE excluded.
  - Gating block T_g = 400 ms, overlap 75%; incomplete final blocks are discarded.
  - Block loudness l_j = −0.691 + 10·log10(Σ G_i z_ij).
  - Absolute threshold Γa = −70 LKFS. Relative threshold Γr = (loudness of blocks above Γa) − 10. Gated loudness is the mean over blocks with l_j > Γr and l_j > Γa.
  - A 0 dBFS 997 Hz sine in L, C or R reads −3.01 LKFS. The −0.691 cancels the K-weighting gain at 997 Hz.
  - The algorithm "is not, in general, suitable for use to estimate the subjective loudness of pure tones".

  — [BS.1770-5](https://www.itu.int/dms_pubrec/itu-r/rec/bs/R-REC-BS.1770-5-202311-I!!PDF-E.pdf)
- [STANDARD: BS.1770-5 Attachment 1 to Annex 1, background from Soulodre 2004 (AES 116th Conv., preprint 6161)] The multichannel Leq(RLB)-based algorithm correlated r = 0.977 with subjective ratings over 336 sequences. Changing the surround weighting from 4.0 dB to 1.5 dB had no significant effect. — [BS.1770-5](https://www.itu.int/dms_pubrec/itu-r/rec/bs/R-REC-BS.1770-5-202311-I!!PDF-E.pdf)

**True-peak (BS.1770-5 Annex 2)**
- [STANDARD: BS.1770-5 Annex 2] Steps: attenuate 12.04 dB (a 2-bit shift, unnecessary in floating point), 4× oversample (48 → 192 kHz), low-pass interpolate, take the absolute value, convert to dB TP (+12.04 dB back).
  - An example order-48, 4-phase FIR interpolator is tabulated (12 taps per phase, symmetric between phases 0↔3 and 1↔2).
  - Higher-rate inputs need proportionally less oversampling (e.g. 2× at 96 kHz).
  - Meters with an oversampled rate of at least 192 kHz should display "dB TP".
  - Worst-case under-read: 20·log10(cos(π·f_norm/n)).
  - Peak-sample meters can under-read by 3 dB for a tone at fs/4, and transients commonly by "several dBs".
  - DC blocking is optional; keep DC when the aim is overload prevention.

  — [BS.1770-5](https://www.itu.int/dms_pubrec/itu-r/rec/bs/R-REC-BS.1770-5-202311-I!!PDF-E.pdf)
- [ESTABLISHED — computed here from that formula, matching the standard's table] Worst-case under-read:

  | Oversampling | f_norm = 0.45 | f_norm = 0.5 |
  |---|---|---|
  | ×2 | 2.379 dB | 3.010 dB |
  | ×4 | 0.554 dB | 0.688 dB |
  | ×8 | 0.136 dB | 0.169 dB |
  | ×16 | 0.034 dB | 0.042 dB |
  | ×32 | 0.008 dB | 0.010 dB |

**EBU Tech 3341 and R 128**
- [STANDARD: EBU Tech 3341, V4 Nov 2023; V2 Aug 2011 changed the relative gate from −8 to −10 LU] EBU Mode:
  - Momentary: sliding rectangular 0.4 s window, ungated.
  - Short-term: sliding rectangular 3 s window, ungated; live meters update at ≥ 10 Hz.
  - Integrated: BS.1770 gating; live meters update at ≥ 1 Hz.
  - No extra attack/release smoothing after the windows. The BS.1771 IIR (τ = 0.4 s) momentary can differ from EBU Momentary by up to 2 LU in maximum value.
  - Live meters must recompute the relative gate from stored block loudness at every update.
  - Scales: "EBU +9" (−18 to +9 LU) and "EBU +18" (−36 to +18 LU). Target −23.0 LUFS = 0 LU. At most 1 decimal place.
  - Alignment: a 1 kHz stereo sine at −18 dBFS peak should read −18.0 LUFS.
  - LRA is computed per Tech 3342 and flagged unstable for the first 60 s.
  - The LFE channel is excluded.

  — [EBU Tech 3341](https://tech.ebu.ch/docs/tech/tech3341.pdf)
- [STANDARD: EBU Tech 3341 Table 1] Minimum-requirement tests (all at ±0.1 LU), selected:
  - #1: stereo 1 kHz at −23 dBFS gives M = S = I = −23.0;
  - #2: the same at −33 dBFS gives −33.0;
  - #3–#5: gating cases, I = −23.0;
  - #6: 5.0-channel case;
  - #7–#8: authentic programmes;
  - #9–#14: window and timing tests for S and M, e.g. #12: tones of 0.18 s at −20 and 0.22 s at −30 dBFS repeated, M constant at −23.0 after 1 s.

  True-peak tests #15–#23 accept +0.2/−0.4 dBTP, including the up-sampling filter's pass-band ripple and under-read:
  - #15: fs/4 sine, 0.5 FFS, 0° phase, expect −6.0 dBTP;
  - #16–#18: fs/4, fs/6, fs/8 sines at 0.5 FFS with phases 45°, 60° and 67.5°, expect −6.0 dBTP;
  - #19: fs/4 sine, 1.41 FFS, 45°, expect +3.0 dBTP;
  - #20–#23: an fs/6 tone with a single fs/4 period, synthesised at 4·fs and decimated with offsets 0–3, expect 0.0 dBTP.

  — [EBU Tech 3341](https://tech.ebu.ch/docs/tech/tech3341.pdf)
- [STANDARD: EBU R 128-2023 (V5)]
  - Programme loudness normalised to −23.0 LUFS.
  - ±1.0 LU where the target is not practically achievable (e.g. live).
  - A QC measurement tolerance of ±0.2 LU.
  - Maximum true peak −1 dBTP in production, measurement tolerance ±0.3 dB for signals band-limited to 20 kHz.
  - "LUFS" is equivalent to "LKFS".
  - Revision history: V3 (2014) introduced ±0.5 LU (except live); V4 (2020) updated tolerances.

  — [EBU R 128](https://tech.ebu.ch/docs/r/r128.pdf)

**K-weighting at arbitrary sample rates (libebur128)**
- [VENDOR DOC: libebur128, MIT License, © 2011 Jan Kokemüller] The K-filter is designed for any rate from analog-prototype constants plus the BLT.
  ```
  Shelf: f0 = 1681.974450955533 Hz, G = 3.999843853973347 dB, Q = 0.7071752369554196
         K = tan(π f0/fs), Vh = 10^(G/20), Vb = Vh^0.4996667741545416, a0 = 1 + K/Q + K²
         b = [(Vh + Vb·K/Q + K²)/a0, 2(K² − Vh)/a0, (Vh − Vb·K/Q + K²)/a0]
         a = [1, 2(K² − 1)/a0, (1 − K/Q + K²)/a0]
  High-pass: f0 = 38.13547087602444 Hz, Q = 0.5003270373238773
         b = [1, −2, 1], a = [1, 2(K² − 1)/a0, (1 − K/Q + K²)/a0]
  ```
  Other behaviour:
  - 400 ms blocks at a 100 ms hop;
  - LRA from 3 s short-term blocks, relative gate −20 LU, 10th–95th percentiles;
  - true-peak oversampling ×4 below 96 kHz, ×2 from 96 to below 192 kHz, none at or above 192 kHz, using a 49-tap Hann-windowed sinc polyphase interpolator;
  - surround weights 1.41, dual-mono weight 2.0.

  — [libebur128 ebur128.c](https://raw.githubusercontent.com/jiixyj/libebur128/master/ebur128/ebur128.c); [COPYING](https://raw.githubusercontent.com/jiixyj/libebur128/master/COPYING)
- [ESTABLISHED — computed here] Verification of those constants:
  - At 48 kHz they reproduce BS.1770-5 Tables 1–2 to ≤ 9e−16.
  - The table coefficients give +0.6910 dB K-gain at 997 Hz, so −0.691 cancels it exactly.
  - A 0 dBFS 997 Hz sine in one channel computes to −3.010 LKFS.
  - EBU test #1 computes to −23.000 LUFS.
  - At 44.1 kHz the derived filter (stage 1 b = [1.5308412301, −2.6509799952, 1.1690790799], a = [1, −1.6636551133, 0.7125954281]; stage 2 a = [1, −1.9891696736, 0.9891990358]) follows the 48 kHz response within 0.005 dB from 20 Hz to 20 kHz. Its 997 Hz gain is +0.6938 dB, a +0.003 LU bias that is negligible against the ±0.1 LU tolerance.

**Level matching**
- [STANDARD: ITU-R BS.1116-3 (02/2015)] For subjective comparisons, the loudness of each excerpt is to be adjusted subjectively by a group of skilled subjects so that playback can use a fixed gain. Loudspeakers are level-aligned with pink noise. For headphones, adjust to equal loudness with the reference loudspeaker field. — [BS.1116-3 PDF](https://www.itu.int/dms_pubrec/itu-r/rec/bs/R-REC-BS.1116-3-201502-I!!PDF-E.pdf)
- [PAPER: Ronan, Sazdov, Ward, ICMC|SMC 2014] Two identical tracks played at different levels lead to the louder being perceived as better, attributed to the ear's non-linear frequency response. Sound-quality judgments are "biased by loudness differences", which is why loudness variance is strictly controlled in perceptual experiments. They also report Benjamin's finding that a +2.91/−3.78 dB change made listeners call the level noticeably louder or quieter in a domestic setting. Their sources include E. Vickers, "The loudness war: Do louder, hypercompressed recordings sell better?", *JAES* 59(5):346–351, 2011, and Fletcher & Munson 1933. — [Ronan et al. 2014](https://speech.di.uoa.gr/ICMC-SMC-2014/images/VOL_2/0920.pdf)

### Inferences
- **Level-matching methods**
  - (1) **Peak matching** is wrong for distortion: saturation lowers crest factor, so a peak-matched distorted signal is much louder.
  - (2) **Unweighted RMS** is dominated by bass energy. A distortion that adds mostly harmonics above 2 kHz can sound louder at equal RMS.
  - (3) **K-weighted mean square** (BS.1770) counts added high-frequency harmonics at up to about +4 dB, through the shelf, and discounts sub-bass through the RLB high-pass. This is closer to perception and the only standardised option, but it is "not suitable for pure tones". Validate auto-gain on programme material and pink noise, not sine sweeps.
  - (4) **Short windows** (Momentary) make auto-gain behave like a compressor and pump. Use Short-term (3 s) or a gated running-integrated window with slow slew, and freeze when below the −70 LUFS absolute gate.

  [HYPOTHESIS for (1), (2) and (4); (3) rests on BS.1770]
- BS.1116-3 relies on subjective alignment by experts. A meter-based match is a starting point, and a manual offset trim of ±1 dB in 0.1 dB steps is advisable for critical A/B. [HYPOTHESIS]

### Gaps
- The provenance of libebur128's analog constants (fitted versus derived) is not documented in the file read. They were verified numerically only.
- EBU Tech 3342 (LRA) was not read directly; its parameters come from libebur128.
- ITU-R BS.2217 compliance material was not retrieved.
- No peer-reviewed threshold was found for how small a level mismatch still biases A/B preference. The commonly quoted 0.1–0.2 dB matching target for ABX tests is LORE (unverified).
- No study was found evaluating BS.1770 specifically for loudness-matching distorted versus clean versions of the same material.

---

## 7. Implications for ZYGOTE DISTORT

### Takeaway
Concrete recommendations:
- **Crossover:** minimum-phase LR (6/12/24/48 dB/oct, LR4 default) in a balanced binary tree with branch-level all-pass compensation, double precision or SVF; an optional linear-phase complementary-FIR mode with reported latency; identical oversampling in every band.
- **EQ:** Simper SVF for every modulated band; Vicanek/Orfanidis matched static bells near Nyquist; ACGE-style graphic EQs on ISO/IEC tables.
- **Dynamic EQ:** band-limited sidechain, dB-domain smoothing, fixed-filter parallel band for fast dynamics.
- **Stereo:** unity-sum M/S around nonlinearities and a gated correlation meter.
- **Loudness:** a BS.1770-5/Tech 3341-compliant meter (K-filter from the analog prototype at any fs, ≥ 192 kHz true-peak), used for gated, slow-slewed auto-gain.

Each block below has pass/fail tests.

### Cited Findings
- Sections 1–6 above carry the sources: [Cecchi et al. 2023](https://iris.univpm.it/bitstream/11566/322173/3/Crossover_networks_a_review.pdf), [Linkwitz Lab](https://www.linkwitzlab.com/filters.htm), [W3C cookbook](https://www.w3.org/TR/audio-eq-cookbook/), [Vicanek 2016](https://www.vicanek.de/articles/BiquadFits.pdf), [Simper](https://cytomic.com/files/dsp/SvfLinearTrapOptimised2.pdf), [Välimäki & Rämö 2019](https://acris.aalto.fi/ws/portalfiles/portal/40860405/V_lim_ki_Neurally_Controlle_Graphic_Equalizer.08809819_1.pdf), [Rämö et al. 2020](https://www.mdpi.com/2076-3417/10/4/1222), [BS.1770-5](https://www.itu.int/dms_pubrec/itu-r/rec/bs/R-REC-BS.1770-5-202311-I!!PDF-E.pdf), [Tech 3341](https://tech.ebu.ch/docs/tech/tech3341.pdf), [R 128](https://tech.ebu.ch/docs/r/r128.pdf), [libebur128](https://raw.githubusercontent.com/jiixyj/libebur128/master/ebur128/ebur128.c).

### Inferences

**A. Crossover engine (1–8 bands)**

*Slopes*
- 6 dB/oct: first-order complementary split. Exact reconstruction, no compensation, zero latency, wide overlap.
- 12 dB/oct: LR2, i.e. two first-order Butterworth sections per output. Sum = LP − HP; apply the sign at the summing node, not before the nonlinearity.
- 24 dB/oct: LR4, the default. Two biquads, Q = 0.7071, per output.
- 48 dB/oct: LR8. Biquads with Q = 0.5412 and 1.3066, each twice.
- Optional 36/72/96 dB/oct: LR6 (needs inversion, Q 0.5, 1.0, 1.0 per Linkwitz), LR12 and LR16 from Butterworth 6 and 8 squared. Warn in the UI that low-frequency group delay grows; LR8 at 100 Hz already has 8.3 ms τ(0).

*Split implementation*
- LP_2n = Π sections. HP_2n either directly, or subtractively as HP = AP_n − LP_2n for even n (the identity holds exactly, verified to 4e−14 in double).
- AP_n = BLT of B_n(−s)/B_n(s): a cascade of RBJ all-pass biquads with the Butterworth Q values, plus a first-order all-pass (1−s)/(1+s) for odd n. The sign convention for odd n follows LP − HP.

*Tree topology*
- Order crossovers ascending, f1 < … < f_{N−1}, and build a balanced binary tree. At each node, multiply the low branch by the all-passes of every crossover in the high branch, and the high branch by those of the low branch. Apply them once per branch, before further splitting.

  | Bands N | 2 | 3 | 4 | 5 | 6 | 7 | 8 |
  |---|---|---|---|---|---|---|---|
  | Compensation all-passes, balanced tree | 0 | 1 | 2 | 4 | 6 | 8 | 10 |
  | Compensation all-passes, cascade tree | 0 | 1 | 3 | 6 | 10 | 15 | 21 |

  For LR4, 8 bands costs per channel 7 splits × 3 biquads (subtractive HP) + 10 all-pass biquads = 31 biquads.

*Precision*
- Run the crossover in double precision, or use the SVF topology if float32 is required. Float32 DF2T at 60 Hz gave a 1.6e−3 dB sum error; float32 SVF gave 2.3e−4 dB.

*Phase modes*
- "Minimum phase" (LR, zero latency).
- "Linear phase": complementary FIR per split, HP = z^(−D) − LP, symmetric odd-length LP. Delay-match bands with pure delays instead of all-passes. Report latency = Σ D along the deepest path, and equalise every band to it.
  - Size the FIR by the Kaiser estimate. At 48 kHz with 80 dB stop-band and a 40 Hz transition: about 6,000 taps and 63 ms. Use FFT convolution.
  - Offer a "low-latency linear phase" option that relaxes the low-band transition widths.
- Optional hybrid mode: IIR below ~300 Hz and FIR above (Palestini-style), with documented phase behaviour.

*Oversampling*
- The crossover runs at the base rate. Each band's nonlinearity may run oversampled, but every band must use the same oversampling filters, or delay- and phase-equalised ones, so the neutral sum stays exact.

*Tests*
- (T1) Neutral sum (all bands bypassed at unity), for N = 1…8, all slopes, fs ∈ {44.1, 48, 88.2, 96, 176.4, 192} kHz, crossovers drawn at random 20 Hz–20 kHz with at least 1/3-octave spacing:
  - minimum phase, double: max |20·log10|H_sum|| ≤ 1e−6 dB from 10 Hz to 0.45·fs;
  - minimum phase, float32 path: ≤ 5e−3 dB;
  - minimum phase: phase within 0.01° of the predicted all-pass product;
  - linear phase: |H_sum| within ±0.01 dB, and the impulse-response peak at exactly the reported latency.
- (T2) Each LR output is −6.02 ± 0.01 dB at fc; each Butterworth output −3.01 ± 0.01 dB. Asymptotic slope 12n dB/oct ± 0.5 dB, measured 2–3 octaves away.
- (T3) Group delay of the neutral sum matches Σ 2/(Q_k ω_k) at DC within 1%. Log the worst case; the reference 8-band LR4 tree gives 12.4 ms.
- (T4) Null test: output − (input through the predicted all-pass, or delayed input) ≤ −120 dBFS RMS on pink noise in double.
- (T5) Pre-ringing metric (linear phase): band impulse-response energy before the main peak, in dB relative to total. Report it per band; there is no pass/fail until listening data exist.
- (T6) CPU: ns per sample per channel for N = 8 at each slope; regression budget ±10%.

**B. Pre/post parametric EQ**

*Band types*
- Bell, low shelf, high shelf, LP/HP at 6–96 dB/oct (Butterworth cascades, with Q from the table in Section 2), notch, band-pass, pivot tilt (first-order closed form in Section 2) and constant-slope tilt (Smith spectral tilt, as an option).

*Structures*
- All parameters that can be automated, modulated by ZHIA or used dynamically: Simper SVF with the Section 2 coefficients. Smooth f, Q and gain per sample or in short ramps.
- Static high-frequency bells: Vicanek matched peaking EQ (B0 = A0, R1, R2 solution; double precision), or Orfanidis with G1 = |H_analog(jπ)| and f0 < (1 − 1/(2Q))·f_Ny.
- Plain RBJ as a reference implementation for tests.

*Tests*
- (T7) RBJ boost/cut reciprocity: +N dB then −N dB = wire within 1e−9 (double).
- (T8) Matched-filter magnitude against the analog prototype. Error tolerances are to be set from measured data; the target is ≤ 0.5 dB up to 0.9·f_Ny for matched bells, against the BLT's known cramping. [HYPOTHESIS tolerance]
- (T9) Modulation stability: sweep fc 20 Hz → 20 kHz in 10 ms and gain ±24 dB at 50 Hz modulation for 60 s. Output must stay bounded with no NaN/denormal events, and the SVF must not blow up.

**C. Graphic EQ (10/15/31 bands)**

*Band tables*
- 10 bands: nominal 31.5…16k, design at exact 1000·10^(0.3x).
- 15 bands: nominal 25, 40, 63, 100, 160, 250, 400, 630, 1k, 1.6k, 2.5k, 4k, 6.3k, 10k, 16k; exact 1000·10^(0.2x).
- 31 bands: nominal 20…20k; exact 1000·10^(0.1x).

  Show the nominal values in the UI and design with the exact ones.

*Design (ACGE family)*
- One modified-Orfanidis biquad per band (Section 3 formulas).
- B_m = (R − 1/R)·ω_c: 1.5·ω_c (octave), 0.957·ω_c (2/3-octave, hypothesis), 0.4662·ω_c (third-octave).
- c = 0.30 (octave) and 0.38 (third-octave); tune c for 2/3-octave.
- Prototype gain 17 dB (octave) or 11 dB (third-octave).
- Design frequencies: centres plus geometric midpoints. Least squares, one iteration.
- Recompute on parameter change on a non-audio thread, then hand coefficients over atomically and crossfade or smooth.
- Re-derive the high-band bandwidth corrections per sample rate, or run the GEQ at a fixed internal rate.

*Tests*
- (T10) Replicate the published accuracy on 10,000 random settings in ±12 dB: maximum error ≤ 1 dB (octave), ≤ 0.81 dB (third-octave SGE3 parameters) and ≤ 1 dB (2/3-octave target), measured at centres and, for equal adjacent commands, midpoints.
- (T11) All-flat gives a wire within 1e−9.

**D. Dynamic EQ**
- Per band:
  - detection filter = same centre and Q band-pass on the input (default), or a free trigger band or external sidechain;
  - level = peak or RMS in dB;
  - gain computer = MathWorks/Giannoulis soft-knee curve, with range clamped to ±24 dB and compression or expansion above or below threshold;
  - smoothing on dB gain with α = exp(−ln 9/(fs·T)) for 10–90% times;
  - optional lookahead, which reports latency.
- Filter: "fixed-filter parallel" mode (frozen SVF band-pass, gain applied as a mix coefficient) for fast settings, or "true bell" mode (SVF bell with gain-dependent k) for slow settings.
- Enforce minimum attack ≥ ~2/f_c [HYPOTHESIS] to limit low-frequency modulation distortion.
- Add an optional slow spectral-balance compensation, after Vickers.

*Tests*
- (T12) A step from 0 to the full range on a 50 Hz and a 5 kHz sine: report sideband levels against attack time. No clicks above −90 dBFS in the residual for attack ≥ 5 ms (proposed). [HYPOTHESIS thresholds]
- (T13) Static accuracy: with the input held at a level, the applied gain equals the curve within ±0.1 dB.

**E. Stereo / M-S**
- Modes per band: Stereo L/R independent, Linked, Mid-only, Side-only, M/S independent.
- Matrix: M = (L+R)/2, S = (L−R)/2; L = M+S, R = M−S.
- "Linked" means the same drive and nonlinearity parameters on both channels, with any gain-like control derived from max(|L|, |R|) or from M. [HYPOTHESIS: exact linking law for waveshapers to be designed]
- Document the trade-offs to users:
  - L/R: panned-source image shifts toward the centre at high drive; no left×right intermodulation.
  - M-only: mono-safe distortion products, but left×right intermodulation in the centre.
- Correlation meter: r = ⟨LR⟩/√(⟨L²⟩⟨R²⟩) with one-pole τ = 300–600 ms (user option), blanked when ⟨L²⟩ + ⟨R²⟩ < 1e−10 (−100 dBFS). Optional per-band correlation for ZHIA.
- Mono-compatibility readout: ΔL_mono = L_K(M) − L_K(stereo), computed with BS.1770 on the mono sum against the stereo pair. BS.1770 stereo loudness alone is blind to cancellation.

*Tests*
- (T14) Encode → decode is an identity within 1 ulp (float).
- (T15) Correlation meter, after 5τ:
  - L = R noise: r = +1 ± 0.001;
  - L = −R: −1 ± 0.001;
  - independent noises: |r| < 0.05;
  - two sines with phase offset φ: r = cos φ ± 0.01.

**F. Loudness meter and level-matched A/B**

*Meter*
- K-filter for any fs from the libebur128 analog prototype plus BLT (constants and formulas in Section 6), two biquads per channel in double.
- Accumulate the sum of squares in 100 ms sub-blocks. Momentary = last 4 sub-blocks (0.4 s); Short-term = last 30 (3 s). Integrated: blocks of 4 sub-blocks at a 100 ms hop (75% overlap); absolute gate −70 LUFS, relative −10 LU.
- Store block powers in a histogram or growing buffer so the relative gate can be re-evaluated at each update (Tech 3341 requires recalculation).
- Channel weights 1.0 for L and R.
- Display update ≥ 10 Hz.
- LRA per Tech 3342 / libebur128: 3 s blocks, −20 LU relative gate, 10th–95th percentile.

*True-peak*
- Oversample so that n·fs ≥ 192 kHz: ×8 at 44.1 kHz, ×4 at 48 kHz, ×4 at 88.2 kHz, ×2 at 96 kHz and 176.4 kHz, ×1 at 192 kHz.
- Use the BS.1770 4-phase table at ×4, or a designed polyphase low-pass, e.g. windowed sinc with pass-band ripple ≤ 0.05 dB. Floating point, so no 12.04 dB headroom step is needed.
- The output ceiling default is −1 dBTP (R 128) wherever a limiter or clip guard is offered.

*Auto-gain / level-matched A/B*
- Measure the input and output with the same K-weighting and use L_ref − L_out as compensation. Use the Short-term (3 s) or gated running-integrated window over the last N seconds, never Momentary.
- Apply through a slew limiter (≤ 1–2 dB/s [HYPOTHESIS]). Freeze when the input is below −70 LUFS or when the relative gate excludes the current block.
- Offer a "match once" button that integrates over a user-defined audition span and then holds the gain static. This avoids compressor-like pumping.
- Provide a manual trim of ±1 dB in 0.1 dB steps, following BS.1116's reliance on subjective alignment.
- Show which measure is active. Never offer peak matching for saturation A/B; it is invalid because saturation reduces crest factor.

*Tests*
- (T16) Pass EBU Tech 3341 tests #1–#14 within ±0.1 LU and #15–#23 within +0.2/−0.4 dBTP, at 44.1, 48 and 96 kHz. Add ITU-R BS.2217 compliance material when available.
- (T17) A 0 dBFS 997 Hz sine in one channel reads −3.01 ± 0.01 LKFS. A stereo −23 dBFS 1 kHz sine reads −23.0 ± 0.05 LUFS (computed −23.000 at 48 kHz).
- (T18) The 44.1 kHz K-filter's magnitude is within 0.01 dB of the 48 kHz reference response from 20 Hz to 20 kHz (computed 0.005 dB).
- (T19) Auto-gain on pink noise through the plugin at fixed settings: after convergence, |L_out,comp − L_in| ≤ 0.1 LU. Gain ripple ≤ 0.2 dB peak-to-peak over 30 s of programme material at static settings, to show it is not pumping. [HYPOTHESIS tolerances]

### Gaps
- Several tolerances in T8, T12 and T19 are proposals and need listening-test or measurement calibration.
- A linking law for nonlinear (non-gain) stereo processing has no literature basis found here; design and test it.
- 2/3-octave ACGE parameters (c, prototype gain) are unpublished and must be tuned.
- Perceptual acceptability of linear-phase pre-ringing in a multiband distortion context is unknown.
- BS.2217 test files and EBU Tech 3341 test signals (downloadable from tech.ebu.ch/loudness) were not retrieved; they are needed for T16.
