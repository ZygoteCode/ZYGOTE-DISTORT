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
