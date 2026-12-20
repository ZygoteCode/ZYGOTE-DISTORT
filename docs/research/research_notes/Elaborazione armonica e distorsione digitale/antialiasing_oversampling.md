# Antialiasing for real-time nonlinear audio processing: ADAA, oversampling filter design and aliasing measurement

Research notes for ZYGOTE DISTORT (C++20 / JUCE VST3; DISTORTION, DRIVER, EXCITER and SATURATOR engines). Compiled 2026-12-20.

**Labels.** [ESTABLISHED] = textbook mathematics or DSP theory. [PAPER: x] = stated in the cited paper. [VENDOR DOC] = vendor or library documentation/source. [HYPOTHESIS] = proposal or inference that still needs validation. [LORE] = common practice without a primary source. Two qualifiers are added where relevant: "derived here" (mathematics derived in these notes and checked numerically) and "measured here" (numbers produced by the scripts listed below; reproducible but not peer reviewed).

**Notation used throughout.** `f` = memoryless shaper. `F1` = first antiderivative of `f`, `F2` = antiderivative of `F1`, both normalised so `F1(0) = F2(0) = 0`. `G(x)` = antiderivative of `x*f(x)`; by integration by parts `G(x) = x*F1(x) - F2(x)`. `u[n]` = signal entering the shaper (after drive and bias). `D = x[n] - x[n-1]`. Bilbao et al. (2017) call the shaper `F0` and the antiderivatives `F1, F2, ...`; Parker et al. (2016) call the first antiderivative `F0` and the antiderivative of `x f(x)` `F1`. These notes convert both papers to the notation above.

**Reproducibility scripts** (saved next to these notes, run with `python -I <script>`; they need only numpy and the standard library):
- `antialiasing_oversampling_scripts/verify_adaa.py`: antiderivative checks, small-signal ADAA responses, float32/float64 conditioning of first-order ADAA, and alias-to-signal ratios under ideal resampling.
- `antialiasing_oversampling_scripts/adaa2_conditioning.py`: float64 conditioning of the second-order formula.
- `antialiasing_oversampling_scripts/halfband_stage_estimates.py`: half-band FIR tap, latency and cost estimates per stage, plus the Taylor-corrected fallback test.

