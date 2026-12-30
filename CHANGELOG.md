# Changelog

All notable changes to ZYGOTE DISTORT are documented in this file. The project follows
[Semantic Versioning](https://semver.org/).

## [0.4.0] - 2026-12-30

Fourth release: chords that stay clean under distortion, presets that fit any signal, and an
assistant that listens to your sound and proposes settings for it. No neural networks: all three are
documented signal processing. 307 factory presets. Windows x64, VST3 and Standalone. With the new
features off, every earlier factory preset renders bit-identically, with the same latency.

### Added

- **Clean Chords** (knob on the main row). Distorting a chord as a whole creates notes that are not
  in it: the mud. Clean Chords recognises the notes and distorts the clashing ones apart (up to
  three groups). Octaves, fifths and fourths stay together, so power chords keep their growl.
  - Resonators with one common prediction error, one per partial, up to 100. The groups always add
    up to the input exactly, and the clean part of the signal never goes through the separation.
  - Same loudness and same amount of distortion with and without it. Single notes are not changed.
  - **Live** adds no latency. **Studio** looks 85 ms ahead (reported to the host) and is ready at the
    attack. **Split Fifths** separates fifths and fourths too.
  - Attacks, noise and anything it does not recognise use the normal distortion.
  - The ZHIA status shows the notes and their groups, for example `C3 G3 | E4  92 %`.
- **ADAPT** (switch on the main row): every preset distorts your signal as much as it distorted the
  sound it was made on. It measures the preset on your signal with the plug-in's own engine, in the
  background, once per preset, and then never moves by itself. The clean part of the sound and its
  loudness do not change. User presets saved while playing remember their amount too.
- **LISTEN** (button on the main row, Ctrl+L): choose a goal (Warmth, Grit, Density, Presence, Destroy,
  or a recording as Reference), play for eight seconds and compare four settings made for your sound
  with your own, all at the same loudness.
  - 36 starting points from the four engines, each set to the goal's amount on your signal and
    measured with the real engine: audible distortion, brightness, warmth, roughness, density.
  - It learns your taste from your answers to "which one is better". The answers stay on your
    computer (`Documents\ZYGOTE DISTORT\taste.json`, numbers only) and can be deleted.
  - Nothing changes before KEEP, and KEEP is one undo step. MORE LIKE THIS searches around a proposal,
    LOOP MY TAKE repeats your recording while you compare.
- 12 factory presets for chords: guitars, keys, synths and stacked vocals (307 in total).
- `zdist_assist`: ADAPT and LISTEN on audio files, from the command line.

### Changed

- The preset name is readable at every window size. Undo, redo, the guide and the interface scale moved
  to the toolbar; OS Filter and ADAA moved to the OUTPUT / QUALITY page.
- Hosts no longer list 2080 "MIDI CC" parameters that did nothing: only the plug-in's own 418 are left.

## [0.3.0] - 2026-12-22

Third release: physical circuit models, a perceptual ZHIA that knows what it is processing, a
modulation matrix with tempo sync, a step sequencer and MIDI, A/B/C morphing, bands on several
cores, a Zero Latency mode, second-order antialiasing, true per-module and per-band analysis and
the missing meters. 295 factory presets. Windows x64, VST3 and Standalone. Every 0.2.0 factory
preset renders bit-identically (worst null against 0.2.0: -338 dB) with the same latency.

### Added

- **Circuit models**, solved per sample by bracketed Newton iterations. They start from the
  previous solution and restart from a closed-form Wright-omega estimate after a jump of the input.
  Roots are exact to 1e-15 V. Auto oversampling: 16x for the op-amp clipper and the fuzz, 4x for the
  diode clipper and the power amp. Models:
  - Distortion **Diode Clipper (WDF)**: a diode pair against the input resistor, as a wave
    digital filter.
  - Distortion **Op-Amp Clipper (WDF)**: an op-amp gain stage with diodes in the feedback loop.
  - Distortion **Transistor Fuzz**: two common-emitter stages solved together (the second loads
    the first).
  - Driver **Power Amp (Sag)**: a push-pull stage with negative feedback (new Feedback control) and
    a supply that sags with the average current draw, screen sag included.
  - Saturator **Transformer (Hysteresis)**: a Jiles-Atherton core driven by the flux, so low
    frequencies saturate first, with the loop's memory.
- **ZHIA perception**:
  - **Masking model** (Bark bands, spreading function, tonality, threshold in quiet, forward
    masking). With **Masking** on, the harmonic budget counts only what rises above the masked
    threshold, i.e. what is heard.
  - **Source recognition**: Vocal, Drums, Bass, Instrument or Mix, from 21 features. Held-out
    accuracy: 90.8 % on MUSDB18 previews, 89.9 % on dry vocals. The **Auto (Source)** budget
    profile follows the recognised source.
- **Modulation**:
  - an 8-slot matrix (source, destination among 211 parameters, amount);
  - a second LFO; both LFOs sync to the host tempo (16 divisions, dotted and triplet);
  - a 16-step sequencer with glide;
  - MIDI gate, velocity and note sources, and retrigger. The plugin now accepts MIDI input.
- **Morph A-B-C**: the comparison slots become morph snapshots, blended continuously and
  automatable.
- **Multithreading**: bands are processed on up to three worker threads, with output identical to
  one thread. A worker without work spins for about 20 us, then sleeps until new jobs arrive, so the
  engine's serial parts do not keep its core busy. If the workers keep losing their cores, they rest
  for a while. With 8 bands x 4 modules at 48 kHz the processing thread needs about 45 % of a core
  instead of 121 % (143 % over all threads; measured with other heavy processes running).
- **Zero Latency** mode:
  - nothing is delayed for compensation: the curves work on the current sample, Auto oversampling
    is off (ADAA keeps the aliasing down), explicit factors use minimum-phase filters, and the
    output ceiling and the cabinet have no delay (the cabinet's first 32 taps run in direct form);
  - 0 samples reported, and the output is the standard output exactly without its compensated
    delay;
  - effects that need time by nature keep it and report it: FFT Spectral, tape wow and flutter,
    linear-phase crossovers.
- **Linear Phase (Low Latency)** crossover: about 6 ms instead of 21 ms.
- **Max Quality Offline**: while the host bounces, Auto oversampling rises by two stages (4x) and
  High filters become Ultra.
- **Second-order ADAA** for 16 curves (polylogarithm and closed-form second antiderivatives), as
  an option (ADAA Order). Example: Hard Clip aliasing at Auto oversampling drops from -75 to
  -101 dB.
- **Analysis and meters**:
  - true spectrum per module and per band on a read-only tap: monitoring no longer changes what
    you hear;
  - true-peak meter (BS.1770, 4x below 60 kHz) and integrated loudness (LUFS-I, gated, resettable);
  - oscilloscope and transfer-curve views.
- **Editor**:
  - MATRIX page (sources, destinations, amounts, the drawable step sequencer);
  - Simple / Advanced mode;
  - built-in guide (F1).
- **Tools**:
  - `zdist_host_render` renders audio through any VST3 plugin;
  - `scripts/blind_test_kit.py` builds blind listening tests. Each contender is calibrated to the
    same non-linear level, aligned and loudness-matched, and the kit includes a MUSHRA-style
    player, the statistics of the ratings and a true-delay table;
  - `scripts/measure.py` measures aliasing for every algorithm;
  - `scripts/regression.py` checks the factory presets against a baseline.
- 17 presets for the new features (295 in total).

### Changed

- Explicit oversampling never runs above 1.536 MHz (32x at 48 kHz). At 44.1 / 48 kHz nothing
  changes. At 96 kHz, 32x runs at 16x; at 176.4 / 192 kHz, 16x and 32x run at 8x: the same
  processing rate for a quarter of the CPU.
- Source recognition and the analysis run decimated at high sample rates (lighter at 96-192 kHz).
- Frequencies below 10 Hz are shown with two decimals.

### Fixed

- The curve identities shared by all plugin instances are now taken atomically (several
  instances on different host threads could receive the same number).

### Upgrade notes

- The type and mode lists grew (Distortion, Driver, Saturator, crossover slope, budget profile).
  Sessions and presets recall exactly; host **automation** of those list parameters, written
  with 0.2.0, stores positions normalised to the old list length, so check it after the update.

## [0.2.0] - 2026-12-21

Second release: a new engine core (shared, per-band and per-algorithm oversampling, graph
crossfades), new routing, EQs, crossovers, algorithms, modulation, cabinets and a much richer editor.
278 factory presets. Windows x64, VST3 and Standalone.

### Added

- **Engine**: modules run inside oversampling groups, so consecutive modules share one up/down
  sampling; low bands oversample less (their 10th harmonic stays below Nyquist); Auto oversampling
  chooses per algorithm; silent groups and muted bands cost nothing (bit-exact bypass).
- **Structural changes crossfade** between the old and the new graph (20 ms after a pre-roll) instead
  of fading out and in.
- **Routing**: Send/Return (pre or post), band feedback (amount, delay, tone), per-band stereo mode
  (global, L/R, M/S); per-module Harmonics and Low Preserve; a Module Harmonics monitor.
- **Oversampling**: SIMD block kernels (SSE2, AVX2 + FMA chosen at run time), about 4-6x faster;
  Minimum Phase quality (polyphase IIR, about 3 samples at 2x) and Ultra quality (first stage with its
  stopband from fs/2, 120 dB).
- **Crossovers**: Butterworth 6 dB/oct (exact sum), Butterworth 18 dB/oct and Linear Phase (FIR by
  partitioned FFT convolution, the sum is a pure delay of about 21 ms).
- **Graphic EQ** (31 ISO bands, 10/15/31 layouts, pre or post, Accurate interaction correction) and
  **Dynamic EQ** (four stereo-linked bands at the output).
- **Algorithms**: Distortion "FFT Spectral" (true STFT spectral clipping, crush, smear, shift, phase
  scramble), Chebyshev "Level Lock", Saturator "Tape Hysteresis" (Jiles-Atherton, AC bias, wow and
  flutter), Driver "Triode (WDF)" (12AX7 common-cathode stage as a wave digital filter).
- **Cabinet**: five synthetic speaker responses and user impulse responses (WAV/AIFF/FLAC), with mix.
- **Modulation**: LFO and envelope follower on drive, mix and bias; optional external side-chain for
  the dynamic drive and the envelope.
- **Editor**: spectrum freeze, peak hold, zoom and band view; draggable crossover lines and post-EQ
  handles; routing drag and drop; interactive harmonic map; ZHIA history; Assisted one-click
  suggestions; preset browser with search and filters; A/B/C comparison; interface scale 75-200 %;
  keyboard control and screen-reader titles.
- 18 presets for the new features (278 in total).

### Changed

- Routing, A/B/C and preset changes are undoable; switching slots keeps the undo history.
- The generated-components readout is smoothed and uses the budget's measurement; the exciter's
  adaptive gain and the budget are shown separately; the harmonic panel shows the settings with and
  without ZHIA.
- Piano Air and Acoustic Sparkle were re-tuned on real recordings (about +2 dB above 9 kHz).
- All factory presets re-calibrated with the new engine (within 0.23 LU).

### Fixed

- Routing changes now mark the preset as modified.
- Side-only generated components are visible in the spectrum (mean power of both channels).
- The budget weighting filters were shared between channels.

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
