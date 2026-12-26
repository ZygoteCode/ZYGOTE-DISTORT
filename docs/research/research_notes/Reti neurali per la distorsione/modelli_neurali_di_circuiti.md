# Neural models of distortion circuits (literature, December 2026)

Tags: **[R]** read in the source; **[E]** seen only in a search excerpt or abstract; **[C]** computed here from figures that were read; **[I]** my inference.
ESR is error energy over signal energy (1% = -20 dB). Papers differ in pre-emphasis and test audio, so compare rows only roughly.

## 1. Accuracy versus size

| Model and target | Parameters | Cost | Error | Source |
|---|---|---|---|---|
| Real linear recurrent units (LRU) + ADAA, overdrive, one setting, 96 kHz | 632 | 0.9% of an M2 Pro | ESR 0.40% | [R] [Esqueda & Murai 2025](https://dafx25.dii.univpm.it/wp-content/uploads/2025/09/DAFx25_paper_61.pdf) |
| Same, larger | 6,024 | 4.4% | 0.31% | [R] same |
| Same, diode clipper | 24 | not given | 0.97% | [R] same |
| NAM A1-Standard | 13,802 | 13.3k MAC/sample [C] | median 0.62% over the retrained library | [R] [A2 guide](https://www.tone3000.com/guides/nam-a2-the-complete-guide), [Core](https://github.com/sdatkinson/NeuralAmpModelerCore) |
| NAM A2-Full (vendor figures) | 12,146 | 11.8k MAC/sample [C]; 30-40% less CPU than A1 | median 0.33% | [R] same two |
| NAM A2-Lite (vendor figures) | 1,871 | 316x real time, Apple M5 | about level with A1 by ear | [R] same two |
| Gated convolution + temporal FiLM, 27 overdrives, 36 settings each | 56.7k [C] | 37k MAC/sample [C] | 0.87% | [R] [Dal Rì 2026](https://arxiv.org/abs/2612.17671) |
| S4D + FiLM, same test | 33.8k [C] | 20k MAC/sample [C] | 1.19%, best spectral error | [R] same |
| GRU + latent FiLM, same test | 13.7k [C] | 11.8k MAC/sample [C] | 1.42% | [R] same |
| LSTM, LRU, S4D, Mamba-type S6, two overdrives with knobs | about 800 | 812-1,160 operations/sample | 6-18%; LSTM best | [R] [Simionato 2024](https://arxiv.org/abs/2405.04124) |
| Stability-constrained LSTM, 4 layers of 8, fuzz with two knobs | 2.2k | 2.4k operations/sample | 1.2% (1.8% with the proven constraint) | [R] [Kallinen 2026](https://arxiv.org/abs/2509.15622) |
| WaveNet pruned 90%, incl. Fuzz Face | 2.8k non-zero [C] | about 0.6 of real time, iPhone 16 Pro | below 0.034% (demo paper, informal listening; an outlier) | [R] [Sato 2026](https://arxiv.org/abs/2607.10086) |

- **Koopman network (KLANN):** claims parity with the best networks at a tenth of the parameters. Its results table is an image, so I have no figures. No knobs. [R] [Huhtala 2024](https://aaltodoc.aalto.fi/items/be3d0f6f-f4f0-4eb6-9f04-753c90d867c6)
- **Differentiable WDF:** a 2x16 network in place of the diodes cut the error against a *measured* clipper from 0.0114 to 0.0044. It ran 1.27x faster than the exact Wright Omega model but 9x slower [C] than the approximate one. [R] [Chowdhury 2022](https://zenodo.org/records/6797472)
- S5: no audio result found.

**Fuzz with slow bias shift.** The direct test is a fuzz designed in LiveSPICE with a 2.5 s release. [R] [Comunità 2023](https://arxiv.org/abs/2211.00497)

| Model | Parameters | Spectral error |
|---|---|---|
| Gated convolution, 45 ms memory | 32k | 0.502 |
| Same, wider | 71k | 0.505 |
| Same family, 2.5 s memory | 26k | 0.435 |
| LSTM-96 | 38k | 0.442 |
| Gated convolution + slow modulation path (TFiLM) | 71k | **0.279** |

Width does not help and long memory helps little; an explicit slow modulation path does.
Across several fuzz pedals S4 won (0.42 with 19k parameters, LSTM-96 1.16), while on one Fuzz Face emulation with a knob the LSTM won (0.156, best S4 0.262). [R] [Comunità 2025](https://arxiv.org/abs/2502.14405)

**Sag.** No dedicated study found. The A2 authors only state that their 132 ms window helps with sag and compression. [R] [A2 guide](https://www.tone3000.com/guides/nam-a2-the-complete-guide)

## 2. Knob conditioning

| Evidence | Result | Source |
|---|---|---|
| Five knobs, 15,000 one-second clips at random settings, concatenation, LSTM-32 | Judged as close to the real amplifier as an offline LTspice model (30 experts) | [R] [Juvela 2023](https://arxiv.org/abs/2403.08559) |
| Six knobs, 75 settings x 3 min, chosen by active learning | Matches one NAM per setting by ear (10 listeners). Random choice doubles the MSE [C]; favouring extreme positions is worse still | [R] [Grötschla 2025](https://arxiv.org/abs/2509.26564) |
| Overdrive, 25 settings, GRU-32, spectral error | Concatenation 1.93, FiLM 0.54, static hypernetwork 0.70, dynamic hypernetwork 0.43 | [R] [Yeh 2024](https://arxiv.org/abs/2408.04829) |
| 27 pedals | Temporal FiLM best for convolutions, plain FiLM best spectrally for S4D. All 36 settings were in training, so unseen positions were not tested | [R] [Dal Rì 2026](https://arxiv.org/abs/2612.17671) |
| Amplifier, few positions | Best loss 0.30 on seen and 1.01 on unseen settings | [R] [Comunità 2025](https://arxiv.org/abs/2502.14405) |
| LRU | FiLM inflated the network; the authors suggest feeding knobs into the LRU matrices (untested) | [R] [Esqueda & Murai 2025](https://dafx25.dii.univpm.it/wp-content/uploads/2025/09/DAFx25_paper_61.pdf) |

A static hypernetwork computes weights once per setting, so at run time it should cost the same as the plain network. [I]
**Moving knobs crackle.** With silent input, unconstrained LSTMs emitted up to -27 dBFS on a fuzz. The authors note that no dataset with moving controls exists. [R] [Kallinen 2026](https://arxiv.org/abs/2509.15622)

## 3. Simulated circuits as teacher

| Teacher | Student | Result | Source |
|---|---|---|---|
| SPICE, Bassman preamp, 4 h, random gain | WaveNet, about 30k / 600 parameters | ESR 0.32% clean to 2.0% at full gain / 1.3% to 11% | [R] [Damskägg 2019](https://arxiv.org/abs/1811.00334) |
| LTspice diode clippers, 44.1 kHz | LSTM-8, neural ODE | SDR 30.9 dB and 26.4 dB | [R] [Wilczek 2022](https://arxiv.org/abs/2205.01897) |
| Tape hysteresis plug-in, 16x, 8 Newton iterations | Recurrent, 64 units | ESR 2.9%, timing effects included | [R] [Mikkonen 2023](https://arxiv.org/abs/2305.16862) |
| Older NAM networks | A2 | Vendor: sounds as good as the teacher, 30-40% less CPU | [R] [A2 guide](https://www.tone3000.com/guides/nam-a2-the-complete-guide) |

Traps:
- **A clean teacher does not give a clean student.** Networks trained on recordings of real pedals still aliased above the audibility threshold. [R] [Carson 2025](https://arxiv.org/abs/2505.11375) A study that also tried oversampled training data, filters between layers and spectral losses found only pruning viable, at a cost in accuracy. [R second-hand] [Mikkonen & Werner 2025](https://dafx25.dii.univpm.it/wp-content/uploads/2025/09/DAFx25_paper_72.pdf); original [E] [Vanhatalo 2024](https://aes2.org/publications/elibrary-page/?id=22384)
- **SPICE is slow:** several hours per listening-test clip for a whole amplifier, worsening quadratically with circuit size. [R] [Juvela 2023](https://arxiv.org/abs/2403.08559)
- **The sample rate is learned:** the LSTM-8 above fell from 30.9 to 19.6 dB when run at 192 kHz. [R] [Wilczek 2022](https://arxiv.org/abs/2205.01897)

## 4. Aliasing made by the network

Measured with sines: noise-to-mask ratio (NMR, audible above roughly -10 dB), aliasing-to-signal ratio (ASR), or harmonic-to-alias SNR.

| Cure | Gain | Cost | Source |
|---|---|---|---|
| Fine-tuning on sines with the aliases removed | Mean NMR falls 14-36 dB [C]; beats 2x oversampling in 7 of 8 models | None at run time. ESR against the device worsens 3-6 dB [C]; convolutional models sounded duller; little help above 10 kHz | [R] [Carson 2025](https://arxiv.org/abs/2505.11375) |
| ADAA inside LRU blocks, 96 kHz | 4.2 kHz sine: worst alias about -20 dB, then mostly below -60 dB | Included in the CPU figures of section 1 | [R] [Esqueda & Murai 2025](https://dafx25.dii.univpm.it/wp-content/uploads/2025/09/DAFx25_paper_61.pdf) |
| ADAA inside LSTM / GRU at 2x | Up to about 30 / 20 dB over plain 2x, shrinking with frequency | Needs at least 2x; alters harmonics; CPU cost not published | [R] [Mikkonen & Werner 2025](https://dafx25.dii.univpm.it/wp-content/uploads/2025/09/DAFx25_paper_72.pdf) |
| Oversampling the network | 11 of 14 high-gain models audible at 1x, none at 8x (4.2 kHz sine) | CPU times the factor | [R] [Carson, resampling](https://arxiv.org/abs/2501.18470) |
| Stretched tanh (1.8) | ASR -27%, only 1.4 dB [C] | ESR 1.35% to 1.66% | [R] [Sato & Smith 2025](https://arxiv.org/abs/2505.04082) |
| Windowed output head (A2) | Spectrograms only, no figures | Small | [R] [A2 guide](https://www.tone3000.com/guides/nam-a2-the-complete-guide) |

Gated activations gave the lowest ESR and 6-9 times more aliasing than the cleanest ones. [R] [Sato & Smith 2025](https://arxiv.org/abs/2505.04082)

## 5. Networks trained only to remove a waveshaper's aliasing at 1x

I found none. Nearest work:
- Carson's fine-tuning: 1x, no added latency, but it repairs a network, not a waveshaper. [R] [Carson 2025](https://arxiv.org/abs/2505.11375)
- State-trajectory network trained on antialiased targets, moderately oversampled. [E] [Köper 2023](https://www.dafx.de/paper-archive/2023/DAFx23_paper_53.pdf)
- Vocoder activations with ADAA, roughly equal to 2x oversampling. [E] [arXiv 2512.20211](https://arxiv.org/abs/2512.20211)

An open niche, not a proven route. [I]

## 6. Stability

- **Constrained LSTM (the only direct audio evidence):** control noise falls from between -87 and -27 dBFS to -156 dBFS or less. Cost in ESR on a fuzz: 6 dB with one layer, none with four layers and a perceptual loss. The more accurate spectral-norm variant lacks a formal proof. [R] [Kallinen 2026](https://arxiv.org/abs/2509.15622)
- **LRU:** the parametrisation keeps the poles inside the unit circle, in training and in use. [R] [Esqueda & Murai 2025](https://dafx25.dii.univpm.it/wp-content/uploads/2025/09/DAFx25_paper_61.pdf)
- **Recurrent equilibrium networks:** contracting for every parameter value; the acyclic form needs no solver. No audio use found. [R] [Revay 2023](https://arxiv.org/abs/2104.05942)
- **L2-bounded state-space (L2RU):** the complete form is more accurate but 6.5x slower to train [C] than the diagonal one. No audio use found. [R] [Massai 2026](https://arxiv.org/abs/2503.23818)
- **Port-Hamiltonian:** passive identification of a measured equaliser exists; no neural distortion model found. [E] [Najnudel 2021](https://dafx2020.mdw.ac.at/proceedings/papers/DAFx20in21_paper_16.pdf)

## 7. Failure modes

- **ESR predicts listening poorly:** rank correlation -0.31 overall; multi-resolution STFT reaches -0.43 (distortion alone: -0.39 and -0.54). [R] [Comunità 2025](https://arxiv.org/abs/2502.14405)
- **Audibility:** aliasing went unnoticed on guitar and bass but was obvious on sweeps. [R] [Carson 2025](https://arxiv.org/abs/2505.11375)
- **Loss:** without pre-emphasis highs are learned badly. [R] [Damskägg 2019](https://arxiv.org/abs/1811.00334) A-weighting won a listening test. [R, abstract] [Wright 2019](https://arxiv.org/abs/1911.08922)
- **Training:** LSTMs often diverged to NaN; the other families did not. [R] [Comunità 2025](https://arxiv.org/abs/2502.14405)
- **Transients:** convolutional and concatenation-conditioned models are weakest. [R] [Yeh 2024](https://arxiv.org/abs/2408.04829)
- **Level:** error rises with drive (section 3), hence random input gain of ±15 dB in training. [R] [Damskägg 2019](https://arxiv.org/abs/1811.00334)
- **Sample rate:** resample around the network; running it below its training rate risks instability. [R] [Carson, resampling](https://arxiv.org/abs/2501.18470)

## 8. The .nam format

- **File:** JSON with `version`, `architecture`, `config`, flat `weights`, optional `sample_rate` (48 kHz if absent) and `metadata` (loudness, input and output level in dBu). [R] [specification](https://neural-amp-modeler.readthedocs.io/en/latest/model-file.html)
- **Core:** MIT, v0.6.2 (10 December 2026), C++20, needs Eigen (MPL-2.0) and nlohmann/json. Reads file versions 0.5.0 to 0.7.0: Linear, ConvNet, LSTM, WaveNet, plus the `SlimmableContainer` and `Sequential` wrappers. An A2 file is a container with both sizes. [R] [repository](https://github.com/sdatkinson/NeuralAmpModelerCore)
- **Loading:** `get_dsp(path)`, then `Reset(sampleRate, maxBlock)` off the audio thread (it may allocate), then `process()`. Changing A2 size is thread-safe but not real-time safe. [R] [API](https://neuralampmodelercore.readthedocs.io/en/latest/api/get_dsp.html)
- **Host duties:** only Linear models adapt their rate; for the others the host must resample. [I from the API]
- **Alternative loader:** NeuralAudio, MIT, optimised A1, A2 and LSTM, C interface. [R] [NeuralAudio](https://github.com/mikeoliphant/NeuralAudio)
- MIT and MPL-2.0 code can go into an AGPL plug-in. [I] Each model file has its own licence. [E] [overview](https://www.komposition101.com/blog/what-is-nam-the-neural-amp-modeler-format-and-every-device-that-runs-it)

## 9. What this means for the plug-in [I]

1. Distilling a circuit already solved exactly buys CPU, not quality: well-documented networks stop at 0.3-1% ESR. Cheaper solvers are the rival: a piecewise-linear WDF of an overdrive avoids iteration. [R, abstract] [DAFx26](https://dafx26.mit.edu/program/)
2. Quality can rise only with a teacher that cannot run live: a full SPICE circuit or real hardware.
3. Best-supported design: stable LRU blocks with ADAA at 2x, plus a separate slow path for bias and sag.
4. The simulators can supply what the literature lacks: thousands of random settings, moving knobs, silence and exact alias-free targets.
5. Judge a pilot on NMR, unseen settings, moving knobs on silence and listening, not on ESR alone.

## 10. Not verified

- Köper 2023, Vanhatalo 2024 and Najnudel 2021: abstracts or excerpts only (server unreachable, bot check, not opened).
- A2 listening scores: published as charts; the raw data (1,184 participants, 37 tones) was not downloaded. [R] [data](https://github.com/tone-3000/a2-mushra-data)
- CPU figures come from different machines and code; none was measured here.