**Primary sources read in full or in large part:**
- Parker, Zavalishin and Le Bivic, DAFx-16 ([PDF](http://dafx16.vutbr.cz/dafxpapers/20-DAFx-16_paper_41-PN.pdf)).
- Bilbao, Esqueda, Parker and Välimäki, IEEE SPL 24(7), 2017, accepted version ([Aalto repository](https://aaltodoc.aalto.fi/items/470aab15-1702-4ccf-a148-24e6173079fb); DOI 10.1109/LSP.2017.2675541).
- Kahles, Esqueda and Välimäki, JAES 67(6), 2019 ([PDF, CC BY](https://acris.aalto.fi/ws/portalfiles/portal/34665796/ELEC_Kahles2019_Oversampling_JAES.pdf)).
- Esqueda, Bilbao and Välimäki, IEEE TSP 64(20), 2016, and the related EUSIPCO-2016, Appl. Sci. 2017 and DAFx-17 papers (accepted versions in [Esqueda's dissertation record](https://aaltodoc.aalto.fi/items/a46ae786-3014-4c49-a409-957b4c330bcd)).
- Holters, DAFx-19 ([PDF](https://www.hsu-hh.de/ant/wp-content/uploads/sites/699/2020/10/DAFx2019_paper_4.pdf)).
- La Pastina, D'Angelo and Gabrielli, DAFx20in21 ([PDF](https://dafx2020.mdw.ac.at/proceedings/papers/DAFx20in21_paper_27.pdf)).
- Werner, DAFx20in21 ([PDF](https://dafx2020.mdw.ac.at/proceedings/papers/DAFx20in21_paper_42.pdf)).
- La Pastina and D'Angelo, DAFx20in22 ([PDF](https://dafx2020.mdw.ac.at/Proceedings/papers/DAFx20in22_paper_4.pdf)).
- Gabrielli and Squartini, DAFx25 ([PDF](https://dafx25.dii.univpm.it/wp-content/uploads/2025/09/DAFx25_paper_30.pdf)).
- JUCE `dsp::Oversampling` and `FilterDesign` sources ([GitHub](https://github.com/juce-framework/JUCE/blob/master/modules/juce_dsp/processors/juce_Oversampling.cpp)).
- hiir `readme.txt` and `oversampling.txt` ([mirror of Laurent de Soras' library](https://github.com/LostRobotMusic/hiir); [official page](https://ldesoras.fr/prod.html#src_hiir)).

---

## 1. ADAA theory and formulas: first and higher order, stateful systems, combination with oversampling, delay and low-pass effect, ill-conditioning

### Takeaway
First-order ADAA replaces `y = f(x[n])` with the divided difference of the antiderivative. It is exact in the linear region, where it acts as the two-tap average `(x[n]+x[n-1])/2`. That gives a 0.5-sample delay and a cos-shaped high-frequency droop (−11.7 dB at 20 kHz at 48 kHz, but only −0.5 dB at 4×).

Higher orders suppress more aliasing, but they cost more, add more delay, filter the signal more and are worse conditioned:
- Bilbao's p = 2 has a spectral zero at fs/3.
- Bilbao's p = 3 is not even linear-time-invariant in the linear region (derived here).

ADAA is therefore normally combined with 2× or more oversampling, needs double precision (or float with a carefully chosen threshold plus a Taylor fallback), and needs extra machinery inside feedback loops.

### Cited Findings

**Origin and first-order form**
- [PAPER: Parker et al. 2016] **Derivation.** The input is reconstructed as piecewise-linear, the shaper is applied in continuous time, the result is convolved analytically with a one-sample rectangular kernel and then resampled. This gives `y[n] = (F1(x[n]) - F1(x[n-1])) / (x[n] - x[n-1])` (their eq. 9, notation converted). Authors: Native Instruments, Berlin; DAFx-16, Brno, pp. 137–144. The authors acknowledge an unpublished 2010 work by A. Huovilainen describing a subset of the method. — [Parker16](http://dafx16.vutbr.cz/dafxpapers/20-DAFx-16_paper_41-PN.pdf)
- [PAPER: Parker et al. 2016] **Conditioning.** Eq. 9 is ill-conditioned when `x[n] ≈ x[n-1]` (0/0). Numerator precision loss is minimised by choosing the integration constant so that `F1(0) = 0`. In the ill-conditioned case, substitute `f((x[n]+x[n-1])/2)`, whose error is `O((x[n]-x[n-1])^2)` (their eq. 10, derived via a mean-value / first-moment argument in their Appendix A). — [Parker16](http://dafx16.vutbr.cz/dafxpapers/20-DAFx-16_paper_41-PN.pdf)
- [PAPER: Bilbao et al. 2017] The first-order form of their method is identical to Parker's. Venue: IEEE Signal Processing Letters 24(7):1049–1053, 2017, DOI 10.1109/LSP.2017.2675541. Affiliations: Edinburgh, Aalto, Native Instruments. — [Bilbao17](https://aaltodoc.aalto.fi/items/470aab15-1702-4ccf-a148-24e6173079fb)

**Parker's second-order ("triangular / linear-interpolation kernel") form**
- [PAPER: Parker et al. 2016] **Formula.** Convolving with the triangular kernel `h(t) = t` on [0,1), `2 - t` on [1,2] gives (their eq. 14, notation converted, `G` = antiderivative of `x f(x)`):
  `y[n] = [ x[n](F1(x[n]) - F1(x[n-1])) - (G(x[n]) - G(x[n-1])) ] / (x[n]-x[n-1])^2 + [ x[n-2](F1(x[n-2]) - F1(x[n-1])) - (G(x[n-2]) - G(x[n-1])) ] / (x[n-2]-x[n-1])^2`.
  Only one evaluation of `F1` and one of `G` per sample is needed if past values are stored. — [Parker16](http://dafx16.vutbr.cz/dafxpapers/20-DAFx-16_paper_41-PN.pdf)
- [PAPER: Parker et al. 2016] **Fallbacks.** When `x[n] ≈ x[n-1]`, the first term is replaced by `0.5 f((x[n] + 2x[n-1])/3)`. When `x[n-1] ≈ x[n-2]`, the second term is replaced by `0.5 f((x[n-2] + 2x[n-1])/3)` (eqs. 15–16). Higher-order piecewise-polynomial kernels (for example Hermite) can be derived the same way, but they become more ill-conditioned and need more precision. — [Parker16](http://dafx16.vutbr.cz/dafxpapers/20-DAFx-16_paper_41-PN.pdf)
- [ESTABLISHED; derived here] Because `G = x F1 - F2`, Parker's second-order form can be computed from `F1` and `F2` alone. For tanh, Parker's eq. 22 agrees with `x log cosh x - F2(x)` up to a constant; numerically verified (`verify_adaa.py`).

**Bilbao's higher-order family (nested divided differences)**
- [PAPER: Bilbao et al. 2017] **Operator form.** ADAA is read as approximating `y = d^p F_p / dx^p` (with `F_p` the p-th antiderivative). Two discrete operators are used: the one-sided `D-` (backward divided difference) and the centred second-difference operator `D2`. The approximation is `y_n = e^{-m} D-^r D2^m F_{p,n}` with `p = 2m + r`, causal through an m-sample delay, using p + 1 signal values. — [Bilbao17](https://aaltodoc.aalto.fi/items/470aab15-1702-4ccf-a148-24e6173079fb)
- [PAPER: Bilbao et al. 2017] **Explicit second order** (eq. 15):
  `y[n] = 2/(x[n]-x[n-2]) * [ (F2(x[n]) - F2(x[n-1]))/(x[n]-x[n-1]) - (F2(x[n-1]) - F2(x[n-2]))/(x[n-1]-x[n-2]) ]`.
  The third order (eq. 16) applies `D-` to two consecutive `D2 F3` values, dividing by `(x[n-1]-x[n-2])`, and uses 4 samples. — [Bilbao17](https://aaltodoc.aalto.fi/items/470aab15-1702-4ccf-a148-24e6173079fb)
- [PAPER: Bilbao et al. 2017] **Ill-conditioning rules** (Sec. III.B; threshold `eps` is not given a value in the paper):
  - (eq. 17) If `|x[n]-x[n-1]| < eps`, replace a divided difference of `G1` by `G0(x̄)` with `x̄ = (x[n]+x[n-1])/2`. For the inner differences of `F2`, this means `F1(midpoint)`.
  - (eqs. 18–19) If the outer difference `|x[n+1]-x[n-1]| < eps` (centred indexing), use `D2 G2_n = (2/Δ)[ G1(x̄) + (G2(x_n) - G2(x̄))/Δ ]` with `x̄ = (x[n+1]+x[n-1])/2` and `Δ = x̄ - x[n]`.
  - (eq. 20) If additionally `|Δ| < eps`, use `G0((x̄ + x[n])/2)`.
  - In causal form, shift indices by one (`n+1 → n`, `n → n-1`, `n-1 → n-2`).
  — [Bilbao17](https://aaltodoc.aalto.fi/items/470aab15-1702-4ccf-a148-24e6173079fb)
- [VENDOR DOC / tutorial] A CCRMA notebook (hosted under `~jatin`, which suggests Jatin Chowdhury; the fetched page did not show an author name) implements exactly these fallbacks with `TOL = 1.0e-5` for both orders. It shows that first-order ADAA alone still leaves noticeable aliasing, suggests combining it with 2× oversampling, and notes that oversampling multiplies processing time by the factor. — [CCRMA ADAA notebook](https://ccrma.stanford.edu/~jatin/Notebooks/adaa.html)

**Results and cost (Bilbao 2017)**
- [PAPER: Bilbao et al. 2017] **Why 2× is used.** The methods introduce linear filtering, so the whole evaluation was done at 2× (fs = 88.2 kHz).
- **Hard clipping.** p = 2 and p = 3 improve SNR by about 15 and 30 dB over 6× trivial oversampling.
- **tanh.** p = 3 beats 6× oversampling for high fundamentals. At low fundamentals the SNR is above 96 dB.
- **Test signals.** 1–10 kHz sines, amplitude 10.
- **Cost.** p = 3 needs one nonlinear evaluation, one multiplication, one addition and two divisions per output sample; everything else is stored.
- **Python timings (Table I)**, seconds of CPU per second of audio:

  | Shaper | 6× OS (filters excluded) | p = 1 | p = 2 | p = 3 |
  |---|---|---|---|---|
  | Hard clip | 0.23 | 0.10 | 0.15 | 0.17 |
  | tanh (via LUT) | 0.46 | 0.19 | 0.21 | 0.23 |

  — [Bilbao17](https://aaltodoc.aalto.fi/items/470aab15-1702-4ccf-a148-24e6173079fb)
- [PAPER: Bilbao et al. 2017] **Limitation: spectral shaping.** The output is attenuated at high frequencies. Extra linear filtering is one remedy (by analogy with antialiased oscillators). Generalisations beyond the nested structure might reduce the attenuation. Feedback use and stability were left open. — [Bilbao17](https://aaltodoc.aalto.fi/items/470aab15-1702-4ccf-a148-24e6173079fb)

**Small-signal response, delay and low-pass effect**
- [PAPER: Parker et al. 2016] **Linear region.** For `f(x) = x`, first-order ADAA reduces to `y[n] = (x[n]+x[n-1])/2`: linear-interpolation fractional delay, group delay 0.5 samples. The triangular kernel reduces to `y[n] = x[n]/6 + (2/3)x[n-1] + x[n-2]/6`, group delay 1 sample. With the 44.1 kHz tanh sweep, a small high-frequency loss is visible. — [Parker16](http://dafx16.vutbr.cz/dafxpapers/20-DAFx-16_paper_41-PN.pdf)
- [ESTABLISHED; derived here and verified numerically] **Bilbao p = 2 in the linear region.** It equals the 3-tap boxcar `(x[n]+x[n-1]+x[n-2])/3` (the second divided difference of `x^3/6`, times 2; `verify_adaa.py` gives max error 6.5e-14). Its response `|1 + 2cos ω|/3` has a zero at fs/3: 14.7 kHz at 44.1 kHz, exactly 16 kHz at 48 kHz.
- [ESTABLISHED; derived here] **Bilbao p = 3 in the linear region.** It evaluates to `(x[n]-x[n-3])(x[n]+x[n-1]+x[n-2]+x[n-3]) / (12 (x[n-1]-x[n-2]))`. This is exact for ramps (delay 1.5 samples) but is not linear. An additivity test gives a median violation of 0.245 for unit-variance noise. So p = 3 is not an LTI filter even for `f(x) = x`, and it is singular when `x[n-1] ≈ x[n-2]` with `x[n] ≠ x[n-3]`.
- [ESTABLISHED; computed here from the FIRs above] **Small-signal magnitude** in dB at 10 / 16 / 20 kHz:

  | Internal rate | ADAA1 `[1,1]/2` | Bilbao ADAA2 `[1,1,1]/3` | Parker triangular `[1,4,1]/6` |
  |---|---|---|---|
  | 44.1 kHz | −2.42 / −7.58 / −16.74 | −7.32 / −19.95 / −10.31 | −2.91 / −6.94 / −9.18 |
  | 48 kHz | −2.01 / −6.02 / −11.74 | −5.92 / zero / −12.25 | −2.46 / −6.02 / −8.45 |
  | 88.2 kHz | −0.56 / −1.49 / −2.42 | −1.54 / −4.27 / −7.32 | −0.73 / −1.87 / −2.91 |
  | 96 kHz | −0.47 / −1.25 / −2.01 | −1.29 / −3.52 / −5.92 | −0.62 / −1.58 / −2.46 |
  | 192 kHz | −0.12 / −0.30 / −0.47 | −0.31 / −0.81 / −1.29 | −0.16 / −0.40 / −0.62 |
  | 384 kHz | −0.03 / −0.07 / −0.12 | −0.08 / −0.20 / −0.31 | −0.04 / −0.10 / −0.16 |

  (`verify_adaa.py`, section 2.)

**Combination with oversampling, and wavefolders**
- [PAPER: Parker et al. 2016] **Hard clipper, gain 10, linear sweep.** The sample rate of each method was adjusted until it reached roughly the same SNR:
  - no antialiasing: 529.2 kHz (12×), 46.7 dB;
  - rectangular kernel: 176.4 kHz (4×), 46.3 dB;
  - triangular kernel: 132.3 kHz (3×), 46.6 dB.

  The method is most effective for strongly saturating shapers at high gain and in combination with low-order oversampling. — [Parker16](http://dafx16.vutbr.cz/dafxpapers/20-DAFx-16_paper_41-PN.pdf)
- [PAPER: Esqueda, Pöntynen, Parker, Bilbao, Appl. Sci. 7(12):1328, 2017] **Lockhart and Serge wavefolders** (Lambert-W models), using first-order ADAA:
  - Lockhart: ADAA1 at 2× (88.2 kHz) gave ANMR equivalent to 8× oversampling, below the −10 dB line up to about 4.2 kHz, at roughly a quarter of the cost. The C implementation was about 3.5× faster than 8× OS and nearly 2× faster than 4× OS.
  - The ill-conditioned branch bypasses the antialiased form while keeping the half-sample latency.
  - Long double was needed for high load resistance (large Lambert-W arguments); 64-bit precision was enough otherwise.
  - Serge: ADAA at 1× gave results comparable to 2× oversampling.

  — [Esqueda dissertation record](https://aaltodoc.aalto.fi/items/a46ae786-3014-4c49-a409-957b4c330bcd); DOI [10.3390/app7121328](https://doi.org/10.3390/app7121328)

**Stateful systems and feedback loops**
- [PAPER: Parker et al. 2016] **Feedback.** The ADAA delay is a problem in feedback loops, especially delay-free loops from trapezoidal integration. Because the linear-region ADAA1 equals the FIR part of a direct-form-1 trapezoidal integrator, that FIR part can be dropped when the shaper precedes an integrator, which eliminates the extra delay. If there is no integrator, a one-pole low-pass near Nyquist can absorb the delay (it raises resonance and lowers the resonant frequency at high cutoffs). For Newton–Raphson, their eqs. 28–29 give the derivative of the antialiased shaper and its ill-conditioned substitute `0.5 f((x[n]+x[n-1])/2)`. — [Parker16](http://dafx16.vutbr.cz/dafxpapers/20-DAFx-16_paper_41-PN.pdf)
- [PAPER: Holters, DAFx-19, Birmingham; extended in Appl. Sci. 10(1):20, 2020] **Generalisation to stateful systems.** The method applies to any system where the nonlinearity takes a scalar input (including every circuit with a single one-port nonlinearity). Delay-free loops must be recast so the nonlinearity solves the loop. The ADAA delay is compensated by adjusting the system coefficients, merging the antialiased nonlinearity with the integrator. Aliasing reduction is comparable to the memoryless method at modest extra cost; the main price is memory if lookup tables are used for implicit `f` and `F`. Multi-input nonlinearities remain an open problem. — [Holters19](https://www.hsu-hh.de/ant/wp-content/uploads/sites/699/2020/10/DAFx2019_paper_4.pdf); [Appl. Sci. version](https://doi.org/10.3390/app10010020)
- [PAPER: Werner, DAFx20in21 (iZotope)] **Equivalent-circuit view.** Stateful ADAA replaces the nonlinearity and adds a digital filter in cascade with each delay; both add the same delay, compensated by adjusting the sampling period. The paper derives equivalent circuits for 1st- and 2nd-order ADAA applied to reactances, confirming earlier stability proofs and extending them to 2nd order (WDF focus). — [Werner21](https://dafx2020.mdw.ac.at/proceedings/papers/DAFx20in21_paper_42.pdf)
- [PAPER: La Pastina & D'Angelo, DAFx20in22] **Compensation filter.** Inside stateful systems, standard ADAA alters the frequency response and may cause stability problems. Their fix cascades a compensation filter after AA-IIR. With linear-interpolation reconstruction, kernels with a single real negative pole always give stable compensation filters; higher-order kernels need care. On a diode clipper, results depended strongly on the discretisation: in one case aliasing was reshaped, attenuated at low/mid frequencies while some components were boosted. — [LaPastina22](https://dafx2020.mdw.ac.at/Proceedings/papers/DAFx20in22_paper_4.pdf)

**Arbitrary-order IIR kernels and LUT-based ADAA**
- [PAPER: La Pastina, D'Angelo, Gabrielli, DAFx20in21] **Method.** Rational IIR antialiasing kernels (Butterworth, Chebyshev, elliptic) are handled by partial fractions over real and complex poles. Raising the kernel order adds terms but, unlike FIR kernels, does not require higher-order antiderivatives.
- **Tested configurations.** Butterworth order 2 with fc = 0.45 fs; Chebyshev II order 10 with stopband edge 0.61 fs.
- **Limits.** Linear-interpolation reconstruction caps the achievable SNR. The kernels add phase distortion.
- **Operation counts (hard clipper):**
  - OVS-8: 312 FLOPs for its filters plus 8 max and 8 min;
  - AA-FIR-1 (= ADAA1): 5 multiplies/adds and 1 division;
  - AA-FIR-2: 25 multiplies/adds and 2 divisions;
  - AA-IIR: worst case 2 exponentials, 1 division and 16 multiplies/adds per complex pole pair.

  — [LaPastina21](https://dafx2020.mdw.ac.at/proceedings/papers/DAFx20in21_paper_27.pdf)
- [PAPER: Gabrielli & Squartini, DAFx25] **ADAA-LUT.** The antiderivative is obtained by numerically integrating a lookup table, so no closed form is needed and measured curves become usable. LUTs of 8192 or 1024 points were indistinguishable from analytic ADAA; smaller LUTs add minor noise that higher-order interpolation reduces. Computation time fell by up to 67%. Tested on tanh, a simple wavefolder, the Buchla 259 and a diode clipper. — [Gabrielli25](https://dafx25.dii.univpm.it/wp-content/uploads/2025/09/DAFx25_paper_30.pdf)
- [PAPER: Bilbao et al. 2017] Their tanh antiderivatives were tabulated: 1000 points on [0, 10], odd symmetry, cubic Lagrange interpolation, interpolation error about 1e-15. — [Bilbao17](https://aaltodoc.aalto.fi/items/470aab15-1702-4ccf-a148-24e6173079fb)
- [PAPER: Parker et al. 2016] For tanh, `G` (needed by the triangular kernel) is expensive (dilogarithm). They suggest tabulating it with high precision, piecewise segments of higher than linear order, and optionally a log-warped argument. Beyond a large `x0`, `G` grows like `x^2/2`, so it can be extended asymptotically (their eq. 23). — [Parker16](http://dafx16.vutbr.cz/dafxpapers/20-DAFx-16_paper_41-PN.pdf)

**Numerical conditioning (measured here)**
- [HYPOTHESIS; measured here, `verify_adaa.py` section 3] **First-order ADAA of tanh: absolute error vs a 60-digit reference.**
  - float32, direct formula at x̄ = 1: Δ = 1e-2 → 1.6e-6; 1e-3 → 4.4e-5; 1e-4 → 7.1e-4; 1e-5 → 1.2e-2.
  - float32, midpoint fallback `f(x̄)`: Δ = 1e-1 → 2.7e-4; 1e-2 → 2.7e-6.
  - So float32 crosses over near Δ ≈ 1e-2 (both about 2e-6, roughly −114 dB). At x̄ = 3 the direct formula is already worse (1e-5 at Δ = 1e-2).
  - float64: the direct formula stays at or below about 3e-12 down to Δ = 1e-4 (x̄ ≤ 10). It meets the midpoint error near Δ ≈ 1e-5 (about 5e-12 vs 2.7e-12 at x̄ = 1). This matches the notebook's `TOL = 1e-5`.
- [ESTABLISHED; derived here] **Taylor-corrected fallback.** Expanding `F1(x̄ ± D/2)` gives `(F1(x̄+D/2) - F1(x̄-D/2))/D = f(x̄) + f''(x̄) D^2/24 + f''''(x̄) D^4/1920 + ...`. Using `f(x̄) + f''(x̄) D^2/24` as the fallback raises its accuracy from O(D^2) to O(D^4).
- [HYPOTHESIS; measured here, `halfband_stage_estimates.py`] **Taylor fallback in float32 for tanh.** Its error is ≤ 3e-8 for D ≤ 0.05 and ≤ 1.6e-7 for D up to 0.1 (plain midpoint: up to 2.7e-4 at D = 0.1). A float32 threshold around 5e-2 therefore keeps both branches at roughly 1e-6 to 3e-6 or below (about −110 dB). The direct-formula error at D ≈ 5e-2 is interpolated from the measured D = 1e-1 and 1e-2 points.
- [HYPOTHESIS; measured here, `adaa2_conditioning.py`] **Second-order formula in float64 (hard clipper).** Error grows roughly as 1/Δ², worse at large |x| (where `F2 ~ x^2/2`):
  - ramp spacing Δ = 1e-5: 4e-8 at x̄ = 0.5, 9e-6 at x̄ = 3, 1.8e-5 at x̄ = 10;
  - Δ = 1e-3: at most 4.6e-9.

  So `eps = 1e-5` is too small for order 2 at high drive; about 1e-3 is safer.
- [HYPOTHESIS; measured here] **Floor rising with oversampling.** In the ideal-resampling test (section 5), the ADAA2 numerical floor rises with the oversampling factor: −168 → −152 → −133 dB at 108 Hz for ×1/×2/×4, with eps = 1e-6. This is consistent with smaller sample-to-sample differences at higher internal rates.

### Inferences
- **Order choice.** First order is the robust default (LTI in the linear region, one division, mild droop at ≥ 2×). Bilbao's p = 2 gives large extra alias suppression for corner-type shapers but must run at 2× or more because of its fs/3 zero. Bilbao's p = 3 should not be used in production unless its non-LTI small-signal behaviour and singular cases are handled (derived here). Parker's triangular kernel is an LTI-in-linear-region alternative to Bilbao's p = 2, with a milder droop (`[1,4,1]/6`: −2.91 dB at 20 kHz at 88.2 kHz vs −7.32 dB for `[1,1,1]/3`).
- **Delay compensation in parallel paths.** Because the small-signal ADAA response is a known FIR, a dry or parallel branch filtered by the same FIR (`(1+z^-1)/2` for ADAA1, `[1,1,1]/3` or `[1,4,1]/6` for second order) is exactly time- and magnitude-aligned in the linear region. That avoids comb filtering in dry/wet and multiband sums (derived from the linear-region formulas above).
- **Droop compensation.** A static high shelf can partially correct the droop (Bilbao et al. suggest extra linear filtering; Kahles et al. used first-order high shelves to equalise linear interpolators). Exact inversion is impossible because `(1+z^-1)/2` has a zero at Nyquist; compensate only up to about 16–20 kHz. At ≥ 4× internal rate the droop is ≤ 0.56 dB at 20 kHz for ADAA1 and may not need correction.
- **Feedback.** Inside feedback loops (stateful DRIVER circuit models, resonant filters with embedded saturators), plain ADAA must not be dropped in without delay handling (Parker, Holters, Werner, La Pastina & D'Angelo). For ZYGOTE DISTORT, oversampling is the simpler default for stateful models, and ADAA is reserved for memoryless stages.

### Gaps
- Bilbao et al. give no numeric value for `eps`; the values here come from the CCRMA notebook (1e-5) and from measurements in these notes.
- Holters' quantitative aliasing figures and La Pastina et al.'s per-note SNR values were not transcribed (figures only).
- No published, verified analysis was found of Bilbao's p = 3 small-signal non-linearity; the observation here is derived and measured only.

---

## 2. Closed-form antiderivatives for common shapers; handling drive and DC bias

### Takeaway
All common shapers have elementary first antiderivatives. Second antiderivatives are elementary for everything here except tanh, where `F2` needs the dilogarithm `Li2`; it can be computed cheaply and stably with Landen's identity or tabulated. Every formula below was checked by central differences: all errors ≤ 1e-7, consistent with finite-difference truncation and rounding (`verify_adaa.py` section 1).

Drive and bias are handled by applying ADAA to the actual shaper input `u = g*x + b`. ADAA only depends on consecutive values of `u`, so time-varying drive is allowed.

### Cited Findings

**Antiderivative table** (all normalised so `F1(0) = F2(0) = 0`; `sgn` = sign; `a = |x|`)

| Shaper `f(x)` | `F1(x)` | `F2(x)` | Status |
|---|---|---|---|
| `tanh x` | `log cosh x`; overflow-safe: `a + log1p(exp(-2a)) - log 2` | `sgn(x) * [a^2/2 - a log 2 + Li2(-exp(-2a))/2 + π^2/24]` | `F1`: [PAPER: Parker16; Bilbao17]. `F2`: [ESTABLISHED; derived here, verified] |
| tanh, antiderivative of `x tanh x` (`G`, for Parker's triangular kernel) | — | `G(x) = sgn(x) * {[a^2 + 2a log1p(exp(-2a)) - Li2(-exp(-2a))]/2 - π^2/24}` | [PAPER: Parker16 eq. 22, up to the constant π²/24 and the odd-symmetric evaluation added here; verified] |
| Hard clip `clamp(x,-1,1)` | `x^2/2` if `a ≤ 1`, else `a - 1/2` | `x^3/6` if `a ≤ 1`, else `sgn(x)(x^2/2 + 1/6) - x/2` | `F1`: [PAPER: Parker16 eq. 25; Bilbao17 eq. 6 as `(1/4)[(x+1)^2 sgn(x+1) - (x-1)^2 sgn(x-1) - 2]`]. `F2`: [VENDOR DOC: CCRMA notebook]; verified here |
| Hard clip, `G` | — | `x^3/3` if `a ≤ 1`, else `sgn(x)(x^2/2 - 1/6)` | [PAPER: Parker16 eq. 26] |
| `x/(1+|x|)` | `a - log1p(a)` | `sgn(x)[a^2/2 - (1+a) log1p(a) + a]` | [ESTABLISHED; derived here, verified] |
| `atan x` | `x atan x - log1p(x^2)/2` | `(x^2-1)/2 * atan x + x/2 - (x/2) log1p(x^2)` | [ESTABLISHED; derived here, verified] |
| Cubic soft clip `x - x^3/3` (`a ≤ 1`), `±2/3` outside | `x^2/2 - x^4/12`; outside `2a/3 - 1/4` | `x^3/6 - x^5/60`; outside `sgn(x)(x^2/3 - a/4 + 1/15)` | [ESTABLISHED; derived here, verified] |
| `sin x` | `1 - cos x` | `x - sin x` | [ESTABLISHED] |
| `|x|` (full-wave rectifier) | `x|x|/2` | `|x|^3/6` | [ESTABLISHED; verified] |
| `max(x,0)` (half-wave rectifier) | `max(x,0)^2/2` | `max(x,0)^3/6` | [ESTABLISHED; verified] |
| Asymmetric exponential (design example, not a circuit model): `1 - e^{-x}` for `x ≥ 0`; `-k(1 - e^{x/k})` for `x < 0` (unit slope at 0; saturates at +1 and −k) | `x + e^{-x} - 1`; for `x<0`: `-kx + k^2(e^{x/k} - 1)` | `x^2/2 - e^{-x} - x + 1`; for `x<0`: `-k x^2/2 + k^3(e^{x/k} - 1) - k^2 x` | [ESTABLISHED; derived here, verified with k = 0.5] |
| Unbounded exponential `e^x - 1` (Shockley-like) | `e^x - x - 1` | `e^x - x^2/2 - x - 1` | [ESTABLISHED]; clamp the argument to avoid overflow |
| Triangle wavefolder (unit slope for `|x| ≤ 1`, period 4) | with `v = mod(x+1, 4) - 1`: `v^2/2` if `v ≤ 1`, else `2v - v^2/2 - 1` (periodic, continuous) | piecewise cubic (not derived here) | `F1`: [ESTABLISHED; derived here, verified] |
| Bit reducer `round(Qx)/Q` | with `v = |Qx|`, `k = floor(v + 1/2)`: `(k v - k^2/2)/Q^2` (continuous, even) | not derived | [ESTABLISHED; derived here, verified] |
| Polynomial `Σ a_k x^k` | `Σ a_k x^{k+1}/(k+1)` | `Σ a_k x^{k+2}/((k+1)(k+2))` | [ESTABLISHED] |
| Chebyshev `T_n` (n ≥ 2) | `[T_{n+1}/(n+1) - T_{n-1}/(n-1)]/2` minus its value at 0 | apply the identity again | [ESTABLISHED; identity verified for n = 2..8, max error 2.2e-8] |

**Evaluation notes**
- [ESTABLISHED; implemented and verified here] **Dilogarithm for the tanh `F2`.** Use Landen's identity `Li2(z) = -½ ln²(1-z) - Li2(z/(z-1))`. For `z = -e^{-2a}` in [−1, 0], `w = z/(z-1)` lies in [0, ½], so the power series `Σ w^k/k^2` converges at least as fast as `2^-k`; about 60 terms give double precision. The check reproduces `Li2(-1) = -π²/12` to about 1e-16. Evaluating at `|x|` and using odd symmetry avoids the overflow of `e^{-2x}` for negative x. — derivation and check in `verify_adaa.py`
- [PAPER: Parker et al. 2016] Setting the integration constants so that `F(0) = 0` minimises numerator cancellation; a constant offset cancels in the difference anyway. — [Parker16](http://dafx16.vutbr.cz/dafxpapers/20-DAFx-16_paper_41-PN.pdf)
- [PAPER: Esqueda et al. 2017, Appl. Sci.] For the Lockhart wavefolder, the antiderivative of the Lambert-W based transfer function can be written in terms of W itself, so `F` costs little more than `f`; the Serge wavefolder also has a closed form. — [Esqueda dissertation record](https://aaltodoc.aalto.fi/items/a46ae786-3014-4c49-a409-957b4c330bcd)
- [ESTABLISHED] **Polynomials need no threshold.** For `x^k`, the first-order ADAA divided difference is `(a^{k+1} - b^{k+1}) / ((k+1)(a - b)) = (1/(k+1)) Σ_{j=0..k} a^j b^{k-j}`. Polynomial shapers (including Chebyshev exciters) can therefore be antialiased exactly, with no division and no ill-conditioning.
- [ESTABLISHED; derived here] **Piecewise shapers can branch by region.** For the hard clipper: both samples in the linear region → `(a+b)/2` exactly; both saturated on the same side → `±1`. Only mixed pairs need the general formula, which removes most division and cancellation cases.

**Drive and DC bias**
- [ESTABLISHED; follows from Parker eq. 9] The ADAA output depends only on two consecutive shaper inputs. Applying it to `u[n] = g[n] x[n] + b[n]` is therefore exact under the method's piecewise-linear assumption, even when `g` and `b` are automated. Post-gain (for example `1/g` loudness compensation) multiplies the output.
- [ESTABLISHED; derived here from the conditioning analysis] **Thresholds live in `u` units.**
  - Large `g` increases `|Δu|` (fewer fallbacks).
  - It also increases `|F1(u)|` and `|F2(u)|` (≈ `|u|` and `u^2/2` for saturators), so cancellation grows. Measured here, the order-2 error at x̄ = 10 is 1.8e-5 at Δ = 1e-5.
  - Very high drive therefore favours double precision and, for order 2, larger thresholds.
- [HYPOTHESIS] **Bias.** Bias `b` and asymmetric shapers (rectifiers, the exponential example) create DC and level-dependent offsets. A DC blocker (one-pole high-pass, a few Hz) after the shaper or after decimation is needed. Bias should enter the ADAA input `u`, not be added after the shaper.

### Inferences
- Every shaper planned for ZYGOTE DISTORT (tanh, atan, rational, cubic, exponential asymmetric, rectifiers, hard clip, triangle or sine folders, bit reducer, Chebyshev/polynomial exciters) supports at least first-order ADAA in closed form. Measured or exotic curves can use ADAA-LUT (Gabrielli & Squartini 2025).
- tanh second order is feasible (Li2 via Landen's identity, or a LUT). Its extra benefit over ADAA1 + 2× oversampling should be measured before paying the cost.

### Gaps
- `F2` for the triangle folder and the bit reducer was not derived in these notes (straightforward, but unverified).
- No published closed-form ADAA for multi-parameter tube or diode circuit curves was checked beyond the wavefolder papers.

---

## 3. polyBLAMP and other band-limited corner corrections vs ADAA

### Takeaway
BLAMP / polyBLAMP methods correct a few samples around each corner (a slope discontinuity) of a piecewise-linear shaper. They need the fractional position of the corner and the local slope.

The 4-point version gained about 20 dB SNR on hard-clipped sines and triangles, with 1–3 samples of latency, signal-dependent cost and no overshoot. Performance falls above about 3 kHz fundamentals because corner estimation becomes inaccurate.

ADAA is general (any shaper with a known or tabulated antiderivative), has constant cost and needs no event detection. No head-to-head ADAA vs polyBLAMP study was found.

### Cited Findings
- [PAPER: Esqueda, Bilbao, Välimäki, IEEE TSP 64(20):5255–5267, 2016] **The method.** An ideal bandlimited-ramp model gives a post-processing correction: samples near each clipping point are modified to simulate the Gibbs phenomenon. It requires the fractional delay of the clipping point and the first derivative of the unclipped signal there. Results:
  - average SNR improvement of about 12 dB (2-point) and 20 dB (4-point);
  - more efficient and lower latency than oversampling, with no overshoot beyond the clipping level.

  — [Esqueda dissertation record](https://aaltodoc.aalto.fi/items/a46ae786-3014-4c49-a409-957b4c330bcd); DOI [10.1109/TSP.2016.2585091](https://doi.org/10.1109/TSP.2016.2585091)
- [PAPER: Esqueda et al. 2016 TSP] **2-point polyBLAMP residual** (from the double integral of the linear B-spline; Table I). With `d` in [0, 1) the fractional corner position, the residual is `d^3/6` on [−T, 0] and `-d^3/6 + d^2/2 - d/2 + 1/6` on [0, T].
- **Parameter estimates.** Slope `μ = s[n_b] - s[n_a]` from the samples on either side of the corner; corner position `d = (sgn(s[n_a]) L - s[n_a]) / μ` for clipping threshold `L`.
- **Corrections.** `ρ0 = |μ| d^3/6` and `ρ1 = |μ|(-d^3/6 + d^2/2 - d/2 + 1/6)` are applied with the polarity of the clipping point. The detector compares a per-sample "clipped" flag with the previous one; the pseudocode in Table II outputs with one sample of delay. — same source
- [PAPER: Esqueda et al. 2016 TSP] **4-point polyBLAMP** comes from the double integral of the cubic B-spline (Table III).
  - Values at d = 0, transcribed here: `1/120, 7/30, 1/120, 0`, consistent with direct integration of the cubic B-spline.
  - The higher sensitivity to estimation errors calls for a cubic Lagrange fit over 4 samples and Newton–Raphson on `aD^3 + bD^2 + cD + e + sgn(s[n_a]) L = 0` with initial guess `D0 = 1.5`. — same source
- [PAPER: Esqueda et al. 2016 TSP] **Average SNR improvements, 400–3100 Hz (Table IV):**

  | Method | Sine | Triangle |
  |---|---|---|
  | OS×2 | 9.2 dB | 9.5 dB |
  | OS×4 | 11.9 dB | 12.5 dB |
  | 2-point polyBLAMP | 11.8 dB | 13.2 dB |
  | 4-point polyBLAMP | 19.5 dB | 20.4 dB |

  - The oversampling baselines used very short linear-phase FIRs: `H2(z) = 0.5 + z^-1 + 0.5z^-2` and the 7-tap triangular `H4`, used for both interpolation and decimation. The OS reference is therefore weak.
  - Latency: 2-point 1 sample, 4-point 3 samples; OS×2 and OS×4 with those filters: 2 and 6 samples.
  - Python times for 1 s (Table V): 100 Hz sine — OS2 264 ms, OS4 780 ms, 2-point 64.1 ms, 4-point 104 ms; 3 kHz sine — 263, 784, 128 and 686 ms.
  - Harmonic guitar-like signal, BSS-Eval SDR against a 100×-oversampled reference: 45.3 dB trivial, 56.2 dB OS×4, 58.4 dB 4-point.
  - One sentence in the accepted manuscript credits about 20 dB to the 2-point method; this conflicts with Table IV and the abstract (20 dB = 4-point) and looks like a typo. — same source
- [PAPER: Esqueda, Välimäki, Bilbao, EUSIPCO 2016, pp. 1043–1047] **Soft clipping.** For piecewise soft clippers (discontinuity in the 2nd derivative), an integrated-BLAMP correction reduces low-frequency aliasing by up to about 50 dB (4-point). Combined with minimal oversampling, it improved results for fundamentals below 8 kHz. — [Esqueda dissertation record](https://aaltodoc.aalto.fi/items/a46ae786-3014-4c49-a409-957b4c330bcd)
- [PAPER: Esqueda, Pöntynen, Välimäki, Parker, DAFx-17 (Buchla 259 wavefolder)] **BLAMP function** `R_BL(t) = t[1/2 + Si(π fs t)/π] + cos(π fs t)/(π^2 fs)`, with `Si` the sine integral. The model used 2-point polyBLAMP together with 8× oversampling to band-limit the wavefolding corners. — same record
- [PAPER: Esqueda et al. 2016 TSP; Lockhart/Serge 2017] An earlier DAFx-16 paper ("Rounding corners with BLAMP", pp. 121–128) extended BLAMP to other piecewise-linear operations such as rectification. Not accessed directly; cited via the later papers. — same record
- [PAPER: Kahles et al. 2019] Both bandlimited correction functions and ADAA beat oversampling in efficiency for waveshaping. However, they need, respectively, the location of the affected samples or the antiderivative; oversampling needs neither and works with any nonlinear system. — [Kahles19](https://acris.aalto.fi/ws/portalfiles/portal/34665796/ELEC_Kahles2019_Oversampling_JAES.pdf)

### Inferences
- [HYPOTHESIS] polyBLAMP suits few-corner piecewise-linear shapers (hard clip, rectifiers, triangle folders) at moderate fundamentals. Its event-driven, signal-dependent cost and estimation fragility at high frequencies, multi-corner folds and noisy or polyphonic input make it a worse default than ADAA for a general multi-engine processor.
- [HYPOTHESIS] For ZYGOTE DISTORT: ADAA (plus oversampling) as the main mechanism. polyBLAMP only as an optional research item for the hard clipper, where ADAA2 already gives large gains (section 5).

### Gaps
- No peer-reviewed head-to-head comparison of ADAA and polyBLAMP under identical conditions (same shaper, metric and oversampling) was found.
- The DAFx-16 BLAMP paper and the EUSIPCO-2015 soft-clipping paper were not read directly.

---

## 4. Oversampling filter design for nonlinear processing

### Takeaway
Use cascades of 2× half-band stages.
- Only the stage next to the base rate needs a narrow transition band; later stages can be very short because they only have to protect what the final stage keeps. hiir gives the rule `TBW[s] = (TBW[s-1] + 0.5)/2`.
- Linear-phase half-band FIRs give exact delay compensation but cost latency: about 0.8 ms at 48 kHz and about 1.6 ms at 44.1 kHz for 100 dB with a 20 kHz passband, up and down combined (estimated here).
- Polyphase allpass (Valenzuela–Constantinides / hiir) half-band IIRs reach about 95–157 dB with 2–12 coefficients per stage and only 3–6 base samples of total up+down delay (hiir's published 2×–8× designs). They are minimum-phase (phase distortion near the band edge) and extremely flat in the passband.
- JUCE's `dsp::Oversampling` offers both, up to 16×, and relaxes attenuation by 10 dB per later stage.

### Cited Findings

**Kahles et al. 2019 (JAES 67(6):440–449, DOI 10.17743/jaes.2019.0012)**
- [PAPER: Kahles et al. 2019] **Setup.** fs = 44.1 kHz with M = 8 (chosen as "generally sufficient for distortion-based audio processing", citing Yeh's 2009 thesis). Each filter's passband was held within ±0.5 dB from 0 to 16 kHz (cascade within ±1 dB). Stopband attenuation was at least 40 dB from 28.1 kHz, the frequency that aliases to 16 kHz.
- **Filters tested.** Interpolators: ZOH, linear interpolation, each with a first-order high shelf. Decimators: IFIR (N1 = 11, N2 = 13, interpolation factor 4), 3rd-order elliptic (Rp 1 dB, Rs 28 dB), leaky CIC (δ = 2^-15, D = 1) with a shelf.
- **Operation counts at M = 8 (Table 1):** IFIR 177, elliptic 104, CIC 113.
- **Results.**
  - With ZOH, aliasing became audible above 554 Hz.
  - Linear interpolation plus shelf was sufficient for upsampling.
  - All decimators improved on the trivial case. Only the CIC achieved perceptually sufficient suppression (ANMR below −10 dB) across 27.5–4186 Hz with hard clipping (threshold 0.1).
- **Phase.** Linear phase is usually not needed in audio and can be harmful (pre-ringing, unnecessary delay); minimum-phase IIR filters can be considered.
- **Scope.** Lower factors (2× or 4×) may be acceptable for gentler nonlinearities, but decimator design for them was left open. — [Kahles19](https://acris.aalto.fi/ws/portalfiles/portal/34665796/ELEC_Kahles2019_Oversampling_JAES.pdf)

**Carson, Välimäki, Wright, Bilbao (arXiv:2501.18470v1, 2025; preprint, venue not stated)**

Extracted via a model summary of the arXiv HTML; verify against the PDF before quoting.
- [PAPER] **Specification.** For oversampled (neural) distortion models: passband 0–16 kHz, ≤ 0.5 dB ripple; stopband from 28.1 kHz at about 120 dB.
- **Filters:**
  - elliptic half-band IIR (n0 = n1 = 3) reaching about 119.7 dB at 18 operations/sample, no pure delay;
  - half-band FIR of order 54: 27 samples latency, 42 operations (14 multiplies, 28 adds);
  - for M = 8, the cascaded half-band IIR costs 126 operations/sample vs 294 for the cascaded half-band FIR;
  - a narrowband Kaiser FIR needed order 3318 vs 2254 for Remez at the same specification.
- **NMR at M = 8 (4186 Hz):** FFT resampling −80.4 dB, cascaded half-band IIR −72.2 dB, cascaded half-band FIR −68.2 dB.
- **High-gain models.** NMR was above −10 dB in 11 of 14 models at M = 1 and below −10 dB in all at M = 8.
- **Recommendations.**
  - 120 dB stopband.
  - Kaiser preferred over Remez, because of its monotonically decreasing stopband ripple (Remez increased low-frequency aliasing for some models).
  - Cascaded half-band IIR unless linear phase is required.

  — [Carson25](https://arxiv.org/html/2501.18470v1)

**hiir (Laurent de Soras; WTFPL licence)**
- [VENDOR DOC: hiir readme] **Filter.** A two-path polyphase IIR, a symmetric half-band elliptic low-pass with an extremely flat passband; design class `PolyphaseIir2Designer`; SIMD variants (SSE/AVX/AVX-512/NEON); the number of coefficients is a compile-time template parameter.
- **Design references:** Valenzuela & Constantinides (1983) and Krukowski & Kale, ISCAS 2001.
- **Delay.** Group and phase delay are flat from DC up to about Fs/20, then rise towards the cutoff.
- **Multistage rule** (example: 16×, 96 dB, 0.49·Fs passband): `TBW = 0.01, 0.255, 0.3775, 0.43865` per stage, i.e. `TBW[s] = (TBW[s-1] + 0.5)/2`.
- **Advice.** The best performance is a hiir stage next to the base rate with polyphase FIR (SIMD-friendly) for the later stages; 1–2 coefficient IIR stages bring little benefit. Residual aliasing accumulates over cascaded stages. — [hiir mirror: readme.txt](https://github.com/LostRobotMusic/hiir)
- [VENDOR DOC: hiir `oversampling.txt`] **Ready-made designs** with an integer total up+down phase delay, measured at 4 kHz for a 44.1 kHz base rate, chosen so the dry signal can be compensated with a plain integer delay. Stages are listed from the base rate upward.

  | Ratio | Total delay | Bandwidth @ 44.1 kHz | Stages: coefficients (attenuation, TBW) |
  |---|---|---|---|
  | 2× | 2.0 spl | 20961 Hz | 6 (64.6 dB, 0.0247) |
  | 2× | 3.0 spl | 20534 Hz | 8 (94.9 dB, 0.0344) |
  | 2× | 4.0 spl | 20213 Hz | 10 (125.6 dB, 0.0416) |
  | 2× | 5.0 spl | 19968 Hz | 12 (156.7 dB, 0.0472) |
  | 4× | 4.0 spl | 19084 Hz | 8 (101.7 dB) + 3 (99.2 dB, TBW 0.284) |
  | 4× | 5.0 spl | 20428 Hz | 10 (121.0 dB) + 4 (121.0 dB, TBW 0.262) |
  | 4× | 6.0 spl | 20594 Hz | 12 (140.7 dB) + 5 (140.4 dB, TBW 0.241) |
  | 8× | 4.0 spl | 19649 Hz | 7 (96.0 dB) + 3 (96.3 dB) + 2 (97.6 dB) |
  | 8× | 5.0 spl | 19280 Hz | 8 (115.2 dB) + 4 (115.3 dB) + 3 (115.1 dB) |
  | 8× | 6.0 spl | 19006 Hz | 10 (145.2 dB) + 4 (129.6 dB) + 3 (142.3 dB) |
  | 8× | 6.0 spl | 19814 Hz | 10 (133.7 dB) + 5 (133.5 dB) + 3 (133.4 dB) |

  The upsampler and the downsampler do not each take half the total delay (the downsampler runs half a base sample early). — [hiir mirror: oversampling.txt](https://github.com/LostRobotMusic/hiir)
- [ESTABLISHED; checked here] hiir's TBW equals `(fs/2 - f_pass)/fs`. For example, 0.0416 × 44100 = 1836 Hz → 22050 − 1836 = 20214 Hz, matching the listed 20213 Hz bandwidth.

**Valenzuela & Constantinides; power complementarity**
- [PAPER: Valenzuela & Constantinides] "Digital signal processing schemes for efficient interpolation and decimation", IEE Proceedings G 130(6):225–235, Dec. 1983, DOI 10.1049/ip-g-1.1983.0044. Index terms include interpolation, decimation, modular structure and an analytic equiripple solution. Full text not accessed. — [DOI record](https://doi.org/10.1049/ip-g-1.1983.0044)
- [ESTABLISHED] **Why the passband is so flat.** The two-path allpass half-band `H(z) = [A0(z^2) + z^-1 A1(z^2)]/2` is power-complementary with its high-pass mate (`|H|^2 + |H_c|^2 = 1`, since both paths are allpass). Passband deviation is therefore of order `δs^2/2` (negligible at 100 dB stopband). This matches hiir's "extremely flat" description.

**JUCE `dsp::Oversampling` (AGPLv3 / commercial dual licence)**
- [VENDOR DOC: JUCE source] **Factors and filter types.** 2^factor oversampling with factor 0–4 (2, 4, 8 or 16×) via `jassert(isPositiveAndBelow(newFactor, 5))`. Two types: `filterHalfBandFIREquiripple` (linear phase, maximum latency) and `filterHalfBandPolyphaseIIR` (phase compromised near Nyquist, minimum latency). — [juce_Oversampling.h](https://github.com/juce-framework/JUCE/blob/master/modules/juce_dsp/processors/juce_Oversampling.h); [juce_Oversampling.cpp](https://github.com/juce-framework/JUCE/blob/master/modules/juce_dsp/processors/juce_Oversampling.cpp)
- [VENDOR DOC: JUCE source] **Default per-stage specifications** (stage n = 0 is next to the base rate; same numbers for FIR and IIR):

  | Setting | Transition width, first stage (up / down) | Transition width, later stages (up / down) | Stopband (up / down) |
  |---|---|---|---|
  | Max quality | 0.05 / 0.06 | 0.10 / 0.12 | −90+10n / −75+10n dB |
  | Normal quality | 0.06 / 0.075 | 0.12 / 0.15 | −70+8n / −60+8n dB |

  At max quality and 16×, the last stage gets −60 dB up and −45 dB down. — [juce_Oversampling.cpp](https://github.com/juce-framework/JUCE/blob/master/modules/juce_dsp/processors/juce_Oversampling.cpp)
- [VENDOR DOC: JUCE source] **Design methods.**
  - FIR: `designFIRLowpassHalfBandEquirippleMethod`, based on Zahradník, "Design of Half-Band FIR Filters for Signal Compression" (equiripple-like, non-iterative, linear phase). The code uses the half-band structure (symmetric, every second tap zero except the centre).
  - IIR: `designIIRLowpassHalfBandPolyphaseAllpassMethod`, "based on Valenzuela and Constantinides": second-order allpass sections on a direct and a delayed path summed at the end; passband gain +6 dB to compensate.
- **Latency.**
  - FIR stage: `(orderUp + orderDown)/2` at the stage rate.
  - IIR stage: phase delay estimated at a very low frequency (0.0001 normalised).
  - Stage latencies are divided by the cumulative factor.
  - `useIntegerLatency` adds a Thiran fractional delay (`DelayLine<..., Thiran>`, capacity 8) so the total reported latency is an integer. — [juce_FilterDesign.h](https://github.com/juce-framework/JUCE/blob/master/modules/juce_dsp/filter_design/juce_FilterDesign.h); [juce_Oversampling.cpp](https://github.com/juce-framework/JUCE/blob/master/modules/juce_dsp/processors/juce_Oversampling.cpp)

**Kaiser-based estimates for ZYGOTE DISTORT specifications (derived here, `halfband_stage_estimates.py`)**
- [ESTABLISHED; derived here] **Method.**
  - Kaiser length estimate `N ≈ (A - 7.95)/(14.36 Δf) + 1` (Kaiser window design as in Oppenheim & Schafer, *Discrete-Time Signal Processing*; Carson et al. use the companion `β = 0.1102(A - 8.7)`), rounded up to a half-band length `4m - 1`.
  - Stage s runs at `R_s = 2^s fs` with passband `fp` and stopband `R_s/2 - fp`, so `Δf = 1/2 - 2fp/R_s`. This is the hiir recursion; aliasing is allowed only into `fp..fs/2`.
  - Polyphase cost per low-rate sample ≈ `(N+1)/4 + 1` multiplies (symmetric pairs plus centre tap).
- [ESTABLISHED; computed here] **Results.** "Multiplies" is the cumulative count per base-rate sample, per channel, per direction. "Latency" is linear-phase, up plus down.

  | Base rate, attenuation | Stage taps (×2, ×4, ×8, ×16, ×32) | Multiplies (2×, 4×, 8×, 16×, 32×) | Latency (2×, 4×, 8×, 32×) |
  |---|---|---|---|
  | 48 kHz, 100 dB | 79, 23, 19, 19, 15 | 21, 35, 59, 107, 187 | 39.0 spl (0.81 ms), 44.5, 46.75, 48.3 spl (1.01 ms) |
  | 48 kHz, 120 dB | 95, 31, 23, 19, 19 | — | 47.0 spl (0.98 ms) at 2×, 58.9 spl (1.23 ms) at 32× |
  | 44.1 kHz, 100 dB | 139, 27, 19, 19, 15 | 36, 52, 76, 124, 204 | 69.0 spl (1.56 ms) at 2×, 79.3 spl (1.80 ms) at 32× |

  Stage-1 TBW is 0.0833 at 48 kHz but only 0.0465 at 44.1 kHz; that is why 44.1 kHz stage-1 filters are almost twice as long. Equiripple designs need fewer taps (Carson et al.: 2254 vs 3318 for one spec).

### Inferences
- [HYPOTHESIS] **Latency and CPU are dominated by the stage next to the base rate.** Going from 2× to 32× adds only about 9 base samples of linear-phase latency (48 kHz, 100 dB) but many shaper evaluations: 32 per base sample at 32×. At high factors the nonlinearity, not the filters, is the main cost.
- [HYPOTHESIS] **Why JUCE relaxes later stages.** Energy that later decimators must reject sits at very high harmonic orders (near `2^s fs/2`), where shaper spectra have decayed. For harmonics falling 12 dB/octave (corners) this plausibly holds; for jump-type shapers (bit reduction, 6 dB/octave) it is weaker, so do not relax below about 80–90 dB for those.
- [HYPOTHESIS] **Pass band.** Allowing aliasing into `fp..fs/2` (the Kahles/Carson 28.1 kHz convention for 16 kHz, or `fs - 20 kHz` for 20 kHz) halves the first-stage length compared with protecting the band up to fs/2.
- [HYPOTHESIS] **Dry/wet.** For linear phase, the dry path needs only an integer delay. For IIR, either use hiir's integer-delay designs (phase matched at 4 kHz only) or, better, mix inside the oversampled domain before the shared decimator (see section 7).

### Gaps
- The Valenzuela & Constantinides full text was not accessed, so its design formulae are not reproduced.
- How JUCE normalises its transition width (to the stage's high or low rate) was not verified.
- Exact per-coefficient operation counts of hiir and of JUCE's IIR stage were not checked in code; measure in profiling.
- Whether JUCE accepts more than 4 manually added stages (32×) was not verified.

---

## 5. How much oversampling is needed for which nonlinearity and sample rate; adaptive policies

### Takeaway
The required factor is set by how fast the shaper's harmonics decay, which depends on its smoothness, and by the drive:
- smooth saturators (tanh) at moderate drive: 4× trivial, or 2× with ADAA1;
- corner shapers (hard clip, rectifiers, triangle folds), whose harmonics fall about 12 dB/octave: gain only about 12 dB per doubling on average (7–24 dB, irregular at high f0) and need ADAA plus 4–8× for high-quality results;
- jump shapers (bit reduction): oversampling helps little (about 6 dB per doubling at low f0, often less at high f0), so ADAA1 or deliberate acceptance of aliasing is the realistic choice.

Published guidance clusters at 8× (sometimes 16×) for high-quality distortion. No peer-reviewed adaptive or "intelligent" oversampling scheme was found.

### Cited Findings
- [ESTABLISHED] **Smoothness rule.** A discontinuity in the n-th derivative of a waveform gives a spectral roll-off of about 6(n+1) dB/octave: jump → 6 dB/octave (bit reduction, sign), corner → 12 (hard clip, rectifier, piecewise-linear folds), curvature break → 18 (piecewise soft clippers such as the cubic). — [J. O. Smith, SASP: Relation of smoothness to roll-off rate](https://ccrma.stanford.edu/~jos/sasp/Relation_Smoothness_Roll_Off_Rate.html)
- [PAPER: Esqueda et al. EUSIPCO 2016] Piecewise soft clipping introduces discontinuities in the second derivative of the signal. — [Esqueda dissertation record](https://aaltodoc.aalto.fi/items/a46ae786-3014-4c49-a409-957b4c330bcd)
- [PAPER: Bilbao et al. 2017] In audio applications the input is typically upsampled by 8 or 16. Aliasing below the first harmonic matters most because it is limited only by the hearing threshold, whereas high-frequency aliases between harmonics are masked (citing Lehtonen et al. 2012). — [Bilbao17](https://aaltodoc.aalto.fi/items/470aab15-1702-4ccf-a148-24e6173079fb)
- [PAPER: Kahles et al. 2019] 8× is generally sufficient for distortion processing (citing Yeh 2009) and handles even the most aggressive waveshapers. 2× or 4× may be perceptually acceptable for less distorting nonlinearities. — [Kahles19](https://acris.aalto.fi/ws/portalfiles/portal/34665796/ELEC_Kahles2019_Oversampling_JAES.pdf)
- [PAPER: Parker et al. 2016] Hard clipper at gain 10 with no antialiasing needed 12× (529.2 kHz) for 46.7 dB SNR. — [Parker16](http://dafx16.vutbr.cz/dafxpapers/20-DAFx-16_paper_41-PN.pdf)
- [PAPER: Carson et al. 2025, preprint] For 14 high-gain neural distortion models, 8× brought NMR below −10 dB for all. At 1×, 11 of 14 exceeded −10 dB. — [Carson25](https://arxiv.org/html/2501.18470v1)
- [PAPER: Esqueda et al. 2017, Appl. Sci.] Lockhart folder: ADAA1 at 2× ≈ 8× oversampling (ANMR below −10 dB up to about 4.2 kHz). Smoother Serge folder: ADAA1 at 1× ≈ 2× oversampling. — [Esqueda dissertation record](https://aaltodoc.aalto.fi/items/a46ae786-3014-4c49-a409-957b4c330bcd)
- [PAPER: Kraght, "Aliasing in digital clippers and compressors", JAES 48(11):1060–1064, Nov. 2000] An early AES treatment of aliasing in clippers and compressors; cited by Bilbao et al. 2017 and Esqueda et al. 2016. Content not accessed. — reference list of [Bilbao17](https://aaltodoc.aalto.fi/items/470aab15-1702-4ccf-a148-24e6173079fb)
- [ESTABLISHED; derived here from sampling theory] **Polynomial shapers.** A polynomial of order N applied to a signal band-limited to B yields components up to N·B. At internal rate `L·fs`, those components fold to `L·fs - f`. All folded components land above B, where the decimator removes them, if `L ≥ (N+1)·B/fs`. Examples at 48 kHz with B = 20 kHz: N = 3 → 2×; N = 5 or 7 → 4×; N = 9 → 8× (powers of two). Pre-filtering the exciter input to a lower B relaxes this.
- [ESTABLISHED] **Host sample rate.** Aliasing depends on the internal rate `L·fs`: at 96 kHz, half the factor gives the same internal rate as at 48 kHz, and aliases landing in 20–48 kHz are inaudible (they still exist if later stages are nonlinear).

**Measured here** [HYPOTHESIS; `verify_adaa.py` section 4]

Alias-to-signal ratio (ASR) in dB: non-harmonic energy in 0–20 kHz relative to harmonic energy. Conditions:
- base rate 48 kHz, coherent sine with a prime number of cycles (N = 16384 at the base rate);
- ideal resampling: the input is synthesised directly at L·48 kHz and the band is read straight from the oversampled spectrum, so filter imperfections are excluded;
- float64, ADAA thresholds 1e-7 (order 1) and 1e-6 (order 2);
- values below about −150 dB are numerical floor;
- "triv" = no ADAA.

| tanh, g = 5 | triv ×1 | ×2 | ×4 | ×8 | ×16 | ADAA1 ×1 | ×2 | ×4 | ×8 | ADAA2 ×1 | ×2 | ×4 |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| 987 Hz | −81.2 | floor | floor | floor | floor | −87.5 | floor | floor | floor | −93.9 | floor | floor |
| 4005 Hz | −21.8 | −54.2 | −118.7 | floor | floor | −28.8 | −68.1 | −139.3 | floor | −36.1 | −82.5 | floor |
| 8001 Hz | −16.1 | −32.7 | −65.0 | −129.4 | floor | −33.1 | −55.7 | −93.9 | floor | −42.0 | −74.5 | −120.6 |

At 108 Hz every configuration is at the numerical floor.

| Hard clip, g = 10 | triv ×1 | ×2 | ×4 | ×8 | ×16 | ×32 | ADAA1 ×1 | ×2 | ×4 | ×8 | ADAA2 ×1 | ×2 | ×4 |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| 108 Hz | −63.8 | −78.0 | −90.6 | −102.7 | −114.7 | −126.8 | −72.8 | −95.4 | −115.0 | −133.2 | −79.8 | −109.8 | −132.6 |
| 987 Hz | −37.4 | −48.2 | −61.7 | −74.6 | −85.8 | −98.7 | −51.8 | −63.7 | −85.0 | −107.6 | −61.4 | −77.5 | −106.0 |
| 4005 Hz | −14.5 | −28.7 | −40.5 | −62.9 | −72.3 | −80.2 | −22.8 | −43.8 | −63.7 | −92.9 | −29.8 | −57.8 | −84.5 |
| 8001 Hz | −11.9 | −20.4 | −34.8 | −44.2 | −68.5 | −75.5 | −28.1 | −42.3 | −63.2 | −77.9 | −37.9 | −64.5 | −92.4 |

| Triangle folder, g = 4 | triv ×1 | ×2 | ×4 | ×8 | ×16 | ×32 | ADAA1 ×1 | ×2 | ×4 | ×8 |
|---|---|---|---|---|---|---|---|---|---|---|
| 108 Hz | −59.3 | −73.2 | −85.7 | −97.8 | −109.9 | −122.0 | −68.7 | −90.7 | −109.9 | −128.4 |
| 987 Hz | −29.9 | −44.0 | −57.1 | −69.1 | −81.4 | −93.4 | −38.4 | −60.6 | −81.7 | −99.9 |
| 4005 Hz | −1.4 | −20.0 | −31.0 | −42.6 | −54.9 | −68.3 | −10.1 | −37.6 | −55.4 | −70.2 |
| 8001 Hz | +6.2 | −17.4 | −24.8 | −35.1 | −49.4 | −59.6 | −14.2 | −33.9 | −48.8 | −74.5 |

| Bit reducer, Q = 8, g = 1 | triv ×1 | ×2 | ×4 | ×8 | ×16 | ×32 | ADAA1 ×1 | ×2 | ×4 | ×8 |
|---|---|---|---|---|---|---|---|---|---|---|
| 108 Hz | −37.6 | −44.0 | −50.0 | −56.2 | −62.2 | −68.2 | −50.0 | −63.9 | −75.9 | −88.6 |
| 987 Hz | −27.6 | −34.2 | −40.4 | −46.2 | −52.6 | −58.4 | −41.7 | −56.8 | −69.5 | −79.4 |
| 4005 Hz | −27.6 | −29.2 | −31.0 | −37.7 | −46.8 | −53.4 | −41.5 | −52.7 | −59.3 | −68.8 |
| 8001 Hz | −27.5 | −30.1 | −31.2 | −33.1 | −43.2 | −49.2 | −46.8 | −47.2 | −62.3 | −64.8 |

What the tables show:
- Hard clip at 987 Hz: ADAA1 ×4 (−85.0 dB) ≈ trivial ×16 (−85.8 dB). This agrees in direction with Parker's Table 1 (rectangular kernel at 4× ≈ trivial at 12×).
- ADAA2 ×4 reaches −106 dB at 987 Hz and −84.5 dB at 4005 Hz.
- Bit reduction behaves like quantisation noise: trivial ×1 is about −27.6 dB at every frequency, and oversampling helps slowly.
- The triangle folder at 8 kHz without antialiasing has more alias than harmonic energy in band (+6.2 dB).

**Adaptive / "intelligent" oversampling**
- [HYPOTHESIS] No peer-reviewed adaptive-oversampling method for audio distortion was found. Practical constraints:
  - Changing the factor changes latency, which host delay compensation must track.
  - The factor should therefore be chosen at prepare time (quality mode, host rate, offline-render flag), not per block. Alternatively, report and pad to the worst-case latency of the active mode.
  - Signal-adaptive ideas (factor from drive, shaper class and input high-frequency energy) are plausible but unvalidated.

### Inferences
- [HYPOTHESIS] **Starting points by shaper class**, from the published results plus the measurements above (internal rates for a 48 kHz host):
  - smooth saturators: 96 kHz with ADAA1 (Standard), 192 kHz (HQ);
  - corner shapers: 192 kHz with ADAA2 or ADAA1 (Standard), 384 kHz (HQ);
  - jump shapers: 192 kHz with ADAA1, or 1× without antialiasing as a deliberate lo-fi mode;
  - polynomial exciters: the `(N+1)·B/fs` rule, without ADAA.
- [HYPOTHESIS] Series chains of several engines multiply bandwidth (the order of a cascade is the product of the orders). The internal rate should satisfy the hardest active engine, and the whole nonlinear section should run inside one up/down pair.

### Gaps
- No published measurements were found for 32×, for cascaded multi-engine chains, or for perceptual thresholds specific to bit reduction or foldback.
- The measurements here use single sines, ideal resampling and unweighted ASR (no masking model). Multitone, intermodulation and ANMR measurements remain to be done.

---

## 6. Aliasing measurement methods

### Takeaway
The literature separates harmonics from aliases in four ways:
- (a) additive resynthesis of an ideal harmonic signal from the measured (or analytic) harmonic amplitudes and phases, then subtraction;
- (b) spectrogram masks built from a highly oversampled reference (sweeps);
- (c) SDR via BSS-Eval against a 100× reference (time-varying signals);
- (d) coherent sampling with prime cycle counts, where every non-harmonic DFT bin is alias (used here).

Metrics are SNR/ASR (often band-limited to 16 kHz) and the A-weighted noise-to-mask ratio (ANMR), with −10 dB as the audibility threshold.

### Cited Findings
- [PAPER: Parker et al. 2016] **Spectrogram mask (sweeps).** A mask is built from an "ideal" version processed at Fs = 11.2 MHz by keeping bins above −30 dB. SNR = power inside the mask / power outside. Test signals: 0–22 kHz linear sweeps; tanh gain 5; hard clip gain 10. — [Parker16](http://dafx16.vutbr.cz/dafxpapers/20-DAFx-16_paper_41-PN.pdf)
- [PAPER: Bilbao et al. 2017] **Additive resynthesis.** SNR = power of the desired part / power of the residual. The ideal alias-free signal is synthesised by Fourier analysis and additive synthesis (following Välimäki 2005). Signals are low-pass filtered to 16 kHz before computing SNR. Sines 1–10 kHz, peak amplitude 10; base 44.1 kHz, methods at 88.2 kHz; reference oversampling synthesised at the target rate to bypass filter effects. — [Bilbao17](https://aaltodoc.aalto.fi/items/470aab15-1702-4ccf-a148-24e6173079fb)
- [PAPER: Esqueda et al. 2016 TSP] **Definition and signals.** `SNR = 10 log10( Σ c_id[n]^2 / Σ (c[n] - c_id[n])^2 )`, with `c_id` the ideal alias-free signal. Sines and triangles over the piano range 27.5–4186 Hz. For a time-varying harmonic signal: BSS-Eval SDR against a 100×-oversampled reference. — [Esqueda dissertation record](https://aaltodoc.aalto.fi/items/a46ae786-3014-4c49-a409-957b4c330bcd)
- [PAPER: Kahles et al. 2019] **ANMR procedure.**
  1. Take a 1-second fragment and apply a Chebyshev window with 120 dB attenuation.
  2. Read magnitudes and phases at the harmonic multiples and additively synthesise the ideal signal.
  3. Subtract it (scaled to match the first harmonic) to isolate the aliasing; energies via Parseval.
  4. NMR = energy of the alias residual vs a simplified masking threshold of the alias-free signal (NMR from Brandenburg, AES 82nd Conv. 1987, paper 2433; Brandenburg & Sporer, AES 11th Int. Conf. 1992).
  5. Listening tests put the audible/inaudible boundary at −10 dB, citing Lehtonen et al. 2012.
  6. A-weighting before NMR gives the ANMR.

  Test signal: piano range 27.5–4186 Hz, hard clip threshold 0.1, fs = 44.1 kHz. — [Kahles19](https://acris.aalto.fi/ws/portalfiles/portal/34665796/ELEC_Kahles2019_Oversampling_JAES.pdf)
- [PAPER: Lehtonen, Pekonen, Välimäki, "Audibility of aliasing distortion in sawtooth signals and its implications for oscillator algorithm design", JASA 132(4):2721–2733, 2012] The perceptual basis of the ANMR −10 dB threshold used by Kahles et al. and Esqueda et al. Not accessed directly. — [DOI](https://doi.org/10.1121/1.4748964)
- [PAPER: Esqueda et al. 2017, Appl. Sci.] ANMR for 1–5 kHz sines, ideal signals by additive synthesis, all signals downsampled to 44.1 kHz before evaluation, −10 dB line as the perceptual threshold. Sweeps of 1 V from 20 Hz to 5 kHz for spectrograms. — [Esqueda dissertation record](https://aaltodoc.aalto.fi/items/a46ae786-3014-4c49-a409-957b4c330bcd)
- [PAPER: Carson et al. 2025, preprint] Four metrics: ESR, MESR, ASR (non-harmonic energy relative to the band-limited harmonic spectrum) and NMR, using the Zheleznov & Bilbao MATLAB implementation. Chebyshev window with 120 dB attenuation plus harmonic resynthesis. f0 from 27.5 to 4186 Hz. — [Carson25](https://arxiv.org/html/2501.18470v1)
- [PAPER: La Pastina et al. 2021] SNR over the 88 piano notes with a sine at gain 10 through a hard clipper; spectrograms with 2048 bins, Blackman–Harris window. — [LaPastina21](https://dafx2020.mdw.ac.at/proceedings/papers/DAFx20in21_paper_27.pdf)
- [ESTABLISHED; used and checked here] **Coherent sampling.**
  - Choose `f0 = p·fs/N` with N a power of two and p prime, so gcd(p, N) = 1.
  - Harmonic k folds to bin `k·p mod N`. Because p is invertible mod N, it can coincide with a harmonic bin `j·p` only if `k ≡ ±j (mod N)`, i.e. only for harmonic orders near N, which are negligible.
  - So, without any window, bins at multiples of p are harmonics and every other in-band bin is alias.
  - For memoryless or short-memory processing, circular (periodic) processing removes start-up transients. For stateful chains, run a warm-up and then capture exactly N samples.
  - Implemented in `verify_adaa.py`.

### Inferences
- [HYPOTHESIS] The ZYGOTE DISTORT protocol should use coherent fixed tones as the primary, exactly reproducible test: fast, no window leakage, no resynthesis error. Chebyshev-windowed resynthesis can serve as a cross-check and keeps the numbers comparable with Kahles/Carson. Sweeps (Parker mask method) cover time-varying behaviour.
- [HYPOTHESIS] Report the unweighted ASR (engineering), the worst alias spur in dBc and the alias energy below f0 (the most exposed region per Bilbao), plus ANMR (perceptual). SNR as defined by Bilbao/Esqueda is simply −ASR when the residual is pure alias.

### Gaps
- No public, verifiable C++ or Python implementation of the simplified-masking NMR/ANMR was obtained (Carson et al. cite a MATLAB implementation by Zheleznov & Bilbao). It must be implemented and validated against the published figures.
- Lehtonen et al. 2012 and the NMR references were not read directly.

---

## 7. Implications for ZYGOTE DISTORT

### Takeaway
Use one shared oversampling section around the whole nonlinear graph (factors 1–32×), with two filter families:
- linear-phase half-band FIR for "Linear phase" mode;
- polyphase allpass IIR (hiir-style) for "Low latency" mode.

Add first-order ADAA (double precision) on every memoryless shaper, and second-order ADAA on hard-clip and rectifier shapers at ≥ 2×. Choose the factor at prepare time from shaper class, drive, host rate and quality mode. Validate everything with a coherent-tone ASR/ANMR protocol whose criteria are stored as regression tests.

### Cited Findings (evidence the recommendations rest on)
- ADAA1 + 2× matches 8× oversampling for a sharp wavefolder ([Esqueda dissertation record](https://aaltodoc.aalto.fi/items/a46ae786-3014-4c49-a409-957b4c330bcd)).
- ADAA at 4× needed instead of trivial 12× for a hard clip at gain 10 ([Parker16](http://dafx16.vutbr.cz/dafxpapers/20-DAFx-16_paper_41-PN.pdf)).
- p = 2 / p = 3 at 2× give +15 / +30 dB over 6× OS for hard clipping ([Bilbao17](https://aaltodoc.aalto.fi/items/470aab15-1702-4ccf-a148-24e6173079fb)).
- 8× suffices for most distortion, with ANMR −10 dB as the audibility threshold ([Kahles19](https://acris.aalto.fi/ws/portalfiles/portal/34665796/ELEC_Kahles2019_Oversampling_JAES.pdf); [Carson25](https://arxiv.org/html/2501.18470v1)).
- Multistage transition relaxation and integer-delay IIR designs ([hiir](https://github.com/LostRobotMusic/hiir)).
- JUCE stage defaults and the 16× limit ([JUCE](https://github.com/juce-framework/JUCE/blob/master/modules/juce_dsp/processors/juce_Oversampling.cpp)).
- Stateful ADAA needs delay compensation ([Holters19](https://www.hsu-hh.de/ant/wp-content/uploads/sites/699/2020/10/DAFx2019_paper_4.pdf); [LaPastina22](https://dafx2020.mdw.ac.at/Proceedings/papers/DAFx20in22_paper_4.pdf); [Werner21](https://dafx2020.mdw.ac.at/proceedings/papers/DAFx20in21_paper_42.pdf)).
- Conditioning, droop and ASR measurements in these notes (scripts listed at the top).

### Inferences (concrete recommendations; all [HYPOTHESIS] until validated by the protocol in 7.6)

**7.1 Which shapers get ADAA, and which order**

| Shaper class (examples) | ADAA order | Notes |
|---|---|---|
| Smooth saturators (tanh, atan, `x/(1+|x|)`, cubic soft clip, asymmetric exponential, sine folder at low gain) | ADAA1 always | tanh ADAA2 (Li2 via Landen or a LUT) only if 7.6 shows a real gain over ADAA1 at the same factor. Measured: tanh g = 5 at 8 kHz, ADAA1 ×4 = −93.9 dB vs ADAA2 ×4 = −120.6 dB. |
| Corner shapers (hard clip, `|x|`, `max(x,0)`, piecewise-linear transfer curves) | ADAA2 (Bilbao) at internal rate ≥ 2× | Closed forms are cheap. Use Parker's triangular kernel instead if the fs/3 zero of `[1,1,1]/3` hurts at 2×. ADAA1 below 2×. Never Bilbao p = 3. |
| Wavefolders (triangle or Lockhart-type) | ADAA1 | Lambert-W or LUT antiderivatives for circuit-derived folders. |
| Jump shapers (bit reduction, sign, staircase) | ADAA1 (continuous piecewise-linear `F1`) in "Clean" mode | "Lo-Fi" mode: no ADAA and no oversampling (aliasing is the intended character). |
| Polynomial / Chebyshev exciter shapers | No ADAA | Pick the factor with `L ≥ (N+1)·B/fs`. If ADAA is wanted anyway, use the exact division-free polynomial divided difference. |
| Arbitrary or measured curves | ADAA1 via ADAA-LUT | 1024–8192 points, odd/even symmetry, asymptotic extension (Gabrielli & Squartini 2025; Parker eq. 23 idea). |
| Stateful circuit models (diode clipper ODE, feedback saturators) | No plain ADAA | Oversampling only. Holters-style integration later, only if CPU forces it. |

**7.2 Numerical policy and fallback thresholds**
- Compute ADAA in `double`. At least the `F` evaluations and differences, even when the audio buffer is `float`.
- First order:
  - `eps1 = 1e-5` (double) on `|u[n] - u[n-1]|`.
  - Fallback `f(x̄)`, or better the Taylor-corrected `f(x̄) + f''(x̄)·Δ^2/24`.
  - If a float32 path is ever needed: `eps1 ≈ 5e-2` with the Taylor-corrected fallback (both branches roughly ≤ 3e-6 in the tests here).
- Second order (double):
  - `eps2 ≈ 1e-3` for both the inner differences (fallback `F1(midpoint)`) and the outer `|u[n] - u[n-2]|` (Bilbao eqs. 18–20). A measured order-2 error of 1.8e-5 at Δ = 1e-5 and |u| = 10 rules out 1e-5.
  - Consider disabling ADAA2 at ≥ 16× (its numerical floor rises with the factor, and trivial or ADAA1 is then sufficient).
- Normalise `F(0) = 0`. Use the overflow-safe `log cosh`. Use symmetry to avoid exponent overflow. Clamp exponential arguments.
- Use region branching for piecewise shapers (both samples linear → average; both saturated → constant) and the division-free form for polynomials.
- Cache `F(u[n-1])` (and `F(u[n-2])` for order 2): one `F` evaluation per sample (Parker; Bilbao).
- Unit tests:
  - `F' == f` and `F2' == F1` by central differences, within 1e-7 over |u| ≤ 50 (as in `verify_adaa.py`);
  - small-signal ADAA equals `(x[n]+x[n-1])/2` within 1e-12;
  - continuity across the threshold;
  - no NaN or Inf for |u| up to 1e4, silence, DC or full-scale square waves.

**7.3 Oversampling architecture and filter specifications per stage**
- One upsampler at the entry of the nonlinear section and one decimator at its exit. All four engines and their serial, parallel or per-band routing run at the internal rate. Do not use per-engine up/down pairs: they cost latency and CPU, and they band-limit between stages in a way an analogue chain does not.
- Factors 1, 2, 4, 8, 16, 32 (cascade of 2× stages). Do not use JUCE's convenience constructor for 32× (limited to 16×). Use a custom stage chain or verify manual stage addition.
- **Mode "Linear phase"** (half-band FIR, Kaiser preferred per Carson, or equiripple):
  - Passband edge `fp = 20 kHz`; stage-s stopband edge `2^s·fs/2 - fp`.
  - Stopband 100 dB (Standard) or 120 dB (HQ). Passband ripple per filter ≤ ±0.01 dB (automatically met at these attenuations).
  - Later stages keep at least 90 dB for corner and jump shapers. JUCE-style relaxation (−10 dB per stage) is acceptable for smooth shapers only.
  - Estimated taps at 48 kHz / 100 dB: 79, 23, 19, 19, 15 for stages 1–5. At 44.1 kHz: 139, 27, 19, 19, 15. At 120 dB: 95/171 for stage 1.
  - Up+down latency at 48 kHz: about 39 spl (2×) to 48 spl (32×). At 44.1 kHz: about 69 to 79 spl. Pad to an integer with a fractional delay (JUCE uses Thiran) or choose lengths that make the total integer.
  - Option "Extended passband": `fp = 0.45·fs` at host rates ≥ 88.2 kHz.
- **Mode "Low latency"** (polyphase allpass half-band IIR, hiir designs or their equivalents, integer total delay):
  - 2×: 10 coefficients, 125.6 dB, 4 spl.
  - 4×: 10 + 4 coefficients, about 121 dB, 5 spl.
  - 8×: 10 + 4 + 3 coefficients (129–145 dB) or 10 + 5 + 3 (133 dB), 6 spl.
  - 16× and 32×: append stages with TBW ≥ 0.44 and ≥ 0.47 (2–3 coefficients each), designed with a polyphase allpass designer to ≥ 120 dB; or use short polyphase FIRs for those stages, as hiir suggests.
  - The published designs are for 44.1 kHz; at 48 kHz the bandwidth scales up proportionally (20213 Hz → about 22.0 kHz).
- **CPU estimates** to confirm by profiling. Filters only, per channel per direction per base-rate sample:
  - linear-phase FIR at 48 kHz / 100 dB: about 21 (2×), 35 (4×), 59 (8×), 107 (16×), 187 (32×) multiplies;
  - hiir 8× (10 + 4 + 3): about 10 + 2·4 + 4·3 = 30, assuming one multiply per coefficient per stage-rate sample;
  - shaper evaluations scale with L and dominate at high L.
- **Small-signal droop.** At internal rates ≥ 176.4 kHz, ADAA1 droop ≤ 0.56 dB at 20 kHz (ignore, or compensate with a fixed shelf). At 2× internal (88.2/96 kHz), compensate ADAA1 (−2.0 to −2.4 dB at 20 kHz) with a first-order high shelf, and do not use Bilbao ADAA2 without compensation (−5.9 to −7.3 dB at 20 kHz).

**7.4 Automatic oversampling policy (prepare-time, not per block)**
1. Each active engine declares a class (Smooth / Corner / Jump / Polynomial-N / Stateful) and its effective peak drive into the shaper, from the drive parameter.
2. Target internal rate R*:

   | Class | Standard | HQ |
   |---|---|---|
   | Smooth | 96 kHz | 192 kHz |
   | Corner | 192 kHz | 384 kHz |
   | Jump, Clean mode | 192 kHz | 384 kHz |
   | Jump, Lo-Fi mode | 1× | 1× |
   | Polynomial-N | `(N+1)·20 kHz` | — |
   | Stateful | 192 kHz | 384 kHz |

   "Eco" mode: halve R*, minimum 1×.
3. If the drive into a Corner, Jump or Stateful shaper exceeds about +20 dB (gain 10, the published stress level), go one step up (×2).
4. `L = clamp(nextPow2(ceil(max_engines(R*) / fs_host)), 1, 32)`. One L for the whole nonlinear section.
5. Offline render (host non-realtime flag): one step above the realtime choice.
6. Latency is fixed for a given (mode, L, fs) and reported to the host. Re-evaluate only when the user changes the quality mode or engine class, or at `prepareToPlay`. Optionally pin the latency to the mode's maximum and pad, so that drive or class changes never change latency during playback.
7. Expose the chosen factor in the UI ("Auto: 8×"), with a manual override.

**7.5 Alignment rules (dry/wet, parallel, multiband)**
- Mix dry and parallel branches inside the oversampled domain, before the shared decimator. Interpolator and decimator phase then cancel out of the mix for both filter families.
- Pass the dry signal through the same small-signal ADAA FIR as the wet branch (`(1+z^-1)/2` for ADAA1, the matching 3-tap FIR for order 2). This removes comb filtering in the linear region.
- In multiband mode, every band uses the same ADAA order and filtering. A band whose shaper is bypassed still passes through the equivalent ADAA FIR, so band sums stay phase-coherent.
- Place a DC blocker after the decimator, mandatory with bias or asymmetric shapers.

**7.6 Measurement protocol and pass/fail criteria** (targets proposed here; calibrate with listening tests)
- **Signals.**
  - Coherent sines, N = 65536, prime cycle counts, at host rates 44.1, 48, 88.2, 96 and 192 kHz.
  - f0 at 1/3-octave steps from 27.5 to 4186 Hz (piano range, comparable with Kahles, Esqueda, La Pastina and Carson), plus stress tones at 6.3, 8 and 10 kHz (Bilbao used 1–10 kHz).
  - Shaper-input peak drive of 0.5, 1, 4, 10 and 30 (relative to knee = 1; 10 matches the published gain-10 tests).
  - Linear sweeps 20 Hz–20 kHz for spectrogram-mask SNR (Parker), and a multitone and music excerpt for SDR against a 64× high-quality reference (Esqueda-style).
- **Metrics.**
  - ASR over 20 Hz–20 kHz (unweighted);
  - worst alias spur in dBc;
  - alias energy below f0;
  - ANMR (implement the simplified masking model; validate against Kahles Fig. 11 trends);
  - small-signal response (drive −40 dB);
  - measured latency vs reported;
  - CPU in ns/sample per engine and factor.
- **Pass criteria, Standard mode** (drive ≤ 10, f0 ≤ 4186 Hz):
  - ANMR ≤ −10 dB at every test point;
  - ASR ≤ −60 dB for Smooth classes and ≤ −50 dB for Corner, Jump-Clean and Folder classes;
  - no alias spur below f0 above −80 dBc.
- **Pass criteria, HQ mode:**
  - ANMR ≤ −20 dB;
  - ASR ≤ −90 dB for Smooth and ≤ −75 dB for Corner and Folder classes;
  - alias spurs below f0 ≤ −100 dBc.
  - Feasibility check against the tables above: hard clip g = 10 with ADAA2 ×4 reaches −84.5 dB at 4 kHz.
- **Linear behaviour:**
  - small-signal response within ±0.1 dB from 20 Hz to 16 kHz and ≥ −0.5 dB at 20 kHz (after droop compensation);
  - reported latency equals the measured latency within ±0.5 sample (linear-phase mode);
  - dry/wet null at zero drive ≥ 60 dB when mixed in the oversampled domain.
- **Robustness:** no NaN/Inf/denormal slow-downs (denormals flushed); identical output across block sizes and repeated runs (bit-exact in double, or ≤ 1e-9).
- **Reproducibility:** measurement code and thresholds live in the repo, run in CI on every DSP change, and also on every preset (each preset rendered through the protocol at its stored settings).

### Gaps
- All numeric thresholds in 7.6 are proposals derived from the cited perceptual threshold (ANMR −10 dB) and the idealised measurements here. They need listening tests and real-filter measurements.
- CPU figures are operation-count estimates, not timings.
- The hiir 16×/32× stage coefficients still have to be designed and verified.
- A validated ANMR implementation is not yet available.
- VST3/JUCE behaviour when latency changes at runtime was not researched here (unverified); the prepare-time policy avoids depending on it.
