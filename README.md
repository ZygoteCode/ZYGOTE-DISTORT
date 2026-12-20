# ZYGOTE DISTORT

**Unified Harmonic Processing System — powered by ZHIA, the ZYGOTE Harmonic Intelligence Architecture.**

ZYGOTE DISTORT is an original audio plugin (VST3, C++20 / JUCE) that brings four families of nonlinear
processing — **Distortion**, **Driver**, **Exciter** and **Saturator** — into one harmonic-processing
architecture. The four engines can run alone, together, in series, in parallel, per frequency band and per
stereo domain, while sharing one analysis, harmonic-budget and verification system.

> **Status: early development — no release yet.** The DSP foundation (transfer curves, antialiasing,
> oversampling) is implemented and tested; the four engines, routing, GUI and presets are being built
> milestone by milestone. See [docs/DEVELOPMENT_ROADMAP.md](docs/DEVELOPMENT_ROADMAP.md) (Italian).

## What is implemented so far

- **Harmonic Generation Engine core**: 16 memoryless transfer curves (tanh, rational, arctan, cubic,
  adjustable-knee clip, hard clip, exponential, diode-like and tube-/transistor-inspired asymmetric curves,
  sine and triangle wavefolders, sine shaper, full/half-wave rectifiers, Chebyshev harmonic targeting), each
  with a closed-form antiderivative.
- **Exact even/odd decomposition** of every curve around its operating point: even and odd distortion
  residuals have independent gains (with the even gain at zero, even harmonics measure below −200 dB even
  for asymmetric curves).
- **Antiderivative antialiasing (ADAA)** in a two-interval form with an exact one-sample latency and a
  flat-magnitude linear path. Measured on a hard clipper (drive ×8, ~5 kHz tone at 48 kHz): inharmonic
  (aliased) energy −14.9 dB → −37.7 dB at 1x, −32.0 dB → −42.3 dB at 2x.
- **Multistage polyphase half-band oversampling** from 1x to 32x, two qualities (High: 100 dB stopband;
  Low Latency: 70 dB), linear phase, integer latency in base-rate samples. Measured: 122 dB image/alias
  rejection at 2x, null-test residual below −89 dB up to 20 kHz for every factor.

## Planned architecture (ZHIA)

| Component | Role |
|---|---|
| Harmonic Analysis Engine (HAE) | real-time descriptors of the input that do not assume a periodic signal |
| Harmonic Generation Engine (HGE) | the transfer curves, even/odd control, ADAA |
| Harmonic Budget Controller (HBC) | measured, weighted limit on the energy the nonlinearities add |
| Dynamic Harmonic Evolution Engine (DHEE) | attack/sustain/level-dependent behaviour from measurable features |
| Spectral Conflict Management (SCM) | monitoring and optional control of harmonic build-up per band |
| Transient Integrity Engine (TIE) | different nonlinear treatment of transients and sustain |
| Harmonic Reconstruction Engine (HRE) | dry/wet, parallel, fundamental preservation, M/S reconstruction |
| Harmonic Verification Engine (HVE) | THD, harmonics, IMD, alias energy, loudness, correlation measurements |

## Building (Windows, Visual Studio 2026)

```powershell
.\scripts\fetch_dependencies.ps1   # JUCE 9.0.7 and Catch2 3.16.1 into External/
.\scripts\build.ps1                # Release build + tests (plugin, tools, tests)
.\scripts\build.ps1 -DspOnly       # DSP library + DSP tests only
```

## Licence

GNU Affero General Public License v3.0 — see [LICENSE](LICENSE). JUCE is used under its AGPLv3 option.
Third-party components: [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md). Product names mentioned in the
documentation belong to their owners; ZYGOTE DISTORT is not affiliated with or an emulation of any of them.
