# ZYGOTE DISTORT

**A unified harmonic processor — Distortion, Driver, Exciter and Saturator in one plugin, coordinated by
ZHIA, the ZYGOTE Harmonic Intelligence Architecture. VST3, C++20, JUCE.**

![ZYGOTE DISTORT user interface](docs/images/zygote_distort_ui_v0.2.png)

> **Status: v0.2.0.** Four engines (57 algorithms), routing with send/return and feedback, multiband
> with linear-phase crossovers, graphic and dynamic EQ, cabinets, modulation, ZHIA, the editor and 278
> factory presets are implemented and verified by automated tests (DSP, plugin integration, hosting of
> the built VST3 bundle) and by the measurements in [docs/MEASUREMENTS.md](docs/MEASUREMENTS.md). It has
> **not yet** been validated with listening tests or in every DAW. Feedback is welcome.

---

## Why ZYGOTE DISTORT

Distortion, overdrive, excitation and saturation are usually separate plugins that know nothing about
each other: stacking them piles up harmonics, intermodulation and harshness that nobody measures, and a
louder result easily passes for a better one. ZYGOTE DISTORT puts the four families on one signal graph
and gives them a shared system that **separates what the nonlinearities generate from the clean signal**,
measures it, and (only if you ask) keeps it within limits:

- every module runs a **linear "twin"** — its small-signal model with the same filters, gains and
  delays — so `generated = output − twin` contains only harmonics, intermodulation and compression;
- the generated components can be **heard alone, scaled (0–200 %), filtered, kept out of the low end**,
  budgeted and guarded per frequency region, without touching the clean path;
- every path has an **integer, exact latency**, so dry/wet, parallel routes, bands and bypass stay
  sample-aligned, and the host is told the true latency;
- loudness is **matched for comparisons** (BS.1770 auto gain, loudness-calibrated presets, a bypass
  that keeps the latency).

No neural networks, no cloud, no machine-learning dependency: every adaptive decision is a documented
rule on measured quantities, and **Manual mode never changes anything by itself**.

## Highlights

- **Four engines, 57 algorithms**: Distortion (25 algorithms, including Chebyshev harmonic targeting
  with an optional level lock, foldback/wavefold, rectifiers, bit and sample-rate reduction, ring and
  frequency modulation, stable feedback, multi-stage, dynamic, and true FFT spectral distortion), Driver
  (10 voicings, 1–4 cascaded stages with sag, compression and load, including a 12AX7 triode stage as a
  wave digital filter), Exciter (8 modes), Saturator (14 families with exact even/odd balance, including
  Jiles-Atherton tape hysteresis with wow and flutter).
- **Routing**: serial in any order, parallel, two lanes (split), or send/return (pre or post); band
  feedback; per-module Harmonics and Low Preserve; every module can process both channels, only
  left/mid or only right/side, and each band can switch to L/R or M/S.
- **Multiband**: 1–8 bands; Linkwitz-Riley 24/48, Butterworth 6/18 dB/oct or linear-phase crossovers
  (flat sum within 6e-7 dB; linear phase sums to a pure delay); per-band solo/mute/bypass, drive, mix,
  output and module selection.
- **EQ**: pre and post parametric EQs, harmonic EQ, a 31/15/10-band graphic EQ with interaction
  correction, and a four-band dynamic EQ.
- **Cabinets and modulation**: five synthetic speaker responses or your own impulse response; LFO and
  envelope follower on drive, mix and bias; external side-chain for the dynamic drive.
- **ZHIA**: harmonic budget (weighted, acts on drive first, then trims the generated components),
  spectral conflict guard in four regions, transient integrity (Preserve … Destroy), dynamic harmonic
  evolution (attack, sustain, low-level, peak guard), harmonic EQ and low preserve, five intelligence
  modes (Manual, Assisted, Adaptive, Conservative, Creative).
- **Antialiasing**: oversampling 1x–32x shared by consecutive modules, reduced on low bands, Auto per
  algorithm; High (100 dB), Low Latency (70 dB), Minimum Phase (IIR, about 3 samples) and Ultra
  (stopband from fs/2) filters with SSE2/AVX2 kernels; antiderivative antialiasing on every curve.
