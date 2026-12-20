# Changelog

All notable changes to ZYGOTE DISTORT are documented in this file. The project follows
[Semantic Versioning](https://semver.org/).

## [0.1.0] - 2026-12-20

First release: four harmonic engines on one graph, ZHIA, the editor, 260 factory presets, measurements
and automated tests. Windows x64, VST3 and Standalone.

### Added

**DSP foundation**
- 17 memoryless transfer curves with closed-form antiderivatives (tanh, rational, arctan, cubic,
  adjustable-knee clip, hard clip, exponential, diode-like and tube-/transistor-inspired asymmetric
  curves, sine and triangle folders, sine shaper, full/half-wave rectifiers, Chebyshev, quantizer).
- HarmonicShaper: exact decomposition of every curve into linear, even and odd parts around its
  operating point (independent even/odd gains, bias applied before the gain, drive compensation).
- Antiderivative antialiasing in a two-interval form with an exact one-sample latency and a
  flat-magnitude linear path; dynamic bias handled exactly.
- Polyphase half-band oversampling from 1x to 32x, High (100 dB) and Low Latency (70 dB) filters,
  linear phase, integer latency; Auto choice per module and sample rate.

**Engines**
- Distortion: 24 algorithms (soft/hard/symmetric/asymmetric clipping, tube-, diode- and
  transistor-inspired curves, foldback, wavefold, rectifiers, polynomial, Chebyshev H2-H6 targeting,
  sine shaper, quantization, bit reduction, sample-rate reduction, ring modulation, signal-driven
  frequency modulation, stable feedback, multi-stage, dynamic, spectral) with threshold, bias,
  symmetry, shape, knee, density, exact even/odd balance, tone pre/de-emphasis, dynamics, transient
  preservation and an output ceiling.
- Driver: 9 voicings, 1-4 cascaded stages with interstage coupling and bandwidth, bias, headroom,
  supply-sag-inspired behaviour, compression, load, tone, presence, low/high response.
- Exciter: 8 modes generated in band and added to the untouched signal (fundamental preserved by a
  least-squares projection), adaptive excitation on sibilant, dense or loud passages.
- Saturator: 13 families with exact even/odd balance, frequency-dependent and multi-stage variants,
  optional deterministic noise floor.
- Common module frame: input, drive, output, mix, per-module oversampling, channel target (both,
  left/mid, right/side), solo, bypass, integer latency, linear "twin" model.

**ZHIA (ZYGOTE Harmonic Intelligence Architecture)**
- Linear reference of every module and of the whole graph: generated components d = y - r.
- Serial (any order), parallel and two-lane routing; 1-8 bands with Linkwitz-Riley 24/48 dB/oct
  all-pass-compensated crossovers and per-band controls; pre-EQ, post-EQ, harmonic EQ, low preserve.
- Stereo, dual mono, mid/side, mid only, side only; harmonic spread; channel drive offset.
- Harmonic budget (weighted: flat, presence, harshness, low end, air) acting on the drive and, for the
  remaining excess, on the generated components; spectral conflict guard in four regions; transient
  integrity modes; dynamic harmonic evolution; five intelligence modes (Manual never acts).
- BS.1770 loudness metering and auto gain; Delta and Harmonics monitors; latency-aligned dry/wet and
  bypass; soft output ceiling that is never exceeded; click-free structural changes.

**Plugin and editor**
- VST3 and Standalone, mono and stereo, 44.1-192 kHz, about 250 automatable parameters with stable IDs.
- Editor in the ZYGOTE COMP visual style: spectrum of input/output/generated components, background
  measurement of the current settings (H2-H10, THD, inharmonic, IMD, alias), interactive routing graph,
  plain-language ZHIA status, readouts, tabbed pages generated from the parameter table, A/B slots,
  undo/redo, resizable window.
- 260 factory presets in 10 categories with metadata, loudness-calibrated on reference material;
  user presets and favourites.

**Tools, tests, documents**
- zdist_render (offline renderer with integrated loudness, peaks and generated-energy report),
  zdist_perf (CPU, thread time), zdist_ui_snapshot (editor to PNG), measurement harness
  (scripts/measure.py) and preset authoring/calibration script.
- 53 automated tests: DSP units, plugin integration (parameters, state, routing, bypass, block-size
  invariance, presets) and hosting of the built VST3 bundle.
- Documentation: architecture, DSP mathematics, measurement protocol and results, user manual,
  research report with 235 sources (Italian), English README.

### Fixed (during development, before this release)
- Block-size dependence of control-rate work (auto gain, exciter, module control values).
- Linear twin mismatch for cores with filters at the oversampled rate.
- Duplicate host-visible parameter names.
- Harmonic budget unable to reach its target with cascaded or curvature-at-origin stages.
- Module activity meter compared the output with an unaligned input.
- Soft ceiling overshoot of up to about 1.6 dB on sharp edges.
- Exciter modes shared one band set by absolute parameters; each mode now has its own band, focus
  and character, with mode-relative Focus Shift and Band Width controls.
- Several algorithms were identical with default settings (Dynamic/Spectral vs soft clip, Rectifier
  vs half-wave, Multi-Stage saturation vs soft, Quantization vs Bit Reduction); each now behaves
  differently, guarded by a test that compares every pair of algorithms.
- Generated-energy ratio was hidden (-120 dB) when the linear reference vanishes; now capped at +60 dB.

### Known limitations
- Windows x64 only; no AU/AAX/CLAP builds.
- Not yet implemented: graphic EQ (10/15/31 bands), dynamic EQ, interactive harmonic map, A/B/C
  comparison, routing feedback, minimum-phase oversampling filters.
- Not yet done: listening tests, pluginval and DAW test reports, presets tuned on real recordings.
