# Digital models of audio nonlinearities for distortion, drive, saturation and creative effects

> Research notes for ZYGOTE DISTORT (engines: Distortion, Driver, Exciter, Saturator), compiled 2026-12-20, to support the design of original, documented algorithms.
> **Labels:** [ESTABLISHED] = textbook or mathematical fact; [PAPER: ...] = academic source (peer-reviewed paper, thesis, academic online book); [VENDOR DOC] = product documentation or patent text; [HYPOTHESIS] = our inference or design proposal, not yet validated; [LORE] = common belief without a solid source.
> **Notation:** `x` = shaper input, `g` = linear drive gain, `A` = sine amplitude at the shaper input, `Hn` = n-th harmonic. Levels are in dB relative to H1 unless stated.
> **"Computed here":** deterministic numerical experiments run for these notes (Python, numpy 2.4.6): 1 s of signal, fs = 48 kHz, f0 = 100 Hz (exactly 100 periods, rectangular window, exact FFT bins). Every number can be reproduced from the formula given. Levels near -300 dB mean "numerically zero".
> **IP hygiene:** no GPL source code was read or copied. CHOW Tape is GPLv3, so only its user manual and the paper abstract were used. Commercial devices appear only as academic papers or patents describe them. No reverse engineering.

## 1. Static waveshapers: transfer functions, harmonic signatures, roll-off, aliasing and cost

### Takeaway
A memoryless shaper is fully described by its curve. Symmetry sets which harmonics appear: an odd curve produces odd harmonics only, and an offset or asymmetry adds even harmonics plus DC. Smoothness sets how fast the harmonic tail rolls off. Analytic curves (tanh, arctan, sine) decay geometrically, at a rate predictable from where their complex singularities lie. Curves with a corner or a curvature jump decay as power laws: about -12 dB per octave of harmonic number for a hard clip, -18 for C1 knees and -24 for C2 knees. Drive moves the operating point along these laws. Aliasing is the main engineering cost. Published measurements show first-order antiderivative antialiasing (ADAA) at 2x oversampling matching about 5x-8x plain oversampling on clipper and wavefolder models, at a fraction of the CPU.