- **Monitoring**: Normal, Delta, Harmonics and Module Harmonics (one module's generated components);
  BS.1770 auto gain; A/B/C slots; undo/redo of every change, routing included; structural changes
  crossfade; soft output ceiling that is never exceeded.
- **Editor in the ZYGOTE COMP style**: spectrum of input, output and generated components; a background
  measurement of the current settings (H2–H10, THD, inharmonic energy, IMD, alias); interactive routing
  graph with drag and drop; interactive harmonic map; draggable crossover and EQ handles on the
  spectrum (freeze, peak hold, zoom); ZHIA status and history; Assisted one-click suggestions; preset
  browser with search; interface scale 75–200 %; keyboard and screen-reader support; every parameter
  on tabbed pages, with the controls the current algorithm does not use dimmed.
- **278 factory presets** in 10 categories (Vocals, Drums, Bass, Guitars, Synths, Piano & Keys, Mix Bus,
  Mastering, Creative, Multi-Module), each with description, intended source and result, intensity,
  modules and limitations, **loudness-calibrated** (within 0.5 LU on reference material) so they can be
  compared fairly. User presets and favourites.
- **Real-time safe**: no allocations, locks or file access on the audio thread (enforced by a test);
  bit-identical output for any host block size; NaN/Inf-safe.

## How it works

```
in ─► input gain ─► L/R or M/S ─► analysis (transients, spectrum, loudness) ─► pre-EQ
   ─► 1-8 bands (LR4/LR8, all-pass compensated)
        └─ per band: module graph (serial / parallel / two lanes) ─► y      + linear twin ─► r
   ─► sum ─► post-EQ ─► generated d = y − r ─► conflict guard ─► harmonic EQ ─► low preserve
   ─► budget trim ─► out = r + Harmonics·d ─► decode ─► dry/wet (latency-aligned) ─► monitor
   ─► auto gain ─► output ─► soft ceiling ─► bypass (latency kept)
```

Each module: input gain → linear pre-filters → oversampling → nonlinear core (with ADAA) → padding to an
integer latency → decimation → linear post-filters → mix with the aligned input. The **HarmonicShaper**
decomposes every curve exactly into linear, even and odd parts around its operating point, which gives
independent even/odd control and a drive compensation that keeps the small-signal level constant.

Details: [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md), [docs/DSP_MATHEMATICS.md](docs/DSP_MATHEMATICS.md)
(Italian), research report with 235 sources: [docs/RESEARCH.md](docs/RESEARCH.md).

## Measured

All figures come from programs in this repository (tests, `scripts/measure.py`, `zdist_perf`); see
[docs/MEASUREMENTS.md](docs/MEASUREMENTS.md) for the complete tables and
[docs/MEASUREMENT_PROTOCOL.md](docs/MEASUREMENT_PROTOCOL.md) for the method.

| What | Result |
|---|---|
| Oversampling image/alias rejection (2x) | −122.5 dB (Ultra: also above fs/2, −115 dB) |
| Oversampling cost, 2x up + down (AVX2) | 13 ns per sample (v0.1: 52 ns) |
| Oversampling null up to 20 kHz (2x–32x) | −89 to −104 dB |
| Hard clip, drive +18 dB, 5 kHz tone, aliasing below 20 kHz | 1x: −20.8 dB, with ADAA −38.4 dB; 2x + ADAA −56.1 dB; 32x + ADAA −119.4 dB |
| Linear twin null (small-signal-linear curves) | below −60 dB (Driver below −50 dB) |
| Multiband reconstruction, 1–8 bands, every crossover family | flat within 5.9e-7 dB; linear phase: pure delay |
| Harmonic budget −30 dB (hard clip, drive +30 dB / two-stage driver) | −31.0 dB / −30.1 dB generated |
| Auto gain (BS.1770, 30 s) | within 0.001 LU |
| Output for host blocks of 1 / 32 / 333 / 512 / random samples | bit-identical |
| Factory presets, loudness after calibration | within 0.25 LU of the input (reference material) |
| Distinct algorithms | every pair of the algorithms differs by more than −50 dB |
| Triode (WDF) linear reference null | −116 dB |
| CPU, 48 kHz, one core (thread time) | all four modules, 1 band: 20 %; 4 bands: 43 %; 8 bands: 112 % (not real time) |

## Download and installation

Download the latest release from the [Releases page](https://github.com/ZygoteCode/ZYGOTE-DISTORT/releases):

- `ZYGOTE-DISTORT-vX.Y.Z-windows-x64-VST3.zip`: copy the `ZYGOTE DISTORT.vst3` folder to
  `C:\Program Files\Common Files\VST3\` and rescan plugins in your host (category Fx | Distortion);
- `ZYGOTE-DISTORT-vX.Y.Z-windows-x64-Standalone.zip`: run `ZYGOTE DISTORT.exe`;
- `SHA256SUMS.txt`: checksums of the archives.

Windows 10/11 x64, mono or stereo, 44.1–192 kHz. The binaries are not code-signed; no Visual C++
redistributable is needed.

## Quick start

1. Insert ZYGOTE DISTORT on a track, open the preset menu and pick a preset from the source's category.
2. Turn on **AUTO GAIN** and switch **A/B** or **BYPASS** to judge the effect at equal loudness.
3. Set **MONITOR** to *Harmonics* to hear only what the engines add; use **HARMONICS** to scale it and
   **LOW PRESERVE** to keep it out of the low end.
4. For control rather than character, set **ZHIA** to *Adaptive* and turn on the **Harmonic Budget**
   on the ZHIA page; the status panel explains what it is doing.

The full manual (Italian) is in [docs/USER_MANUAL.md](docs/USER_MANUAL.md).

## Building from source

Requirements: Windows 10/11 x64, Visual Studio 2022 or later with the C++ workload (MSVC, bundled CMake
and Ninja), Git, PowerShell; Python 3 with NumPy for the measurement and preset scripts.

```powershell
git clone https://github.com/ZygoteCode/ZYGOTE-DISTORT.git
cd ZYGOTE-DISTORT
.\scripts\fetch_dependencies.ps1      # JUCE 9.0.7 and Catch2 3.16.1 into External/
.\scripts\build.ps1                   # Release build + all tests
.\scripts\package_release.ps1         # optional: zip archives in dist/
```

Artefacts: `build\release\Source\ZygoteDistort_artefacts\Release\VST3\ZYGOTE DISTORT.vst3` and
`...\Standalone\ZYGOTE DISTORT.exe`. Useful tools in `build\release\Tools\`: `zdist_render` (offline
renderer with loudness report), `zdist_perf` (CPU), `zdist_ui_snapshot` (editor to PNG).

```powershell
python scripts\measure.py --render build\release\Tools\zdist_render.exe --perf build\release\Tools\zdist_perf.exe
python Presets\Authoring\factory_presets.py --render build\release\Tools\zdist_render.exe
```

## Repository layout

```
Source/DSP        JUCE-independent DSP library (curves, oversampling, modules, ZHIA, engine)
Source/Plugin     JUCE processor, parameter layout, background harmonic analyzer
Source/UI         look-and-feel, controls, meters, views, preset bar (ZYGOTE COMP style)
Source/Presets    preset manager
Tests/            Catch2: DSP unit tests, plugin integration, VST3 hosting
Tools/            zdist_render, zdist_perf, zdist_ui_snapshot
Presets/          factory presets (generated) and the authoring/calibration script
docs/             architecture, mathematics, measurement protocol and results, manual, research, logs
```

## Limitations and roadmap

- Windows x64 only; VST3 and Standalone formats.
- Not yet: listening tests, pluginval and DAW test reports, macOS/Linux builds.
- The built-in cabinets are synthetic responses (no third-party impulse responses are shipped); load
  your own for specific cabinets.
- Heavy configurations need a lot of CPU: 8 bands × 4 modules exceed one core on the development
  machine at 44.1/48 kHz; use fewer bands or fewer modules per band. CPU table in
  [docs/MEASUREMENTS.md](docs/MEASUREMENTS.md).
- Algorithm names ("tube-inspired", "tape", "transformer" …) describe algorithmic behaviours inspired
  by those families; they are not emulations of specific products.

Development roadmap and log (Italian): [docs/DEVELOPMENT_ROADMAP.md](docs/DEVELOPMENT_ROADMAP.md),
[docs/DEVELOPMENT_LOG.md](docs/DEVELOPMENT_LOG.md). Changes: [CHANGELOG.md](CHANGELOG.md).

## Licence

ZYGOTE DISTORT is free software under the **GNU Affero General Public License v3.0** ([LICENSE](LICENSE)).
It uses JUCE (AGPLv3) and Catch2 (BSL-1.0); see [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
VST is a registered trademark of Steinberg Media Technologies GmbH. Other product names mentioned in
the research documents belong to their owners and are used only for reference.
