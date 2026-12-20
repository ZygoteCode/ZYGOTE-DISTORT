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
