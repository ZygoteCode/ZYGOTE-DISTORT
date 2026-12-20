# Changelog

All notable changes to ZYGOTE DISTORT are documented in this file. The project follows
[Semantic Versioning](https://semver.org/).

## [Unreleased]

### Added
- DSP foundation: 16 memoryless transfer curves with closed-form antiderivatives, harmonic shaper with
  exact even/odd decomposition, operating-point bias and drive compensation.
- Antiderivative antialiasing with integer (one-sample) latency and a flat-magnitude linear path.
- Multistage polyphase half-band oversampling, 1x to 32x, High and Low Latency qualities, integer latency.
- Unit tests for curves, antiderivatives, harmonic content, aliasing, oversampling passband/stopband,
  latency and block-size invariance.
- Four engines on a common module frame with integer latency: Distortion (24 algorithms), Driver
  (9 modes, 1-4 stages), Exciter (8 modes), Saturator (13 types).
- Linear reference ("twin") of every module and of the whole graph, isolating the generated components.
- ZHIA engine: serial/parallel/two-lane routing, 1-8 band all-pass-compensated crossover (LR4/LR8),
  pre/post EQ, harmonic EQ, mid/side, harmonic budget controller, spectral conflict management,
  transient integrity modes, dynamic harmonic evolution, BS.1770 auto gain, delta and harmonics monitors,
  output ceiling, click-free structural changes.
- Parameter table: one source for about 250 automatable parameters (stable IDs, natural units,
  choices by name) shared by the plugin, presets, offline renderer and editor.
- JUCE plugin (VST3 + Standalone): processor with lock-free meters and analysis taps, routing stored in
  the state, A/B slots, undo/redo, latency reporting, mono and stereo.
- Editor in the ZYGOTE COMP visual style: spectrum of input/output/generated components, background
  harmonic measurement of the current settings (H2-H10, THD, inharmonic, IMD, alias), interactive
  routing graph, plain-language ZHIA status, readout strip, tabbed pages generated from the parameter table.
- Preset system: versioned JSON with metadata and routing, factory presets embedded in the binary,
  user presets with favourites.
- Tools: offline renderer with integrated BS.1770 loudness and peak report, CPU profiler (thread time),
  off-screen UI snapshot.
- Integration tests (processor, state, routing, bypass, block-size invariance, presets) and a test that
  hosts the built VST3 bundle.

### Fixed
- Host-visible parameter names were not unique (for example three parameters named "Bias"); module
  parameters now carry the module name.
- The harmonic budget could not reach its target when the drive reduction alone was not enough
  (curves with curvature at the origin, cascaded driver stages); it now also trims the generated
  components by the remaining excess.
- The module activity meter compared the output with an unaligned input over 32 samples; it now uses
  the latency-aligned input, averaged over 300 ms.