### Cited Findings
**Transfer functions and parity**
- [PAPER: J. O. Smith III, *Physical Audio Signal Processing*, "Soft Clipping"] Cubic soft clipper: `f(x) = -2/3` for x <= -1, `x - x^3/3` for -1 <= x <= 1, and `2/3` for x >= 1. An input gain sets the amount of distortion. The curve is credited to Sullivan (Computer Music Journal 14(3), 1990). — [Source](https://ccrma.stanford.edu/~jos/pasp/Soft_Clipping.html)
- [PAPER: J. O. Smith III, PASP, "Enhancing Even Harmonics"] Any odd distortion law (for example the cubic) produces only odd harmonics, and breaking odd symmetry in any way adds even harmonics. There are two ways to do it: an input offset, `y(n) = f[x(n) + c]`, or a square-law term in `f(x) = a*x^3 + b*x^2 + c*x + d`. The square law alone adds only a 2nd harmonic to a sinusoid. The `b*x^2` term creates a nonzero mean, which `d = -b` cancels on average for a zero-mean, unit-variance input. The output is usually mixed with the dry input. — [Source](https://ccrma.stanford.edu/~jos/pasp/Enhancing_Even_Harmonics.html)
- [PAPER: Pakarinen & Yeh, "A Review of Digital Techniques for Modeling Vacuum-Tube Guitar Amplifiers", Computer Music Journal 33(2):85-100, 2009] Static waveshaping (the term goes back to Arfib 1979 and Le Brun 1979), with examples from the patent literature:
  - Yamaha (Araya & Suyama, US 5,570,424): `y = (3x/2)(1 - x^2/3)` on [-1, 1], applied three times in cascade because one pass is fairly linear over the operating range.
  - Line 6 (Doidic et al., US 5,789,689): a symmetric curve `f(x) = (|2x| - x^2)*sign(x)` and a piecewise asymmetric hard clipper. The review notes typographical errors in the patent's asymmetric equation.
  - For a 1.2 kHz sine of amplitude 0.8 at 44.1 kHz, the symmetric curve produces a tail of odd harmonics and the asymmetric clipper produces even and odd harmonics. Components above Nyquist fold back to inharmonic frequencies.

  — [Source](https://muse.jhu.edu/article/266412)
- [PAPER: Pakarinen & Yeh 2009] Other shaper implementations:
  - Lookup-table shapers allow freely drawn curves, but they need interpolation to limit memory, and changing the curve at run time is difficult.
  - Piecewise-linear curves can be built from parallel, scaled branches (Shibutani patent).
  - "Mantissa fuzz" (Massie patent) distorts by bit shifting. It is extremely cheap but practically impossible to match to a target curve.

  — [Source](https://muse.jhu.edu/article/266412)

**Wavefolders**
- [PAPER: Esqueda, Pöntynen, Parker & Bilbao, "Virtual Analog Models of the Lockhart and Serge Wavefolders", Applied Sciences 7(12):1328, 2017, doi:10.3390/app7121328] The Lockhart wavefolder was designed in 1973 as a frequency tripler and later repurposed by Ken Stone.
  - Transistors are modelled with Ebers-Moll and the Shockley diode law (Is = 1e-17 A, eta = 1, VT = 25.864 mV).
  - The implicit relation is `Vout = -(2RL/R)*Vin + lambda*RL*Is*exp((lambda*Vin - Vout)/(eta*VT))`, with `lambda = sgn(Vin)`.
  - It is solved in closed form with the principal Lambert-W branch: `Vout = lambda*eta*VT*W(Delta*exp(lambda*beta*Vin)) - alpha*Vin`, where `alpha = 2RL/R`, `beta = (2RL + R)/(eta*VT*R)` and `Delta = RL*Is/(eta*VT)`. The signs flip with Stone's inverting output stage.
  - The curve is linear at low level, and its slope inverts (the signal folds) at high level. A larger RL sharpens the fold corners and adds harmonics.
  - It agrees with LTspice within 1 mV for Vin in [-1.5, 1.5] V and RL = 1-50 kΩ.

  — [Source](https://www.mdpi.com/2076-3417/7/12/1328)
- [PAPER: Esqueda et al. 2017] The Serge middle wave multiplier (1977) has six identical folding stages in series.
  - One stage is modelled as `Vout = Vin - 2*lambda*eta*VT*W((R1*Is/(eta*VT))*exp(lambda*Vin/(eta*VT)))`. It folds inputs beyond about 0.3 V.
  - For RL = R/2 the Lockhart and Serge curves are nearly equivalent, but the Lockhart folds are sharper, which sounds brighter.
  - Symmetric folding gives only odd harmonics. A DC offset adds even harmonics. The input gain sets the number of folds.

  — [Source](https://www.mdpi.com/2076-3417/7/12/1328)

**Aliasing control and its cost**
- [PAPER: Pakarinen & Yeh 2009] Nonlinear blocks expand bandwidth. Aliased components are not harmonically related to the input, which gives cheap digital distortion its "dissonant" sound. The standard remedy is oversampling. The Line 6 patent ran most processing at 31.2 kHz but evaluated the static nonlinearity at 8x (249.6 kHz), using linear-interpolation upsampling and an FIR antialiasing filter before decimation. — [Source](https://muse.jhu.edu/article/266412)
- [PAPER: M. Holters, "Antiderivative Antialiasing for Stateful Systems", DAFx-19] First-order ADAA, from Parker, Zavalishin & Le Bivic (DAFx-16, pp. 137-144):
  - `y(n) = (F(u(n)) - F(u(n-1)))/(u(n) - u(n-1))`, where F is the antiderivative of f.
  - When u(n) ≈ u(n-1), use `y(n) = f((u(n) + u(n-1))/2)` instead.
  - Conceptually, the method interpolates linearly to continuous time, applies f, and integrates over one sampling period.
  - It adds a half-sample delay and attenuates high frequencies. For f(u) = u it reduces to the 2-tap average `(u(n) + u(n-1))/2`. Modest oversampling (2x) counters the low-pass effect.

  — [Source](https://www.hsu-hh.de/ant/wp-content/uploads/sites/699/2020/10/DAFx2019_paper_4.pdf)
- [PAPER: Bilbao, Esqueda, Parker & Välimäki, IEEE Signal Processing Letters 24(7):1049-1053, 2017] Higher-order antiderivatives improve SNR considerably over the first-order method. This is from the abstract only; the dB figures were not retrieved. — [Source](https://dblp.org/rec/journals/spl/BilbaoEPV17)
- [PAPER: J. Chowdhury, CCRMA notebook summarising Bilbao et al. 2017] Second-order ADAA:
  - `y[n] = 2/(x[n] - x[n-2]) * [ (F2(x[n]) - F2(x[n-1]))/(x[n] - x[n-1]) - (F2(x[n-1]) - F2(x[n-2]))/(x[n-1] - x[n-2]) ]`.
  - It needs several fallback branches near ill-conditioning; the example code uses a tolerance of 1e-5.
  - Hard-clipper antiderivatives: `F1 = x^2/2` for |x| <= 1, otherwise `x*sgn(x) - 1/2`. `F2 = x^3/6` for |x| <= 1, otherwise `(x^2/2 + 1/6)*sgn(x) - x/2`.
  - Test setup: a 1244.5 Hz tone at 48 kHz against a 1.92 MHz reference.

  — [Source](https://ccrma.stanford.edu/~jatin/Notebooks/adaa.html)
- [PAPER: Esqueda et al. 2017] Measured antialiasing performance (reference rate 1 MHz):
  - Lockhart model (RL = 50 kΩ): first-order ADAA at 88.2 kHz (2x) matched 8x plain oversampling (352.8 kHz) with about 3.5x less computation, and ran nearly 2x faster than 4x oversampling. The ADAA overhead was about 1 ms per second of audio. ANMR stayed below -10 dB for fundamentals under about 4.2 kHz.
  - Serge model: free of perceivable aliasing up to about 2 kHz at 44.1 kHz even without antialiasing. With ADAA it was comparable to 2x oversampling, below -10 dB up to about 4.6 kHz.
  - The Lambert W function was evaluated with Fritsch's iteration: about 1e-16 accuracy in one iteration from a 1e-4 initial guess, and up to about 11x faster than Halley's method.

  — [Source](https://www.mdpi.com/2076-3417/7/12/1328)
- [PAPER: Holters DAFx-19, reference list] Alternative antialiasing methods:
  - BLAMP corner rounding (Esqueda & Välimäki, DAFx-16, pp. 121-128).
  - Integrated-BLAMP soft clipping (Esqueda, Välimäki & Bilbao, EUSIPCO 2016, pp. 1043-1047).
  - Trajectory antialiasing for passive systems (Muller & Hélie, DAFx-17).
  - A Lagrange-interpolation view of ADAA (Bilbao, Esqueda & Välimäki, WASPAA 2017, pp. 141-145).

  — [Source](https://www.hsu-hh.de/ant/wp-content/uploads/sites/699/2020/10/DAFx2019_paper_4.pdf). A DAFx-24 paper by Zheleznov & Bilbao reports better aliasing reduction with cubic interpolation (abstract-level only). — [Source](https://dafx.de/paper-archive/2024/papers/DAFx24_paper_33.pdf)
- [ESTABLISHED] Chebyshev coefficient decay for analytic functions (Bernstein ellipse): if f is analytic in the open Bernstein ellipse E_rho around [-1, 1] and bounded there by M, its Chebyshev coefficients satisfy `|a_k| <= 2*M*rho^(-k)` (L. N. Trefethen, *Approximation Theory and Approximation Practice*, SIAM 2013, ch. 8, Thm 8.1; not re-fetched in this session). Because `T_k(cos θ) = cos(kθ)`, the harmonic amplitudes of `f(A*cos θ)` are exactly the Chebyshev coefficients of `f(A*x)` on [-1, 1]. — [DLMF §18.5](https://dlmf.nist.gov/18.5)

### Inferences
- **Parity follows from symmetry, for any input** [ESTABLISHED math, derived]. Write `f = f_e + f_o`, with `f_e(x) = (f(x) + f(-x))/2` and `f_o(x) = (f(x) - f(-x))/2`. For a sine, x(θ+π) = -x(θ), so f_o(x) is half-wave antisymmetric and contains only odd harmonics, while f_e(x) has period π and contains only DC and even harmonics. See section 2 for multitone consequences.
- **Harmonic signature table** [ESTABLISHED math; computed here]. Input: a unit sine into `f(g*x)`. Values are dB re H1; "—" means numerically zero.

| Curve | g | H2 | H3 | H5 | H7 | H9 | THD | Remarks |
|---|---|---|---|---|---|---|---|---|
| `tanh` | 1 | — | -23.5 | -45.1 | -66.5 | -88.0 | 6.7 % | odd only; ~21.5 dB per odd step |
| `tanh` | 3 | — | -12.6 | -21.9 | -30.7 | -39.4 | 25.1 % | 8.7-8.8 dB per odd step |
| `tanh` | 10 | — | -9.8 | -14.8 | -18.6 | -21.8 | 40.1 % | tends to square wave (1/n: -9.5, -14.0, -16.9, -19.1) |
| `x/(1+|x|)` | 1 | — | -19.5 | -30.6 | -38.5 | -44.6 | 11.1 % | slow power-law tail |
| `x/(1+|x|)` | 3 | — | -14.5 | -22.8 | -28.9 | -33.8 | 20.7 % | |
| `(2/π)*atan` | 1 | — | -24.9 | -44.6 | -62.8 | -80.3 | 5.8 % | |
| `(2/π)*atan` | 3 | — | -15.2 | -25.4 | -34.0 | -41.8 | 18.3 % | |
| cubic (JOS) | 1 | — | -19.1 | — | — | — | 11.1 % | pure cubic region: H3/H1 = 1/9 exactly |
| cubic (JOS) | 3 | — | -10.3 | -16.4 | -22.1 | -28.3 | 35.1 % | |
| hard clip ±1 | 3 | — | -10.9 | -18.4 | -27.2 | -47.1 | 31.3 % | non-monotonic tail (notches) |
| hard clip ±1 | 10 | — | -9.7 | -14.3 | -17.6 | -20.3 | 42.1 % | |
| `tanh(gx+0.3) - tanh(0.3)` | 1 | -19.7 | -25.1 | -49.7 | -77.1 | -130 | 11.8 % | DC 0.092 |
| same | 3 | -21.1 | -12.9 | -22.9 | -32.8 | -43.0 | 26.0 % | DC 0.224 |
| same | 10 | -30.5 | -9.9 | -14.9 | -18.8 | -22.1 | 40.2 % | DC 0.272: even content **falls** with drive |
| `sin(π*g*x/2)` | 1 | — | -18.3 | -48.0 | -84.5 | -125.7 | 12.2 % | equals `2*J_n(π*g/2)`, n odd |
| `sin(π*g*x/2)` | 3 | — | +3.2 | -2.0 | -17.2 | -38.1 | 165 % | the fundamental collapses (folding) |
| triangle fold | 3 | — | +3.0 | -4.4 | -13.2 | -33.2 | 156 % | |
| full-wave `|x|` | 1 | H2 = ref | — | H4 -14.0 | H6 -21.3 | H8 -26.4 | — | even only, no H1 |
| half-wave `max(x,0)` | 1 | -7.4 | — | H4 -21.4 | H6 -28.8 | H8 -33.9 | — | DC = 1/π = 0.318, H1 = 0.5 |

- **Analytic checks.** Each row matches a closed form [ESTABLISHED math; computed here]:
  - Cubic at g = 1: `sin - sin^3/3 = (3/4)*sin θ + (1/12)*sin 3θ`, so H3/H1 = 1/9 = -19.08 dB.
  - Sine shaper (Jacobi-Anger, [DLMF §10.12](https://dlmf.nist.gov/10.12)): `sin(β*sin θ) = 2*Σ J_(2k+1)(β)*sin((2k+1)θ)`. At β = π/2 this gives H1 = 1.134 and H3 = -18.3 dB, both reproduced. This identity links the sine folder to FM theory: the significant harmonics extend to about β + 1.
  - Full-wave rectifier: `|sin θ| = 2/π - (4/π)*Σ cos(2kθ)/(4k^2 - 1)`, so H4/H2 = 1/5 = -14.0 dB.
  - Half-wave rectifier: `max(sin, 0) = 1/π + (1/2)*sin θ - (2/π)*Σ cos(2kθ)/(4k^2 - 1)`, so H2/H1 = -7.4 dB.
- **Roll-off law for analytic curves** [ESTABLISHED theorem, numerically confirmed here]. For tanh, the nearest singularities are at ±iπ/2. A sine of effective amplitude `A_eff = g*A` gives harmonics decaying like rho^(-n), with `rho = (π/2 + sqrt(π²/4 + A_eff²))/A_eff`. Predictions against the computed table:
  - A_eff = 1: rho = 3.433, i.e. 10.7 dB per harmonic index or 21.4 dB per odd step. Computed: 21.4-21.6 dB.
  - A_eff = 3: 8.72 dB per odd step. Computed: 8.7-8.8 dB.

  The same reasoning applies to arctan and `x/sqrt(1+x^2)`, which have singularities at ±i (rho = 2.414 at A_eff = 1). The arctan steps computed here (19.7, 18.2, 17.5, 17.1 dB) approach that 15.3 dB asymptote slowly. **Consequence:** for tanh, the only roll-off control is the effective drive. "Hardness" needs a second curve family.
- **Power-law tails for piecewise curves** [ESTABLISHED Fourier theory; computed here]. If f has a jump in its k-th derivative inside the signal range (a transversal crossing), the harmonics decay as n^-(k+1). Fitted odd-harmonic slopes over H21-H61 at g = 3:

| Curve | Smoothness | Fitted slope | Theory |
|---|---|---|---|
| hard clip | C0 | -11.7 dB/oct | -12 |
| `x/(1+|x|)` (curvature jump at 0) | C1 | -17.3 | -18 |
| JOS cubic | C1 | -16.3 | -18 |
| C1 quadratic knee | C1 | -18.9 | -18 |
| C2 "smoothstep" knee | C2 | -26.7 | -24 asymptotically |
| tanh | analytic | -114.7 (geometric, not a power law) | — |

  The rational `x/(1+|x|)` is therefore a high-aliasing choice even at low drive, despite looking "soft".
- **Adjustable-knee designs** [HYPOTHESIS: our design. Closed forms checked numerically here: max |dF/dx - f| = 2e-10, F continuous]. Threshold t in [0, 1), knee width `w = 2(1 - t)`, ceiling 1, unit slope at the origin, and f odd (so F is even):
  - **C1 quadratic knee:** `f = sgn(x)*{ |x| if |x| <= t; t + v - v^2/(2w) if v = |x| - t is in (0, w); 1 if |x| >= t + w }`. Its antiderivative is `F = x^2/2`, then `t^2/2 + t*v + v^2/2 - v^3/(6w)`, then `t^2/2 + t*w + w^2/3 + (|x| - t - w)`.
  - **C2 smoothstep knee** (f' falls from 1 to 0 along the smoothstep curve `1 - (3r^2 - 2r^3)`): `f = sgn(x)*{ |x|; t + w*(r - r^3 + r^4/2), r = v/w; 1 }`. Its antiderivative is `F = x^2/2`, then `t^2/2 + t*v + w^2*(r^2/2 - r^4/4 + r^5/10)`, then `t^2/2 + t*w + 0.35*w^2 + (|x| - t - w)`.
  - As t -> 1 both knees approach the hard clip. Below the threshold t they are perfectly clean. Second antiderivatives are also piecewise polynomials, so second-order ADAA is exact.
- **Asymmetry and drive interact** [ESTABLISHED math, derived and checked numerically here].
  - With the bias added **after** the gain (`tanh(g*x + b)`), H2 falls as drive rises: -19.7, -21.1 and -30.5 dB at g = 1, 3 and 10. The clipped wave tends to a 50 % duty square, whose even harmonics vanish.
  - With the bias added **before** the gain (`u = g*(x + β)`), the zero crossings move to a fixed phase. The hard-limited wave has duty `D = 1/2 + arcsin(β)/π` and `|H2/H1| = |cos(π*D)| = |β|` exactly.
  - Computed: β = 0.1, 0.3 and 0.5 give H2/H1 = -20.0, -10.5 and -6.0 dB at g >= 10, within 0.1 dB of 20*log10|β|. At g = 3 they are within 0.4-1.5 dB, for both hard clip and tanh.
  - Asymmetric ceilings alone (different positive and negative clip levels) give only DC plus odd harmonics in the extreme-drive limit. Even harmonics then come from unequal conduction angles in the transition region.
- **Folders** [ESTABLISHED; computed here]. Folders are non-monotonic in drive: harmonics overtake the fundamental (H3 at +3 dB for g = 3). The sine folder is an entire function with Bessel amplitudes, so its bandwidth is about (π*g/2 + 1) harmonics. The triangle fold has a -12 dB/oct tail and needs ADAA plus 4x-8x oversampling.
- **Aliasing budget** [HYPOTHESIS: rule of thumb derived from the decay laws]. Example: tanh at A_eff = 3 has H11 at -48 dB, so about 6 more odd steps (H23) are needed to reach -100 dB. A 5 kHz fundamental then needs content up to about 115 kHz handled before decimation. Power-law curves never fall below the noise floor quickly: hard clip and C1 shapes should default to ADAA plus at least 2x oversampling, which the Esqueda and Holters results support.
- **ADAA engineering** [HYPOTHESIS]:
  - Implement drive and bias as an input mapping `x = g*(u + β)` and output gain as post-scaling. F then stays fixed while parameters are modulated.
  - Shape parameters (t, smoothness, asymmetry) change F. Smooth them slowly or crossfade two ADAA instances.
  - F grows like x²/2 and like |x|, so the difference quotient suffers float32 cancellation at high drive. Compute it in double precision and use a tolerance scaled to |x|.

### Gaps
- Bilbao et al. 2017: the dB SNR figures for first-order versus higher-order ADAA were not retrieved (the core.ac.uk copy returned HTTP 403). The Parker, Zavalishin & Le Bivic 2016 paper was not read directly.
- No published, cross-curve CPU benchmarks (ns per sample for tanh, rational, Lambert-W, polynomial) were found. They must be measured on the target hardware.
- No perceptual study was found linking knee smoothness (C0/C1/C2) to preference. The roll-off differences are physical facts, but their audibility is untested.

## 2. Chebyshev waveshaping and even/odd decomposition

### Takeaway
Chebyshev waveshaping gives exact harmonic control for exactly one case: a single sinusoid at the reference amplitude, because `T_k(cos θ) = cos(kθ)`. Away from that amplitude, `T_k` produces lower harmonics too (a T3 shaper behaves like a cubic soft saturator below full scale) plus DC from the even-order terms. Multitone input produces intermodulation (IM) products whose orders are bounded by the polynomial degree. Splitting any curve into even and odd parts is exact and cheap. The odd part yields only odd harmonics and odd-order IM; the even part yields DC, even harmonics and even-order IM, including difference tones below the input frequencies.

### Cited Findings
- [PAPER: M. Le Brun, "Digital Waveshaping Synthesis", JAES 27(4):250-266, April 1979] Describes waveshaping synthesis as economical and flexible to implement digitally (AES abstract). Secondary summaries add that the shaping function is a sum of first-kind Chebyshev polynomials, where the k-th polynomial maps a unit-amplitude sinusoid to its k-th harmonic. — [AES e-library](https://www.aes.org/e-lib/browse.cfm?elib=3212); [Columbia "Music and Computers"](https://sites.music.columbia.edu/cmc/MusicAndComputers/chapter4/04_06.php)
- [PAPER: D. Arfib, "Digital Synthesis of Complex Spectra by Means of Multiplication of Nonlinear Distorted Sine Waves", JAES 27(10):757-768, 1979] Independent, contemporaneous work, as cited in the reference list of Pakarinen & Yeh 2009. — [Source](https://muse.jhu.edu/article/266412)
- [ESTABLISHED] `T_n(cos θ) = cos(nθ)`. — [DLMF §18.5](https://dlmf.nist.gov/18.5)
- [PAPER: M. Puckette, *The Theory and Technique of Electronic Music*, §5.3] With the index (input amplitude) at 1, a degree-5 Chebyshev polynomial yields a pure 5th harmonic. Other index values give mixtures that also contain the 1st and 3rd harmonics. A Chebyshev design therefore fixes the mix only at index 1, which misses waveshaping's main appeal: spectra that evolve with the index. A higher index gives more weight to higher-power terms and moves energy from the fundamental to the upper partials. (Summary from search results; the page itself returned a certificate error.) — [node84](https://msp.ucsd.edu/techniques/latest/book-html/node84.html); [node85](https://msp.ucsd.edu/techniques/latest/book-html/node85.html)
- [PAPER: Pakarinen & Yeh 2009, summarising Fernández-Cid & Quirós, "Distortion of Musical Signals by Means of Multiband Waveshaping", J. New Music Research 30(3), 2001] Multiband waveshaping:
  - A filterbank splits the input and each band gets its own static nonlinearity, so only narrow-band signals reach each shaper and intermodulation is minimised.
  - Chebyshev polynomials set each harmonic amplitude, but only for a unit-amplitude pure sinusoid. For sinusoids, aliasing can be avoided by not synthesising the highest harmonics.
  - The band level is normalised to [-1, 1] before the polynomial and restored afterwards by multiplying by the level.
  - Dynamic behaviour is imitated by crossfading two polynomials according to the band level.
  - The authors claim it works for narrow-band, not only sinusoidal, input. The direct path is delayed to match the filterbank.

  — [Source](https://muse.jhu.edu/article/266412)
- [PAPER: Pakarinen & Yeh 2009, summarising Gustafsson et al., US 2004/0258250] Polynomial coefficients are interpolated from stored sets according to signal energy over the last few milliseconds. Separate sets for rising and falling input emulate hysteresis. Chebyshev polynomials are suggested to avoid aliasing, and because their approximation is most accurate near ±1, i.e. near saturation. — [Source](https://muse.jhu.edu/article/266412)
- [PAPER: Burrascano, Di Schino & Versaci, Applied Sciences 14(20):9259, 2024] The matrix whose rows are the coefficients of T0...T5 (`[1]`, `[0 1]`, `[-1 0 2]`, `[0 -3 0 4]`, `[1 0 -8 0 8]`, `[0 5 0 -20 0 16]`) converts between power-series (Hammerstein-branch) terms and harmonic responses in swept-sine identification. — [Source](https://www.mdpi.com/2076-3417/14/20/9259)

### Inferences
- **Amplitude dependence** [ESTABLISHED math; computed here]:
  - In `T_n(a*cos θ)`, the n-th harmonic has amplitude exactly `a^n`. Lower harmonics n-2, n-4, ... appear with amplitude-dependent coefficients that cancel only at a = 1. Example: `T3(a*cos θ) = a^3*cos 3θ + 3(a^3 - a)*cos θ`.
  - Computed H3/H1 for a T3 shaper: only H3 at a = 1; -9.9 dB at a = 0.7; -19.1 dB at a = 0.5; -33.1 dB at a = 0.25.
  - A designed mix `T1 + 0.5*T2 + 0.25*T3` gives exactly H2 = -6.0 and H3 = -12.0 dB at a = 1. At a = 0.5 it gives H2 = -4.9 and H3 = -16.9 dB relative to a much smaller H1, plus DC = 0.375, because `T2(0) = -1`. **Subtract `T_k(0)` and DC-block.**
- **Bandwidth** [ESTABLISHED]. A degree-N polynomial maps an input band [0, f_max] into [0, N*f_max]. It is alias-free if `fs_os/2 >= N*f_max`. This is the only shaper class with a hard bandwidth bound, which makes it attractive inside the Exciter and for harmonic "designers".
- **Multitone input** [ESTABLISHED math; computed here]. A degree-N polynomial produces `m*f1 + n*f2` with |m| + |n| <= N. f_o creates only odd-order products and f_e only even-order ones. Computed with two tones (1000 and 1300 Hz, 0.5 each) through `tanh(g*x)`:
  - Symmetric, g = 1: 2f1-f2 and 2f2-f1 at -25.8 dB re f1; f2-f1 (300 Hz) and f1+f2 below -220 dB, i.e. absent.
  - With bias `tanh(g*x + 0.3) - tanh(0.3)`: f2-f1 and f1+f2 appear at -18.9 dB (g = 1) and -17.5 dB (g = 3).

  "Even-harmonic warmth" on chords therefore costs low-frequency difference tones. Multiband processing (Fernández-Cid & Quirós) is the documented countermeasure.
- **Exact even/odd split at run time** [math ESTABLISHED; usefulness is a HYPOTHESIS]. For any memoryless stage, evaluate f(x) and f(-x), then `y_e = (f(x) + f(-x))/2` and `y_o = (f(x) - f(-x))/2`. This separates even-order from odd-order distortion exactly, for arbitrary music, at twice the shaper cost. It enables independent Even and Odd gains (`y = G_o*y_o + G_e*y_e`, DC-blocked) and a meter of even/odd distortion energy. This is an explainable building block for ZHIA.
- **Envelope-normalised Chebyshev** [HYPOTHESIS]. `y = E*Σ w_k*[T_k(x/E) - T_k(0)]` is a time-varying shaper. Envelope ripple produces modulation sidebands, so follower time constants trade sideband level against transient tracking. It is exact only while one partial dominates the band and x/E reaches 1, which is why it suits narrow bands.

### Gaps
- The full texts of Le Brun and Arfib were not accessed (AES paywall). Puckette's pages are cited from search snippets.
- No perceptual or quantitative study was found of Chebyshev "harmonic designers" on complex music (IM audibility, envelope-sideband audibility).

## 3. Systems with memory: Volterra, block models, dynamic bias, blocking, sag, envelope-dependent curves, feedback shapers

### Takeaway
Real analog distortion has memory. Coupling and bypass capacitors and grid conduction make the curve depend on signal history (bias shift, blocking, sag, hysteresis). There are three practical model classes:
- **Block models** (Hammerstein, Wiener, Wiener-Hammerstein, and the generalized polynomial Hammerstein, identifiable with exponential sweeps) are cheap and identifiable, but the nonlinearity inside them is static.
- **Envelope- or bias-dependent ("dynamic") waveshapers** are cheap and explainable, but not physically exact.
- **Circuit ODE or state-space solvers** are accurate but costly, and they need implicit integration.

Volterra series fit weak nonlinearities only. Any feedback loop around a nonlinearity needs explicit design for uniqueness and stability.

### Cited Findings
- [PAPER: Pakarinen & Yeh 2009] Sources of memory and dynamics in tube circuits:
  - Capacitances throughout the circuit rule out an accurate static model.
  - Large transients can drive the grid positive. Grid current then flows and can cut the tube off ("blocking distortion"). Grid current charging the coupling capacitor shifts the bias dynamically, so transient distortion varies over time.
  - The cathode resistor sets the bias through feedback. The bypass capacitor responds slowly to amplitude changes, which makes the distortion depend on signal history.
  - Miller capacitance acts as a low-pass filter.
  - Class-AB push-pull stages add crossover distortion. Supply "sag" under large bursts adds dynamic-range compression.
  - The output transformer adds distortion and hysteresis, and the loudspeaker is itself nonlinear.
  - Plate current depends on both Vgk and Vpk, so the transfer curve requires solving implicit equations.

  — [Source](https://muse.jhu.edu/article/266412)
- [PAPER: Pakarinen & Yeh 2009] Ad hoc dynamic waveshapers:
  - Kuroki & Ito (Yamaha, US 5,841,875): a lookup-table stage whose input DC offset follows the input envelope. A preamp is a cascade of stages with sign inversion, and because the offsets are history-dependent, the cascade **cannot** be merged into one table. Push-pull is modelled with two opposite-sign stages in parallel, and crossover distortion through DC offsets.
  - Karjalainen et al. (JAES 54(10), 2006): a Vgk-to-Vp table that includes grid current; bias variation via a feedback loop; a low-pass at the grid input (grid resistor plus Miller capacitance); a high-pass interstage DC block; three stages in series.
  - Gustafsson et al.: coefficients that depend on energy and direction.
  - Pritchard: two distortion blocks with EQ between them. The first has a polarity-controlled high-pass and an asymmetric curve for mainly even harmonics; the second adds even and odd harmonics and sag through a dynamic nonlinearity.
  - Gallo: the cathode-voltage ODE solved with 4th-order Runge-Kutta (RK4).
  - Toyama: signal-dependent scaling, so small signals are also distorted. This adds harmonics at any level but does not resemble tube behaviour.

  — [Source](https://muse.jhu.edu/article/266412)
- [PAPER: Pakarinen & Yeh 2009] Volterra series are a multidimensional convolution with kernels, with cost growing rapidly with nonlinearity order. They are used for weakly nonlinear systems: real-time 2nd-order loudspeaker linearisation (Katayama & Serikawa 1997) and 3rd-order Moog-filter nonlinearities (Hélie, DAFx-06). They are not preferred for strongly clipping guitar distortion. Related methods:
  - Farina, Bellini & Armelloni's nonlinear convolution (AES 110th Convention, 2001, paper 5359) and Abel & Berners' sweep technique (AES 121st Convention, 2006) identify a subclass of Volterra systems from frequency sweeps.
  - Dynamic convolution (Kemp patent) needs large storage and fails for dynamic nonlinearities.

  — [Source](https://muse.jhu.edu/article/266412)
- [PAPER: Novák, Simon, Kadlec & Lotton, "Nonlinear System Identification Using Exponential Swept-Sine Signal", IEEE Trans. Instrum. Meas. 59(8):2220-2229, 2010] Identification with an exponential sweep and nonlinear convolution, using a nonparametric generalized polynomial Hammerstein model (power series, each branch followed by a linear filter). The unknown filters are estimated in one pass. A companion EURASIP JASP 2010 paper applies the method to overdrive pedals. — [HAL record](https://hal.archives-ouvertes.fr/hal-02504286); [EURASIP](https://link.springer.com/article/10.1155/2010/793816)
- [PAPER: Burrascano et al. 2024] The k-th harmonic impulse response appears shifted by `Δt_k = L*ln(k)` (their Eq. 7). Branch filters follow from the harmonic responses through the Chebyshev-type matrix above. The method assumes fading memory, excludes chaotic systems and non-smooth inputs, and extrapolates reliably only toward **lower** amplitudes. The fetched text defines L for the sweep rate in a way that may be garbled; see Inferences. — [Source](https://www.mdpi.com/2076-3417/14/20/9259)
- [PAPER: Pakarinen & Yeh 2009] Numerical integration around nonlinearities:
  - Yeh et al. (Computer Music Journal 32(2):23-42, 2008) found that circuits generally need implicit ODE methods (backward Euler, trapezoidal rule) to avoid numerical instability at typical audio rates, solved iteratively (Newton-Raphson).
  - Yeh & Smith (DAFx-08) recast circuits as recursive state-space systems with a static multidimensional nonlinearity inside the feedback loop.
  - Huovilainen's Moog model (DAFx-04) puts the nonlinearity inside a forward-Euler filter loop.

  — [Source](https://muse.jhu.edu/article/266412)
- [PAPER: Holters DAFx-19] Antialiasing inside feedback loops:
  - The half-sample delay of ADAA is a problem inside feedback loops. Holters compensates by designing the system at `f̃s = (2/3)*fs`, which turns the unit delay into a 1.5-sample delay.
  - The modified transfer function is evaluated on or outside the unit circle, so a stable H(z) stays stable. However, the response can be distorted at high frequencies; for example, a high-Q allpass can acquire a notch.
  - The method requires the nonlinearity's argument to be a scalar. A delay-free loop is handled by treating its solution as the nonlinearity.

  — [Source](https://www.hsu-hh.de/ant/wp-content/uploads/sites/699/2020/10/DAFx2019_paper_4.pdf)

### Inferences
- **What block models cannot do** [ESTABLISHED, from the model structure]. In Hammerstein, Wiener and generalized polynomial Hammerstein models, each nonlinear branch is static, followed or preceded by a linear filter. They therefore cannot represent bias that depends on signal history (blocking, sag), hysteresis, or a curve that changes with level over time. The fading-memory and extrapolation limits reported by Burrascano et al. are consistent with this. Swept-sine identification is excellent for **measuring** a ZYGOTE engine and for regression tests. It is not suitable as the core model of a dynamic Driver.
- **Sweep time constant** [HYPOTHESIS, from dimensional analysis]. `Δt_k = L*ln(k)` is dimensionally consistent only if L is a time constant, i.e. `L = T/ln(f2/f1)` for a sweep from f1 to f2 over T seconds. Check this against Novák et al. before implementing.
- **Stability of feedback waveshapers** [ESTABLISHED math, derived]:
  - **Explicit loop**, `y[n] = f(x[n] + k*y[n-1])`: bounded whenever f is bounded. A fixed point u* is locally stable if `|k*f'(u*)| < 1`. Above that, period doubling and chaotic behaviour are possible. With tanh (|f'| <= 1), |k| < 1 guarantees contraction.
  - **Delay-free loop**, `y = f(x + k*y)`: unique solution, with fixed-point iteration converging, if `|k|*sup|f'| < 1` (Banach). For negative feedback with a monotonic increasing f, `y = f(x - k*y)` with k > 0 always has a unique solution, because `y - f(x - k*y)` is strictly increasing in y. Newton iteration then converges quickly from the previous sample's solution.
  - Safeguards: cap iterations, fall back to the previous value, clamp k, use double precision.
- **Dynamic-bias model** [HYPOTHESIS: a controlled approximation inspired by the mechanisms above]. Per stage:
  - Conduction excess: `c[n] = max(0, u[n] - u_th)`.
  - Envelope: `e[n] = e[n-1] + (c[n] > e[n-1] ? a_att : a_rel)*(c[n] - e[n-1])`, where a_att and a_rel are one-pole coefficients derived from the attack and release times.
  - Bias update: `b[n+1] = b0 - κ*e[n]`, clamped to [b_min, b_max].
  - This is one-sample explicit feedback, so it has no delay-free loop. It is bounded because e is a low-passed, bounded quantity. Large κ produces "blocking"-like gating.
  - Time constants (attack about 0.5-10 ms, release about 20-500 ms) are design choices, not measured tube data.
- **Sag** [HYPOTHESIS]. Compute a headroom scale `h[n] = 1/(1 + σ*E_out[n-1])` from a slow envelope of output power, then apply `y = h*f(u/h)`. Small-signal gain is preserved while the ceiling drops, i.e. program-dependent compression.

### Gaps
- The Aiken articles cited by Pakarinen & Yeh (on blocking, sag and Miller capacitance) were not accessed, and no measured time constants for blocking or sag were found.
- The full Novák papers were not accessed (HAL served an anti-bot page; Springer redirected to login), so the exact sweep formula is unverified here.
- No quantitative Volterra cost tables were retrieved.

## 4. Circuit-inspired models: diode clipper, transistor stages, triodes and WDF, tape hysteresis, emphasis and losses, transformers

### Takeaway
Several circuit families are documented well enough to implement from equations:
- **Diode clipper** (RC plus anti-parallel diodes): a stiff ODE with a sinh nonlinearity, solvable with implicit trapezoidal integration, a precomputed table and stateful ADAA.
- **Lambert-W closed forms** for some transistor and diode folders (Lockhart, Serge), validated against SPICE within 1 mV.
- **Jiles-Atherton (JA) hysteresis**, usable for transformers and tape, recast as a time-domain ODE.
- **Wave digital filter (WDF) and nodal state-space frameworks** for whole stages.

Transformers saturate first at low frequencies, because flux is the time integral of voltage. Tape adds hysteresis, emphasis filters and speed-dependent playback losses. Cost rises from closed forms (low), to tables plus Newton-Raphson (moderate), to JA with RK4 or Newton-Raphson plus oversampling (high). "Validated" applies only to the paper's specific circuit and assumptions.

### Cited Findings
- [PAPER: Yeh, Abel & Smith, "Simulation of the Diode Limiter in Guitar Distortion Circuits by Numerical Solution of Ordinary Differential Equations", DAFx-07] An accurate diode-limiter simulation requires solving a nonlinear ODE. Stiffly stable integrators (backward Euler, trapezoidal rule, 2nd-order BDF) allow relatively low sampling rates, at the cost of accuracy and aliasing (abstract). — [Source](https://dafx.de/paper-archive/details/pjj7lul37xFyy74-VjhoYw)
- [PAPER: Yeh, Abel & Smith, "Simplified, Physically-Informed Models of Distortion and Overdrive Guitar Effects Pedals", DAFx-07, pp. 189-196] The main distortion mechanism of the studied Distortion and Tube Screamer-type pedals is a diode clipper with an embedded low-pass filter, a nonlinear ODE that is expensive to solve in real time (abstract). — [Source](https://dafx.de/paper-archive/details/mIq7vlQKu6pUlF467vvhgw)
- [PAPER: Holters DAFx-19] Diode clipper with R = 1 kΩ and C = 33 nF:
  - From Kirchhoff's and Ohm's laws, `y = u - R*C*dy/dt - R*iD`, with `iD = 2*Is*sinh(y/vT)` (Is = 1 fA, vT = 25 mV).
  - The trapezoidal rule with canonical states gives the implicit equation `y(n) = p(n) - 2*R*C*fs*y(n) - 2*R*Is*sinh(y(n)/vT)`, with `p(n) = x(n-1) + u(n)` and state update `x(n) = -x(n-1) + 4*R*C*fs*y(n)`.
  - The solution `y = f_y(p)` and its antiderivative were precomputed at 1024 points with cubic interpolation.
  - Test: a 10 V sinusoid at 1244.5 Hz. Antialiasing only the output equation gave little benefit, plus up to 10 dB attenuation of the higher harmonics at 44.1 kHz. Antialiasing the state update as well, at 88.2 kHz, left low-frequency aliasing comparable to an unmodified model at 220.5 kHz (5x).
  - A Tube Screamer-like circuit (three diodes, solved with ACME.jl after dimension reduction to a scalar argument) behaved similarly.

  — [Source](https://www.hsu-hh.de/ant/wp-content/uploads/sites/699/2020/10/DAFx2019_paper_4.pdf)
- [PAPER: Holters DAFx-19, references] Further circuit models: an SD-1 overdrive emulation by physical modelling (Holters, Dempwolf & Zölzer, AES 131st Convention, 2011); a WDF case study of the Bassman 5F6-A preamp family (Dunkel, Rest, Werner, Olsen & Smith, DAFx-16, pp. 263-270); and a Buchla 259 wavefolder model (Esqueda et al., DAFx-17, pp. 192-199). — [Source](https://www.hsu-hh.de/ant/wp-content/uploads/sites/699/2020/10/DAFx2019_paper_4.pdf)
- [PAPER: Esqueda et al. 2017] Transistor stages can be reduced with Ebers-Moll and Shockley models to Lambert-W closed forms, with SPICE agreement below 1 mV (see section 1). — [Source](https://www.mdpi.com/2076-3417/7/12/1328)
- [PAPER: Pakarinen & Yeh 2009] Circuit frameworks:
  - Wave digital filters (Fettweis, Proc. IEEE 74(2):270-327, 1986) map circuit elements to modular adaptors.
  - Karjalainen & Pakarinen (ICASSP 2006) built a real-time WDF tube stage, using a 2-D lookup table for bias variation and neglecting grid current.
  - Yeh & Smith (DAFx-08) showed efficient WDF models of a bright switch and a two-capacitor diode clipper.
  - Barriers: instantaneous feedback loops between parts of a circuit, and topologies such as bridges.
  - Modified nodal analysis (MNA, as in SPICE) solves sparse systems with empirical O(N^1.4) cost.
  - The 2009 conclusion: true physics-based real-time amplifier models were still to come. This is dated.

  — [Source](https://muse.jhu.edu/article/266412)
- [PAPER: Holters & Zölzer, "Circuit Simulation with Inductors and Transformers Based on the Jiles-Atherton Model of Magnetization", DAFx-16] The JA model:
  - `M = M_rev + M_irr` and `M_rev = c*(M_an - M_irr)`.
  - `M_an = Ms*L((H + α*M)/a)`, with the Langevin function `L(x) = coth(x) - 1/x`.
  - `dM/dH = (1 - c)*δ_M*(M_an - M)/((1 - c)*δ*k - α*(M_an - M)) + c*dM_an/dH`. Here δ = ±1 is the direction of dH/dt, and δ_M switches off the irreversible term when δ and (M_an - M) have opposite signs.
  - It is rewritten with time derivatives only (`dM/dt = (dM/dH)*(dH/dt)`), with state [H, M].
  - Electrical coupling: Faraday's law `v_k = n_k*dΦ/dt` with `Φ = μ0*A*(H + M)`, and H from Ampère's law on a thin toroid.
  - Numerics: a truncated Taylor series for L near zero (`L ≈ x/3` for |x| < 1e-4; `L' ≈ 1/3`), plus scaling of the residual (about 1e-4/Ms) for Newton convergence.
  - Parameters. Jiles & Atherton 1986: Ms = 1.6e6 A/m, a = 1.1e3 A/m, α = 1.6e-3, k = 4.0e2, c ≈ 0.17. Deane 1994: Ms = 2.75e5 A/m, a = 14.1 A/m, α = 5e-5, k = 17.8, c = 0.55, A = 4.54e-5 m², n = 230 turns.
  - Results: hysteresis loops matched JA 1986, Fig. 12. Under constant voltage, current grows ever faster as the core saturates. A simplified output-transformer stage (230:23 turns, 10 Ω source and load, 5 V drive, fs = 44.1 kHz) scales almost ideally at 1 kHz but is strongly nonlinear at 100 Hz.

  — [Source](https://www.hsu-hh.de/ant/wp-content/uploads/sites/699/2017/10/Holters_jamodel_DAFx16.pdf)
- [PAPER: Holters & Zölzer 2016, references] Further magnetics references:
  - Jiles & Atherton, J. Magn. Magn. Mater. 61:48-60, 1986.
  - Jiles, Thoelke & Devine, IEEE Trans. Magn. 28(1):27-35, 1992 (parameter fitting).
  - Deane, IEEE Trans. Magn. 30(5):2795-2801, 1994.
  - Macak & Schimmel, push-pull tube power-amp simulation, DAFx-11.
  - de Paiva, Pakarinen, Välimäki & Tikander, real-time audio transformer emulation, EURASIP JASP 2011.

  The CHOW Tape manual cites the 1984 JA paper instead. Both 1984 and 1986 versions exist; the 1984 details were not verified here. — [Source](https://www.hsu-hh.de/ant/wp-content/uploads/sites/699/2017/10/Holters_jamodel_DAFx16.pdf)
- [PAPER: J. Chowdhury, "Real-Time Physical Modelling for Analog Tape Machines", DAFx-19] Builds a tape-machine model from basic physical principles and implements a real-time model of a Sony TC-260 (abstract only; the full text was unreachable). — [Source](https://dafx.de/paper-archive/details/Z5Ow_E5YHVxvndTAyeEuzA)
- [VENDOR DOC: CHOW Tape user manual, based on the DAFx-19 paper; GPLv3 product] Signal flow: input gain → filters → pre-emphasis ("Tone") → compression → hysteresis → post-emphasis → chew → degrade → wow/flutter → loss → output gain → dry/wet.
  - Hysteresis uses the JA model. Drive sets the amplification into hysteresis, Saturation lowers the saturation point, and Bias is the inaudible high-frequency bias signal. Lower bias widens the loop and produces the "deadzone" of under-biased tape.
  - Solver options: RK2, RK4, 4- and 8-iteration Newton-Raphson, and a cheaper "State Transition Network" approximation of NR8, which distorts more harshly. Runge-Kutta solvers are cheaper but less accurate than Newton-Raphson.
  - Loss filters model playhead spacing, tape thickness and playhead gap, all dependent on tape speed (3.75, 7.5, 15 and 30 ips).
  - More oversampling improves aliasing and noise at a CPU cost.

  — [Source](https://ccrma.stanford.edu/~jatin/chowdsp/Products/ChowTapeManual.pdf)
- [ESTABLISHED, via patent texts] Wallace spacing loss in playback: `Ls[dB] = 54.6*d/λ`, where d is the head-to-medium spacing and λ the recorded wavelength. 54.6 = 2π*20*log10(e). — [USPTO 10229708](https://image-ppubs.uspto.gov/dirsearch-public/print/downloadPdf/10229708); [USPTO 7852581](https://image-ppubs.uspto.gov/dirsearch-public/print/downloadPdf/7852581)
- [PAPER: "Neural modeling of magnetic tape recorders", arXiv:2305.16862 (2023); authors not verified in this session] Tape sound decomposes into hysteretic magnetisation, record and playback head filtering, wow-and-flutter time variation, and noise (search-level summary). — [Source](https://arxiv.org/pdf/2305.16862v1.pdf)

### Inferences
- **Diode clipper ODE** [ESTABLISHED, rearranged from the cited equations]: `dy/dt = (u - y)/(R*C) - (2*Is/C)*sinh(y/vT)`. It behaves as a one-pole low-pass (fc = 1/(2πRC) ≈ 4.82 kHz for 1 kΩ and 33 nF) with a sinh-law soft clamp. Its clamp voltage scales with vT*ln(I/Is), so changing Is or the ideality factor changes the "diode type" knee. The anti-parallel pair is symmetric, so it produces odd harmonics only. An asymmetric diode count or type adds even harmonics.
- **Transformer low-frequency saturation** [ESTABLISHED physics, consistent with Holters & Zölzer's 100 Hz vs 1 kHz result]. For `v = V*sin(ωt)`, flux amplitude is `V/(N*ω)`. Halving the frequency doubles the flux, so the voltage at which saturation begins is proportional to frequency.
- **Speed-dependent spacing loss** [ESTABLISHED, rearranged]. With `λ = v_tape/f`, the spacing loss is `54.6*d*f/v_tape` dB, linear in frequency. Example: d = 1 µm at 7.5 ips (19.05 cm/s) gives about 2.9 dB at 10 kHz. That equals 1.4 dB at 15 ips and 5.7 dB at 3.75 ips.
- **Cost classes** [HYPOTHESIS, a qualitative ranking from the sources]:
  - Static curves and closed-form Lambert-W (with Fritsch iteration): low.
  - Diode clipper via table and stateful ADAA: low to moderate. Via per-sample Newton-Raphson: moderate.
  - Single-nonlinearity WDF stage: moderate.
  - JA hysteresis with RK4 or Newton-Raphson at 2x-4x oversampling: high.
  - Full MNA or nodal circuit of an amplifier: high.
  - High-order Volterra: prohibitive for strong nonlinearity.
- **What counts as validated** [HYPOTHESIS: a labelling policy for ZYGOTE docs]:
  - The Lockhart and Serge closed forms are validated against SPICE (< 1 mV) for those topologies.
  - The diode clipper is exact under ideal components and the Shockley law.
  - The JA implementation is validated on hysteresis loops against literature parameters.
  - A complete "tape" or "transformer" chain is only a physically based approximation until it is fitted to measurements of a specific device.
  - "Triode-like" or "tape-like" static curves are controlled approximations and must not be marketed as models.

### Gaps
- The full text of Chowdhury's tape paper was unreachable (the dafx.de PDF timed out and the original conference domain no longer resolves). Its exact record/playback equations, gap and thickness loss formulas, head-bump model and CPU figures are **unverified**. No reliable source on "head bump" was found.
- No primary source was retrieved for transistor fuzz stages, or for Koren-type or Child-Langmuir triode equations. Later WDF work on multiple or multiport nonlinearities (for example Werner et al., DAFx-15) was not retrieved.
- No measured CPU costs per sample for JA solvers or WDF stages were found.

## 5. Bit reduction, sample-rate reduction, ring modulation and FM/PM distortion

### Takeaway
These effects are exactly describable:
- A quantizer is a staircase nonlinearity. Its error behaves like noise for busy signals, but on periodic or low-level signals it becomes harmonic distortion.
- Sample-and-hold rate reduction is decimation without an antialiasing filter followed by zero-order-hold (ZOH) reconstruction. It produces aliasing plus sinc-shaped droop and images.
- Ring modulation shifts every partial to f ± fc, which is inharmonic unless fc is a multiple of f0.
- FM/PM spreads each partial into Bessel-weighted sidebands.

None of these needs a "model". They need precise math, band-limiting choices and honest labelling.

### Cited Findings
- [ESTABLISHED] For an ideal N-bit quantizer and a full-scale sine, SNR = 6.02*N + 1.76 dB (W. Kester, Analog Devices tutorial MT-001; not re-fetched in this session). — [Source](https://www.analog.com/media/en/training-seminars/tutorials/MT-001.pdf)
- [ESTABLISHED] A zero-order hold has frequency response `H(f) = T*sinc(f*T)*exp(-iπfT)` (normalised sinc). — [Source](https://en.wikipedia.org/wiki/Zero-order_hold)
- [ESTABLISHED] FM synthesis: J. M. Chowning, "The Synthesis of Complex Audio Spectra by Means of Frequency Modulation", JAES 21(7):526-534, 1973 (bibliographic). The sideband amplitudes follow the Jacobi-Anger expansion `exp(i*z*cos θ) = Σ i^n*J_n(z)*exp(i*n*θ)`. — [DLMF §10.12](https://dlmf.nist.gov/10.12). The practical bandwidth is about `2*(β + 1)*fm` (Carson's rule). — [Source](https://en.wikipedia.org/wiki/Carson_bandwidth_rule)
- [PAPER: Pakarinen & Yeh 2009] "Mantissa fuzz" (Massie patent) is a bit-shifting distortion: very cheap, but hard to match to a target curve. A coefficient-modulated first-order allpass (Pekonen, DAFx-08) adds phase distortion. — [Source](https://muse.jhu.edu/article/266412)

### Inferences
- **Quantizer** [ESTABLISHED math]. `y = Δ*round(x/Δ)`, with `Δ = 2^(1-B)` for a ±1 range. A continuous B ("fractional bits") is simply a continuous Δ. Without dither, a periodic input gives a periodic error, i.e. harmonics. TPDF dither turns it back into noise. (The standard reference, Lipshitz, Wannamaker & Vanderkooy, JAES 1992, was **not verified** in this session.) The staircase has a piecewise-linear antiderivative, so ADAA could optionally make a "clean" crusher. [HYPOTHESIS]
- **Sample-rate reduction** [ESTABLISHED math]. Holding every M-th sample folds any content above fs/(2M). The ZOH droop at the new Nyquist frequency is `2/π`, i.e. -3.92 dB, with images at k*fs/M ± f. A non-integer M via a phase accumulator adds timing jitter, which is itself an extra aliasing and noise source. A "clean" mode can low-pass at fs/(2M) first; a "dirty" mode skips it.
- **Ring modulation** [ESTABLISHED math]. `x(t)*cos(ωc*t)` moves each partial k*f0 to |k*f0 ± fc|. The carrier should be band-limited, and products above fs/2 alias unless the stage is oversampled.
- **Self-phase or delay modulation** [HYPOTHESIS]. `y(t) = x(t - τ0 - τm*m(t))` is "phase distortion" whose sidebands follow Bessel or Carson behaviour. It is a cheap creative option with predictable bandwidth.

### Gaps
- No academic study was found on the perceptual character or aliasing of bit-crushers and sample-rate reducers. The dither and MT-001 references were not re-fetched.

## 6. Exciter and harmonic-enhancement principles

### Takeaway
The public and academic record supports one generic architecture. Extract a band with a sidechain filter, pass it through a nonlinear device (NLD) to create harmonics, filter the result to keep only the wanted band, scale it, and mix it back. For low frequencies this is the "virtual bass" principle: the missing fundamental is perceived from its harmonics. For high frequencies it is bandwidth extension: an extra octave is generated with a nonlinearity. The choice of NLD decides which harmonics appear and how much intermodulation results:
- Rectifiers give even harmonics, with level-independent ratios.
- Odd curves give odd harmonics.
- Combining them completes the harmonic series.

A phase vocoder gives precise harmonic weighting but smears transients. Hybrid systems split transients from tones.

### Cited Findings
- [PAPER: E. Larsen & R. M. Aarts, "Reproducing Low-Pitched Signals through Small Loudspeakers", JAES 50(3):147-164, 2002] Resolves the conflict between more low-frequency output and smaller enclosures using psychoacoustic effects, with nonlinear processing studied for several implementations (abstract). A related AES record states the aim as the illusion of higher bass with the same or even lower radiated low-frequency power. — [TU/e record](https://research.tue.nl/en/publications/reproducing-low-pitched-signals-through-small-loudspeakers/); [AES](https://www.aes.org/e-lib/browse.cfm?elib=11088)
- [PAPER: E. Larsen, R. M. Aarts & M. Danessis, "Efficient High-Frequency Bandwidth Extension of Music and Speech", AES 112th Convention, 2002, paper 5627] Adds an extra octave at the top of the spectrum using a nonlinearity, to repair high-frequency loss from perceptual codecs; works for music and speech (abstract). Larsen & Aarts also wrote the book *Audio Bandwidth Extension* (Wiley). Later patent citations list it as 2004 and Moliner et al. as 2005; the year was not verified against the publisher. — [AES](https://aes2.org/publications/elibrary-page/?id=11432)
- [PAPER: Moliner, Rämö & Välimäki, "Virtual Bass System with Fuzzy Separation of Tones and Transients", DAFx-20, pp. 86-93, CC BY 3.0] Background:
  - Virtual bass relies on the missing-fundamental effect (residue pitch: Schouten, Ritsma & Cardozo, JASA 1962).
  - Late-1990s patents used full- and half-wave rectifiers.
  - MaxxBass used a feedback multiplier (Ben-Tzur, AES 106th Convention, 1999; Shashoua & Glotter, US 5,930,373); Gan et al. used an amplitude modulator.
  - Oo & Gan analysed the harmonic and IM responses of NLDs (AES 124th Convention, 2008; AES 128th Convention, 2010), and Oo, Gan & Hawksford graded them perceptually (JAES 59(11):804-824, 2011).
  - Phase-vocoder virtual bass (Bai & Lin, JAES 2006) controls harmonic weights precisely and suits steady tones but smears transients. Hybrid systems include Hill & Hawksford 2010 and Mu & Gan 2012/2015.

  — [Source](https://acris.aalto.fi/ws/portalfiles/portal/51973173/Eloi2020_Virtual_bass_DAFx2020.pdf)
- [PAPER: Moliner et al. 2020] Their transient path:
  - Linear-phase FIR low-pass and high-pass filters of order 500 at the cutoff fc. In small loudspeakers fc is typically about 100-200 Hz.
  - NLD: a half-wave rectifier cascaded with a fuzz exponential ("FEXP1"). The rectifier's gaps between harmonic magnitudes do not vary with input level, but it performs poorly in IM tests, which they accept for non-tonal transients.
  - The rectifier's even harmonics can make the fundamental be heard at 2f0, an octave too high, so the odd-only FEXP1 is added to complete the series.
  - A band-pass from fc to 4fc follows, then a gain of typically 8-12 dB, then a delay-compensated sum.
  - The tonal path uses a phase vocoder (STFT at a downsampled 4096 Hz rate, 512-sample frames, hop 64) with harmonic detection (tolerance 0.05) and timbre-matched weights.

  — [Source](https://acris.aalto.fi/ws/portalfiles/portal/51973173/Eloi2020_Virtual_bass_DAFx2020.pdf)
- [PAPER: Moliner et al. 2020] MUSHRA (ITU-R BS.1534-3) results:
  - 18 participants; 7 were excluded for rating the hidden reference below 90 in more than 15 % of items, leaving 11.
  - Mean scores: reference 98.6, proposed hybrid 47.0, phase vocoder 36.2, Hill's hybrid 33.1, NLD 29.4, anchor 21.1.
  - Differences were not significant for some items, such as hip hop and classical.

  — [Source](https://acris.aalto.fi/ws/portalfiles/portal/51973173/Eloi2020_Virtual_bass_DAFx2020.pdf)
- [VENDOR DOC: patent USPTO 10721563, search-level summary] Generic virtual-bass mechanism: extract the bass, generate harmonics nonlinearly, and mix them back. The patent notes that virtual bass cannot always adequately replace real bass. — [Source](https://image-ppubs.uspto.gov/dirsearch-public/print/downloadPdf/10721563)
- [PAPER: Pakarinen & Yeh 2009, on Fernández-Cid & Quirós] Feeding only narrow-band signals to each shaper minimises perceptually disturbing intermodulation. — [Source](https://muse.jhu.edu/article/266412)

### Inferences
- **Homogeneity explains level independence** [ESTABLISHED math]. Rectifiers are positively homogeneous of degree 1: `f(a*x) = a*f(x)` for a > 0. Their harmonic **ratios** therefore do not depend on level, which explains the rectifier property cited above. The square law is homogeneous of degree 2, so its ratios are fixed but its amount grows with level², like an expander. Saturating curves are not homogeneous, so their color changes with level. Dividing by an envelope (`f(x/E)*E`) makes any NLD level-independent.
- **Squarer bandwidth** [ESTABLISHED math]. For an input band [f1, f2], x² occupies [0, f2 - f1] plus [2f1, 2f2]. A high-pass at f1 or 2f1 removes the difference band, and 2x oversampling is enough. An order-K NLD needs at least Kx.
- **Aliasing trap in high-frequency exciters** [ESTABLISHED arithmetic]. An 8 kHz component gives H3 = 24 kHz, which is above 22.05 kHz. A high-frequency exciter must oversample the sidechain or use a pure even, order-2 NLD.
- **Parity and pitch** [HYPOTHESIS, consistent with Moliner et al.]. Even-only generation (rectifier or squarer) adds octave-related partials (2f, 4f) and risks octave-up pitch. Odd-only adds 3f and 5f, with a more "hollow, reedy" character. A controllable even/odd blend is the musically useful parameter.
- **Loudness bias** [HYPOTHESIS, standard listening-test practice]. Exciters raise loudness. All A/B tests must be loudness-matched, otherwise "brighter equals better" bias dominates.

### Gaps
- Internals of commercial exciters were deliberately not researched (no reverse engineering). The full texts of the Larsen & Aarts and Larsen-Aarts-Danessis papers are paywalled, so their exact NLDs and parameters were not verified.
- No quantitative audibility thresholds for added high-frequency harmonics were found.

## 7. Multistage cascades: gentle stages versus one hard stage, interstage filtering and coupling

### Takeaway
Composing memoryless curves is mathematically just another memoryless curve. Without filters or memory between stages, "several gentle stages" collapse into one static shaper. Computed here, three normalised tanh stages and one tanh of the same small-signal gain give nearly identical spectra across a 34 dB level range. Cascades become a different instrument only through interstage filtering, per-stage asymmetry or bias, and per-stage dynamics. These make the harmonic profile depend on frequency and signal history. Practical designs in the literature always place filters and coupling networks between stages.

### Cited Findings
- [PAPER: Pakarinen & Yeh 2009] Published cascades:
  - Araya & Suyama cascade the same polynomial three times to obtain more distortion.
  - Kuroki & Ito cascade tube-stage models with sign inversion. Because of history-dependent DC offsets, the stages cannot be combined into one equivalent table.
  - Karjalainen et al. use three stages, each with a grid low-pass (grid resistor plus Miller capacitance) and an interstage DC-blocking high-pass.
  - Pritchard uses two distortion blocks with EQ between them.

  — [Source](https://muse.jhu.edu/article/266412)
- [PAPER: Esqueda et al. 2017] The Serge VCM has six identical folding stages in series. The proposed Lockhart cascade has four stages plus a saturator and a 1.3 kHz one-pole low-pass. At RL = 7.5 kΩ each stage has roughly unity gain below folding, with pre- and post-gains of about 1/3 and 3. Timbre is set by gain, DC offset and RL; the authors compare it to a four-stage Lockhart synthesizer module. — [Source](https://www.mdpi.com/2076-3417/7/12/1328)
- [PAPER: Yeh, Abel & Smith, DAFx-07] In the studied pedals, the main distortion is a clipper with an embedded low-pass filter, i.e. filtering inside the nonlinear stage. — [Source](https://dafx.de/paper-archive/details/mIq7vlQKu6pUlF467vvhgw)
- [VENDOR DOC: CHOW Tape manual] Pre-emphasis before the hysteresis stage and the matching post-emphasis after it make the distortion frequency-dependent. — [Source](https://ccrma.stanford.edu/~jatin/chowdsp/Products/ChowTapeManual.pdf)

### Inferences
- **Memoryless cascades collapse** [ESTABLISHED math; computed here]. Three stages of `tanh(2.154*y)/tanh(2.154)` (overall small-signal gain about 10.8) against a single `tanh(10.8*x)`:

| Input amplitude | Single: H3 | Single: H5 | Cascade: H3 | Cascade: H5 |
|---|---|---|---|---|
| 0.02 | -48.3 | -94.9 | -46.8 | -91.4 |
| 0.1 | -22.4 | -42.8 | -21.6 | -40.5 |
| 0.5 | -10.5 | -16.8 | -10.8 | -17.2 |
| 1.0 | -9.8 | -14.7 | -9.9 | -15.0 |

  H3 stays within about 1.5 dB and H5 within about 3.5 dB.
- **Interstage filters create frequency dependence** [computed here]. Three stages, each `HPF(300 Hz, 1st order) -> tanh(3*y) -> LPF(4 kHz, 1st order)`, with input amplitude 0.5:
  - At 100 Hz: H3 = -24.4 dB, H5 = -68.7 dB.
  - At 1 kHz: H3 = -12.0 dB, H5 = -19.7 dB.
  - The equivalent static `tanh(3x)` gives H3 = -18.4 dB at every frequency.
  - Coupling high-passes reduce low-frequency drive in later stages ("tight" lows). Low-passes remove upper harmonics before the next stage re-distorts them, creating intermodulation between harmonics.
- **Asymmetric cascades** [computed here]. Three stages of `tanh(2.154*y + 0.2) - tanh(0.2)` give a flat series of even harmonics at about -35 dB from H2 through H10. A single biased stage instead has a dominant H2 that decays with order. Per-stage polarity inversion, as in tube cascades, changes how the stages' asymmetries combine; this is a design parameter [HYPOTHESIS].
- **Bandwidth growth** [ESTABLISHED math]. Polynomial degrees multiply under composition: K cubic stages have degree 3^K. Oversampling must be planned for the whole cascade, not per stage. A single oversampled domain around the cascade avoids repeated resampling.
- **Gain staging** [HYPOTHESIS]. Spreading the total gain over N stages (equal dB per stage), with filters between them, controls where saturation begins in frequency and level. That control, not the stage count, is the musically meaningful difference from "one hard stage".

### Gaps
- No perceptual study comparing "many gentle filtered stages" with "one hard stage" was found. No published guidance on optimal gain distribution was found.

## Implications for ZYGOTE DISTORT

### Takeaway
Build all four engines on one shared, measurable core: oversampling, ADAA, DC blocking, gain compensation, parameter smoothing and numeric safety. Then differentiate them by structure rather than by "more curves":
- **Distortion:** antialiased static and creative transforms with exact harmonic-control laws.
- **Driver:** cascaded stages whose character comes from interstage filtering and explainable dynamic bias and sag, plus one validated circuit stage (the diode clipper).
- **Saturator:** smooth curve families with predictable roll-off, an exact even/odd split, a Chebyshev harmonic designer, and physically based hysteresis and transformer options.
- **Exciter:** band-limited sidechain harmonic generation with level-independent amounts.

Everything below is [HYPOTHESIS] until the listed measurements pass.

### Cited Findings
- Symmetry and parity, and the offset and square-law routes to even harmonics. — [JOS](https://ccrma.stanford.edu/~jos/pasp/Enhancing_Even_Harmonics.html)
- The ADAA formula, its fallback, half-sample delay and low-pass effect; stateful ADAA with delay compensation and preserved stability. — [Holters DAFx-19](https://www.hsu-hh.de/ant/wp-content/uploads/sites/699/2020/10/DAFx2019_paper_4.pdf). Second-order ADAA and hard-clip antiderivatives. — [Chowdhury notebook](https://ccrma.stanford.edu/~jatin/Notebooks/adaa.html)
- ADAA plus 2x matching 8x plain oversampling at about 3.5x less CPU (Lockhart); ADAA at 88.2 kHz comparable to 220.5 kHz (diode clipper). — [Esqueda et al.](https://www.mdpi.com/2076-3417/7/12/1328); [Holters DAFx-19](https://www.hsu-hh.de/ant/wp-content/uploads/sites/699/2020/10/DAFx2019_paper_4.pdf)
- Blocking, dynamic bias, sag, interstage filters, cascades that cannot be merged, and multiband waveshaping. — [Pakarinen & Yeh](https://muse.jhu.edu/article/266412)
- Diode-clipper equations and table-based solution. — [Holters DAFx-19](https://www.hsu-hh.de/ant/wp-content/uploads/sites/699/2020/10/DAFx2019_paper_4.pdf). JA equations, numerics and the 100 Hz vs 1 kHz transformer behaviour. — [Holters & Zölzer DAFx-16](https://www.hsu-hh.de/ant/wp-content/uploads/sites/699/2017/10/Holters_jamodel_DAFx16.pdf)
- The tape chain with emphasis around hysteresis, the solver trade-offs and the loss filters. — [CHOW Tape manual](https://ccrma.stanford.edu/~jatin/chowdsp/Products/ChowTapeManual.pdf). Wallace spacing loss. — [USPTO 10229708](https://image-ppubs.uspto.gov/dirsearch-public/print/downloadPdf/10229708)
- Virtual-bass NLD choices, filter bands, gain range and the MUSHRA method. — [Moliner et al.](https://acris.aalto.fi/ws/portalfiles/portal/51973173/Eloi2020_Virtual_bass_DAFx2020.pdf). High-frequency bandwidth extension by nonlinearity. — [Larsen, Aarts & Danessis](https://aes2.org/publications/elibrary-page/?id=11432)
- Swept-sine identification and the harmonic time shift. — [Novák et al.](https://hal.archives-ouvertes.fr/hal-02504286); [Burrascano et al.](https://www.mdpi.com/2076-3417/14/20/9259)

### Inferences

#### 0. Shared core, used by every engine [HYPOTHESIS]
- **Oversampling domain:** 1x, 2x, 4x, 8x (16x offline render) with polyphase half-band filters. Offer minimum-phase IIR (low latency) and linear-phase FIR (no phase shift) options, and report latency to the host. Run one oversampled domain around the whole engine graph, not around each block.
- **ADAA** on every memoryless curve: first order by default, second order as a "high quality" option. Apply drive and bias as an input mapping `x = g*(u + β)` so F stays fixed. Compute the difference quotient in double precision, with a tolerance relative to |x|, and fall back to the midpoint rule. Use stateful ADAA (Holters) only where a nonlinearity sits inside a loop.
- **DC blocker** (one-pole high-pass at about 5-10 Hz) after every asymmetric or rectifying stage.
- **Gain compensation:** automatic make-up based on small-signal gain or a short RMS match, so that knob changes and A/B tests are not loudness-biased.
- **Smoothing:** about 20 ms for gains, and slower smoothing or crossfades for shape parameters that change F.
- **Numeric safety:** flush denormals, guard against NaN and Inf (reset state and output zero), and add an optional output safety clipper at a very high ceiling. Use coefficients independent of sample rate (bilinear transform or zero-delay-feedback filters with prewarping) and time constants specified in ms.

#### A. DISTORTION engine (radical waveform transformation)
- **D1, knee clipper family:** `y = c± * K(x_d/c±; t, s)`.
  - Input mapping `x_d = g*(x + β)`, with the bias **before** the gain.
  - K is the C0 (hard), C1 quadratic or C2 smoothstep knee from section 1, all with closed-form F.
  - Separate positive and negative ceilings c+ and c-.
  - Mapping: Drive 0 to +48 dB (`g = 10^(dB/20)`); Knee t from 0 to 0.95; Smoothness {C0, C1, C2}, with predicted tail slopes of -12, -18 and -24 dB/oct; Bias β from -0.5 to +0.5, with the documented law H2/H1 -> |β| at heavy drive (β = 0.1 gives -20 dB, 0.3 gives -10.5 dB, 0.5 gives -6 dB); Asymmetry c-/c+ from 0.25 to 1.
- **D2, folders:**
  - Sine folder `y = sin(π*g*x_d/2)`: analytic, with Bessel spectrum 2|J_n(π*g/2)| and exact ADAA via `F = -(2/(π*g))*cos(π*g*x/2)`.
  - Triangle fold: piecewise linear, needs second-order ADAA and 4x-8x oversampling.
  - Optional published Lockhart and Serge Lambert-W stages (validated against SPICE; Fritsch iteration). They are academic circuit models, not product copies.
  - Mapping: Folds = g; Symmetry = DC offset, which adds even harmonics.
- **D3, rectifier morph:** `y = (1 - r)*x + r*(|x| - m)` (full-wave) or a half-wave variant. r goes from 0 to 1 and m is removed by the DC blocker. F of |x| is `x*|x|/2`, so ADAA is exact. For a sine, full-wave rectification is the "octave-up" effect.
- **D4, bit reduction:** `y = Δ*round(x/Δ + d)` with `Δ = 2^(1 - B)` and continuous B from 1 to 24. Offer optional TPDF dither and an optional "clean" ADAA staircase.
- **D5, sample-rate reduction:** a phase-accumulator hold with M from 1 to 64 (continuous), an optional pre-low-pass at fs/(2M) for clean versus aliased modes, an optional post-low-pass against images, and optional jitter.
- **D6, ring modulation and phase modulation (optional, creative):** a band-limited carrier, or a modulated delay for phase distortion.
- **Safeguards:** all memoryless, hence unconditionally stable. Rely on ADAA fallbacks and double-precision differences. Oversample the creative operators D5 and D6 only when the "clean" mode is chosen.
- **Validation:**
  - Reference spectra within ±0.1 dB: cubic H3/H1 = -19.08 dB at unit drive; sine folder Bessel amplitudes; rectifier series (H4/H2 = -14.0 dB); bias law 20*log10|β|.
  - Tail-slope fits over H21-H61 within ±2 dB/oct of theory.
  - Aliasing SNR and ANMR with a 1244.5 Hz tone and sweeps to 10 kHz, against a ≥1 MHz reference.
  - ADAA identity test: f(u) = u must give exactly `(u[n] + u[n-1])/2`.
  - Zipper tests under parameter modulation, and CPU per mode at each oversampling factor.

#### B. DRIVER engine (cascaded gain stages with memory)
- **Stage k of N (N from 1 to 6):**
  1. `v = HPF1(x; fc_k)`, coupling, 10-800 Hz.
  2. `u = g_k*(v + b_k[n])`.
  3. `y0 = h*f_k(u/h)`, including sag.
  4. `y = LPF1(y0; fm_k)`, "Miller"/bright, 2-20 kHz.
  5. Optional polarity inversion.
- **Stage curves f_k:**
  - An asymmetric smooth saturator: `f(u) = tanh(u)` for u >= 0 and `tanh(ρ*u)/ρ` for u < 0, with ρ from 0.5 to 2. It is C2 at the origin, with closed-form F: `ln cosh(u)` and `ln cosh(ρ*u)/ρ²`.
  - The knee family.
  - A **diode-clipper stage**, the validated circuit model. Use the Holters canonical-state trapezoidal form with a precomputed `f_y(p)` table (≥1024 points, cubic interpolation) and stateful ADAA designed at (2/3) of the oversampled rate. Defaults: R = 1 kΩ, C = 33 nF (fc ≈ 4.82 kHz), Is = 1 fA, vT = 25 mV. "Diode type" scales Is and the ideality factor.
- **Dynamic bias ("blocking"):** the section 3 envelope and bias update, with κ from 0 to 1, attack 0.5-10 ms, release 20-500 ms, and the bias clamped.
- **Sag:** `h[n] = 1/(1 + σ*E_out[n-1])`, with σ from 0 to 1 and 20-200 ms time constants.
- **Gain distribution:** total gain 0 to +72 dB, spread as equal dB per stage or with a "taper".
- **Safeguards:**
  - Every loop is explicit (one-sample delay) or table-solved, so there is no run-time iteration.
  - Bias and envelope are clamped, and there is a DC blocker per stage.
  - The total-gain ceiling and an optional gate stop noise-floor blow-up.
  - Time constants are independent of sample rate.
- **Validation:**
  - Level sweeps from -60 to 0 dBFS: H2 and H3 versus level.
  - Frequency dependence against the computed reference (H3 at 100 Hz vs 1 kHz).
  - Tone-burst test (+20 dB step): bias-shift depth and recovery time constant versus settings.
  - Swept-sine generalized Hammerstein fits at several levels and burst histories. With blocking and sag off, one Hammerstein model should fit. With them on, the kernels must change with level and history. This is a direct proof of "memory".
  - Random parameter fuzzing for NaN and stability; CPU.

#### C. SATURATOR engine (density and coloration with precise control)
- **S1, smooth family with "Hardness":** a morph tanh -> C2 knee -> C1 knee -> C0, with matched unit slope and unit ceiling.
  - Display the predicted roll-off. For tanh, `20*log10(ρ)` dB per harmonic with `ρ = (π/2 + sqrt(π²/4 + (g*A)²))/(g*A)`. For the knees, -24, -18 and -12 dB/oct.
  - This separates "how much" (drive) from "how bright the tail is" (hardness), which tanh alone cannot do.
- **S2, exact Even/Odd control:** evaluate f(x) and f(-x), then `y = G_o*y_o + G_e*y_e`, DC-blocked. Alternatively use the pre-gain bias law for a physically motivated asymmetry. Report the difference-tone IM that the even part creates (two-tone test). Offer a 2-4 band multiband mode to limit IM on dense material.
- **S3, Chebyshev harmonic designer:** `y = E*Σ_(k=1..K) w_k*[T_k(x/E) - T_k(0)]`, where E is a peak envelope with a floor.
  - The user sets H2-H7 in dB at the reference level.
  - Limit `K <= floor(fs_os/(2*f_max))`.
  - Document that the result is exact only for one partial at the reference level. Recommend per-band use.
- **S4, tape-like hysteresis:** pre-emphasis -> JA magnetisation ODE (Holters & Zölzer form; RK4 or Newton-Raphson at 2x-4x oversampling) -> de-emphasis -> playback-loss filter.
  - The spacing loss uses `54.6*d*f/v_tape` dB. Gap and thickness losses wait until their formulas are verified.
  - Parameters: drive into H, the Ms/a/k/c set (start from the published sets), and a "bias" width control.
  - Numerics: Taylor expansion of the Langevin function near 0, the δ_M rule, a clamp to dM/dH >= 0, and residual scaling.
  - Status: a physically based model, not a claim about any machine.
- **S5, transformer-like low-frequency saturation:** `φ[n]` is a leaky integral of x (leak 2-5 Hz to avoid drift), `i_m = h(φ)` uses a smooth odd curve or JA, and `y = x - R_s*i_m`. Distortion rises roughly as 1/f at constant level, because flux is proportional to V/(N*ω). Status: a controlled approximation until fitted to a measured transformer.
- **Mapping:** Drive 0 to +36 dB; Hardness 0 to 1; Even 0 to 100 %; Designer H2-H7; Tone (pre/de-emphasis tilt ±12 dB about 1 kHz, a complementary pair so the linear response stays flat); Mode {Smooth, Designer, Tape, Transformer}; Mix; Auto-gain.
- **Validation:**
  - Designer: measured versus designed harmonics within ±0.2 dB at the reference level, with the documented deviation at -6 and -12 dB.
  - Hardness: tail slopes against theory.
  - Even: H2/H1 law and two-tone f2-f1 level.
  - Transformer: THD versus frequency at constant level, with the expected slope toward low frequencies.
  - Tape: B-H loops reproducing the JA 1986 and Deane parameter sets, as Holters & Zölzer did. A null test of the emphasis pair in the linear region (±0.1 dB). Aliasing. CPU per solver.

#### D. EXCITER engine (harmonics for detail, presence and brilliance)
- **E1, high-frequency exciter:** sidechain `s = HPF(x; f_x)`, with f_x from 1.5 to 12 kHz, 2nd-4th order.
  - Envelope `E = env(s)`.
  - `z = E*NLD(s/E)`, which is level-independent. NLD options: even (`s²` for H2 only and 2x bandwidth, or `|s|`), odd (normalised `tanh(k*s)/tanh(k)`), or a Chebyshev mix.
  - `z' = HPF(z; f_x)`, optionally band-limited up to about 4*f_x or the Nyquist margin, then `y = x + m*z'`.
  - Mapping: Frequency f_x; Amount m from -40 to 0 dB relative to the band level; Color from even to odd; Order limit; Dynamics, i.e. envelope tracking versus fixed.
  - Run the sidechain at ≥2x for a squarer and ≥Kx for order K.
- **E2, low-frequency psychoacoustic bass:** low-pass at fc (60-200 Hz) -> half-wave rectifier followed by an odd curve, or Chebyshev H2-H5 weights -> band-pass from fc to 4*fc -> gain 0 to +12 dB (the literature uses about 8-12) -> sum with delay compensation. An optional "small-speaker" mode high-passes the dry low band.
- **E3, "air" octave extension:** take the band [f_t/2, f_t] -> full-wave rectifier or squarer -> band-pass [f_t, min(2*f_t, 0.45*fs)] -> mix (the Larsen-Aarts-Danessis principle, implemented generically).
- **Safeguards:** generation happens only on the sidechain, with post-filters to stop sub-band IM products, a DC blocker, and envelope floors that avoid amplifying noise during silence.
- **Validation:**
  - Tracking: generated harmonic level relative to the band level flat within ±1 dB from -40 to 0 dBFS.
  - Rejection of energy below f_x in the generated path.
  - Two-tone IM inside the band, and aliasing.
  - Listening: loudness-matched MUSHRA (ITU-R BS.1534-3) with post-screening as in Moliner et al. For E2, an octave-error check that the perceived pitch is f0, not 2f0.

#### E. Family summary for the ZYGOTE documentation

| Family | Core equation | Harmonics | Tail / bandwidth | Cost | Stability | Status |
|---|---|---|---|---|---|---|
| tanh, atan, `x/sqrt(1+x²)` | `f(g*(x+β))` | odd (+even with β) | geometric, ρ from singularity distance | very low | unconditional | controlled approx. |
| cubic, knees, hard clip | piecewise | odd (+even with β or c±) | -18 / -24 / -12 dB/oct | very low | unconditional | controlled approx. |
| `x/(1+|x|)` | rational | odd | ≈ -18 dB/oct even at low drive | very low | unconditional | controlled approx. (aliasing-prone) |
| sine folder / triangle fold | `sin(π*g*x/2)` / triangle | odd (+even with offset) | Bessel-limited / -12 dB/oct | low | unconditional | exact math |
| Lockhart / Serge folder | Lambert-W | odd (+even with offset) | sharper with RL | low-moderate | unconditional | validated vs SPICE (< 1 mV) |
| rectifiers | `|x|`, `max(x,0)` | even + DC | ~1/k² (-12 dB/oct) | very low | unconditional | exact math |
| Chebyshev designer | `Σ w_k*T_k` | designed at reference level | finite order K | low | unconditional | exact at reference only |
| dynamic bias / sag | envelope-dependent | depends on level and history | as base curve | low | explicit loop, clamps | controlled approx. |
| diode clipper (RC + diode pair) | sinh ODE | odd (symmetric pair) | low-pass embedded | moderate | implicit solver or table | validated circuit model (ideal parts) |
| JA hysteresis (tape, transformer) | JA ODE | odd + memory | level- and frequency-dependent | high | δ_M rule, small steps, oversampling | physically based; device fit needed |
| transformer flux shaper | leaky ∫ + h(φ) | odd, low-frequency weighted | drive ∝ 1/f | low | leak against drift | controlled approx. |
| bit-crush / sample-rate reduction | quantizer / ZOH | harmonics or aliasing | n/a | very low | unconditional | exact math |
| ring modulation / PM | `x*c(t)`, modulated delay | inharmonic sidebands | Carson-limited | low | unconditional | exact math |
| exciter / virtual-bass NLD | filter-NLD-filter | parity by NLD | band-limited | low-moderate | unconditional | psychoacoustic method |
| high-order Volterra | kernels | weak nonlinearity only | — | prohibitive | — | not recommended |

#### F. Cross-engine notes relevant to ZHIA [HYPOTHESIS]
- Series routing of memoryless engines collapses to one static curve (section 7). The real value of ZHIA routing therefore lies in filters between engines, per-engine dynamics, and parallel or multiband paths. ZHIA should expose those, not just ordering.
- The exact even/odd split (section 2) gives an explainable real-time analysis signal: even- and odd-order distortion energy per engine. A "governor" can act on it, for example by capping even-order IM or balancing parity between engines.
- Ordering matters once memory exists. An Exciter placed before the Driver gets its generated high harmonics re-distorted (IM), so the default is to place the Exciter last.
- Swept-sine and generalized Hammerstein identification of every preset and routing gives reproducible fingerprints for regression testing. It also shows a measurable difference between memoryless routes and routes with memory.

#### G. Common measurement protocol [HYPOTHESIS]
- Coherent-sampling FFT reference spectra (this document's setup: 48 kHz, 100 Hz, 1 s) as unit tests.
- Aliasing at 1244.5 Hz (the test tone used by Holters and Chowdhury) and sweeps, against a ≥1 MHz reference.
- Two-tone IM at 1000/1300 Hz, as computed here.
- Level and frequency sweeps, tone bursts, and swept-sine identification.
- Sample-rate independence from 44.1 to 192 kHz, and bypass/null tests (mix at 0 % equals the latency-compensated dry signal).
- CPU and latency per mode.
- Loudness-matched blind listening tests (MUSHRA with screening).

### Gaps
- No source yet backs claims of matching any real tape machine, transformer or amplifier. The Chowdhury tape equations, gap and thickness loss formulas and head bump remain unverified. Device-specific measurements would be needed before any "model of X" wording.
- Second-order ADAA antiderivatives for each proposed curve must be derived and checked symbolically and numerically. ADAA behaviour under fast shape modulation needs testing.
- The perceptual calibration of the knob ranges (bias, hardness, exciter amount) and their mapping to "musical" units is untested. The time constants for blocking and sag are design guesses, not measured data.
- CPU budgets (ns per sample per mode and solver) must be measured on target hardware. No published comparative numbers were found except Esqueda et al.'s relative timings.
