# Training small audio networks fast on one RTX 2060, and pilots that predict the result

2026-12-26. Literature only: nothing was run on this PC.
**R** = read in the source (figures extracted from the page by a tool, the main ones checked twice). **X** = seen only in a search excerpt. **C** = own arithmetic. Every speed names its hardware.
**(a)** = control-rate network, band energies to masks, trained through a differentiable waveshaper. **(b)** = sample-rate recurrent or state-space network, tens of states, imitating a circuit simulator.

## In short

1. Train 8 to 16 seeds or variants fused in one process, in FP32, with data made on the GPU: the best-documented gain on a Turing card that serves both networks.
2. For (b), replace the loop over time with one compiled kernel, then compare it with a diagonal state-space layer.
3. Before any training, listen to the oracle. If it is not preferred to the present DSP, no network of that form can help.
4. Pilots are good at rejecting and weak at promising. Give each a complete short schedule, at 5% of the budget or more, never 1%.

## 1. Speed on Turing

| Lever | Measured | Hardware | Mark |
|---|---|---|---|
| FP16 autocast, small net | [16.2–16.5 s per epoch against 11.6–11.9 s in FP32](https://discuss.pytorch.org/t/fp16-and-bf16-way-slower-than-fp32-and-tf32/162778), 1.4× slower (MNIST CNN, batch 64, loading included) | RTX 2060 mobile, Windows 11 | R |
| FP16, large nets | [1.1× to 3.5×; only matmul and convolution use tensor cores; sizes in multiples of 8](https://docs.nvidia.com/deeplearning/performance/mixed-precision-training/index.html) | 8–16 V100 | R |
| Several models fused in one process | [3.6× to 6.3× the throughput of one after another](https://ar5iv.labs.arxiv.org/html/2102.02344) | RTX 6000 (Turing, 24 GB) | R |
| CUDA graphs | [1.5–3× with many small kernels, 1.05–1.15× above 90% GPU use](https://docs.nvidia.com/dl-cuda-graph/latest/cuda-graph-basics/quantitative-benefits.html) | not stated | R |
| Fused recurrent kernel against separate operations | [forward + backward from 27 + 64 ms to 8.4 + 20 ms; forward then level with cuDNN](https://pytorch.org/blog/optimizing-cuda-rnn-with-torchscript/) | P100 | R |
| Data and augmentation on the GPU, tuned recipe | [94% on CIFAR-10 in 3.83 s, 2 M weights, FP16](https://arxiv.org/html/2404.00498v2) | A100 | R |
| channels_last | [+22% with AMP, 4-D tensors only](https://docs.pytorch.org/tutorials/intermediate/memory_format_tutorial.html): no use here | not stated | X |

Traps:

- **FP16 cannot hold slow poles.** Its spacing just below 1 is 2⁻¹¹, so at 48 kHz the slowest finite decay is 43 ms (C). Keep states, filters, waveshaper and loss in FP32. Autocast [forces exp, log, cumsum and losses to FP32](https://docs.pytorch.org/docs/2.15/amp.html) (R). Half-precision FFTs [accept only power-of-two lengths](https://docs.pytorch.org/docs/2.15/generated/torch.fft.rfft.html) (R).
- **Launches on Windows** [fluctuate between 5 and 20 µs](https://forums.developer.nvidia.com/t/kernel-launch-latency/62455) (R, forum, 2018). 2048 steps × 30 kernels at 5 µs is 0.3 s per training step (C).
- **Fusing seeds** needs layers built from matmul or convolution, or an own kernel: [vmap has no rule for nn.GRU](https://discuss.pytorch.org/t/vmap-over-gru-batching-rule-not-implemented-for-aten-gru-input/208743) (X).
- **[NVIDIA Warp](https://nvidia.github.io/warp/stable/)** compiles Python kernels with automatic gradients; Windows, Turing or newer, driver R580 (R). Trap: [long loops are not replayed backward](https://nvidia.github.io/warp/v1.19/user_guide/differentiability.html). A product recursion silently gives 32, 8, 2 instead of 4, 4, 4 unless each step is stored (R).
- Prebuilt PyTorch [starts at Turing from version 2.15](https://dev-discuss.pytorch.org/t/notice-cuda-12-6-wheels-will-no-longer-be-published-from-pytorch-2-15-drops-maxwell-pascal-volta/3432) (R): freeze the version.

## 2. Architectures that train in parallel over time

| Approach | Speed-up | Measured on | Mark |
|---|---|---|---|
| QRNN against cuDNN LSTM | [batch 8: 5.5× at 32 steps, 16.9× at 512; batch 256: 1.3–1.4×](https://ar5iv.labs.arxiv.org/html/1611.01576) | K40, inference; training "similar" | R |
| minGRU / minLSTM against plain-PyTorch GRU / LSTM | [175× / 235× at 512 steps, 1324× / 1361× at 4096; 88% more memory](https://arxiv.org/html/2410.01201v3) | T4 (Turing), batch 64; baseline is not cuDNN | R |
| DEER (Newton, ordinary GRU) | [1000 steps, batch 16: 14.8× with 8 units, 7.1× with 16, 3.7× with 32, 1.3× with 64; 0.4, 1.4 and 5.0 GB at 8, 16 and 32](https://ar5iv.labs.arxiv.org/html/2309.12252) | V100, JAX, forward pass | R |
| ParaRNN (Newton, diagonal or 2×2 Jacobian) | [up to 665×, 3 iterations](https://arxiv.org/html/2510.21450v2) | A100, own kernels | R |
| Exact gradient of recursive filters | [2.5–2.8× faster than frequency sampling](https://arxiv.org/html/2404.07970v4) | M1 Pro, one thread | R |

The huge figures are against one launch per step. Against one fused kernel with large batches the gain almost disappears (first row). With generated data, thousands of short segments run side by side, so for (b) a compiled time loop with warm-started states comes first. Dense Newton methods stop paying at about 16 states in 6 GB (own reading). For (a), sequences are short: choose by quality and CPU cost, using convolutions or minGRU to fuse seeds.

Accuracy in audio, about 800 weights: [LSTM best on both overdrives (ESR 0.113 and 0.062), S6 on the LA-2A compressor (0.020), S4D often close, LRU slowest to converge and most erratic](https://arxiv.org/html/2405.04124v6) (R).

FIR-to-IIR trap: a filter trained by frequency sampling [got worse when run sample by sample, spectral loss from 1.83 to 2.92](https://arxiv.org/html/2404.07970v4) (R). Train in the form that will run.

## 3. Optimisers and schedules

| Choice | Evidence | Mark |
|---|---|---|
| AdamW + averaged weights (EMA) | [+0.66% over AdamW on 17 tabular sets, 12 wins, 4 ties, 1 loss](https://arxiv.org/html/2604.15297v2), small MLPs | R |
| Muon | [+0.32%, 12/3/2, but tuning took 2.3–3.0× as long](https://arxiv.org/html/2604.15297v2) | R |
| SOAP | [2× to 19× lower error than Adam on 10 differential equations, about 2× the time](https://arxiv.org/html/2502.00604v2) | R |
| Shampoo / schedule-free AdamW | [28% / 8% faster to target](https://arxiv.org/html/2502.15015v1), 8 V100, large workloads | R |
| Linear decay to zero inside the budget | [CIFAR-10 at 5% budget: 89.2% against 83.4–86.4% with steps](https://ar5iv.labs.arxiv.org/html/1905.04753) | R |
| One cycle | [92.4% in 10k iterations against 91.2% in 80k](https://arxiv.org/abs/1708.07120) | X |
| µP | [best rate at 2 M weights still best at 10 B; fails with decoupled weight decay 0.1](https://arxiv.org/html/2404.05728v6), transformers only | R |

Own reading: (b) resembles the differential equations (noise-free targets), so try SOAP in the pilot; (a) resembles the tabular case, so AdamW, short warm-up, linear decay, EMA. Muon needs an own FP32 version. Sweep the learning rate at three widths instead of µP.

## 4. Predicting the final result

- **Ranking.** Kendall correlation with the final order: [0.27–0.35 at 0.5% of the budget, 0.38–0.48 at 1%, 0.67–0.74 at 5%, 0.69–0.76 at 10%](https://ar5iv.labs.arxiv.org/html/1905.04753) (R, 79 CIFAR-10 networks). 0.74 orders 87% of random pairs correctly (C); near-ties do much worse.
- **Discarding.** [A fixed number of epochs beat successive halving and curve extrapolation: mean rank 1.1 against 2.0, 2.9 and 4.0](https://arxiv.org/html/2404.04111v1) (R, fully connected nets).
- **Extrapolating.** [Power laws fitted on 10% of ImageNet had an RMSE of 23.9, on 50% 5.1; they are usually optimistic. Lowest and highest of several functions enclosed the truth in over 80% of classification cases](https://ar5iv.labs.arxiv.org/html/2207.01725) (R). [About 14% of learning curves are ill-behaved](https://arxiv.org/abs/2505.15657) (X).
- **Speech enhancement.** [Quality grew with data, but first fell among the smallest sets; operations say more than weight counts](https://arxiv.org/html/2406.04269v1) (R).
- **Noise.** [Comparing single runs gives about 10% false alarms and misses 75% of real gains. Advised: same seeds and splits for both, 29 pairs, win rate above 75%](https://ar5iv.labs.arxiv.org/html/2103.03098) (R). [Related items can make true errors 3× larger than naive ones](https://arxiv.org/html/2411.00640v1) (R), so count authors, not clips: 8 authors reveal a difference of one standard deviation, 32 half of one (C, 80% power).

## 5. Defects to find before training

| Defect | Evidence (R unless marked) | Check |
|---|---|---|
| Same author on both sides | [75.7% fell to 58.5%, and a significant 7-point lead vanished](https://archives.ismir.net/ismir2007/paper/000341.pdf) | split by author, device, session; hash duplicates |
| Leaks in general | [8 types, 329 papers; in 4 studies the lead of complex models over logistic regression all but vanished](https://ar5iv.labs.arxiv.org/html/2207.07048) | linear or closed-form baseline first |
| Misalignment | [SignalTrain: 4 files late by 8583 samples, one in the wrong split](https://zenodo.org/records/3824876) | cross-correlate every pair; [NAM repeats a segment and warns above ESR 0.01](https://raw.githubusercontent.com/sdatkinson/neural-amp-modeler/main/nam/train/core.py) |
| False bandwidth | [about 25% of LibriTTS, 100% of Common Voice and DNS5 LibriVox](https://arxiv.org/html/2506.01611v1) | measure it; no loss above it |
| Dirty targets | [700 selected hours beat 2500 on no-reference scores, not on most reference ones](https://arxiv.org/html/2506.23859v2) | filter, then listen |
| Trivial answer | [no model learned a low-pass filter: all turned the whole signal down](https://arxiv.org/html/2405.04124v6) | score silence, copy, quieter copy, constant mask |
| Judge fooled | [PESQ 3.82 and last in the listening test; changing one sample gave 3.46](https://arxiv.org/html/2406.03460v1) | two unrelated judges, known-bad clips, ears |
| Code | [overfit one batch, check the first loss, input-free baseline](https://karpathy.github.io/2019/04/25/recipe/) | finite differences for each kernel; Python against C++ |
| No ceiling | vocals: [ideal masks 9.0–9.3 dB](https://arxiv.org/pdf/2010.09453v2), [Open-Unmix 6.3](https://sigsep.github.io/open-unmix/results.html) (X) | (a) optimise masks per clip, no network; (b) simulator against itself at a finer step |

## 6. Real-time CPU inference

| Model | Cost, 48 kHz | Hardware | Mark |
|---|---|---|---|
| LSTM 1×16 | [7.5 µs per 64 samples, 0.6% of a core](https://docs.rs/crate/NeuralAmpModeler-rs/0.1.0/source/docs/benchmarks.md) | Ryzen 7 5700U, AVX2 | R, author's figures |
| LSTM 1×8 / 2×16 | [2.3 / 10.9 µs per 64 samples; scalar code 45 µs](https://docs.rs/crate/NeuralAmpModeler-rs/0.1.0/source/docs/benchmarks.md) | AVX2, CPU not named | R |
| NAM A1 Standard ([13.8k weights](https://www.tone3000.com/blog/a2-next-generation-neural-amp-modeler)) / A2-Full | [36.9 / 27.3 µs per 64 samples](https://docs.rs/crate/NeuralAmpModeler-rs/0.1.0/source/docs/benchmarks.md) | Ryzen 7 5700U | R |
| LACE / NoLACE, nets that steer a postfilter | [100 / 400 MFLOPS, 0.15% / 0.75%](https://opus-codec.org/demo/opus-1.5) | CPU not named | R |

- **Engines.** [ONNX Runtime fastest for stateless nets, LibTorch for stateful ones; every engine tested broke real-time rules](https://arxiv.org/html/2506.12665v1) (R, three laptops, no times in the text). [RTNeural beats the PyTorch C++ API on small layers](https://ar5iv.labs.arxiv.org/html/2106.03037) (R, i7-9750H).
- **Quantisation.** In S4D nets of 3.9k and 21.5k weights [states and transition matrix are the fragile part; with 16-bit states the loss was 0.2–0.6 points, with 8-bit 2.8–8.8](https://arxiv.org/html/2506.12480v1) (R, image sequences). [A pruned int8 LSTM enhancer lost 0.2 dB](https://ar5iv.labs.arxiv.org/html/2005.11138) (R, Cortex-M7). At 48 kHz a Q15 pole stops at 0.68 s, an int8 pole at 2.7 ms (C). Keep (b) in float32: 16 LSTM units take under 5 KB (C). Int8 weights make sense only for (a) near 1 M.
- **Even load.** [Constant-work ring buffers, resets staggered across layers](https://github.com/mikeoliphant/NeuralAudio) (R). [Skipping 63% of state updates cost 0.05 dB](https://ar5iv.labs.arxiv.org/html/2005.11138) (R), but lowers the average, not the worst block. Thread pools add latency. For (a): one layer per sub-block, masks applied at the next frame (own suggestion).

## 7. Pilot protocol (own proposal; thresholds are not from the literature)

1. **Gate without training.** One judge scores the floor (best of present DSP and closed-form fit), the ceiling (oracle), the repeat noise and known-bad clips. Stop if the owner, blind and level-matched, does not prefer the ceiling, or if it beats the floor by under three times the noise.
2. **Bug test.** Overfit one batch through the real chain; finite differences; same output in C++.
3. **Pilot.** One fused job: two sizes × 25, 50, 100% of the data × 4 seeds, own schedule down to zero, 5% of the budget. Best arm again at 10% and 20%.
4. **Forecast.** Fit several functions, keep the pessimistic one. First predict the 20% run from the shorter ones; if that misses, distrust the forecast.
5. **Go** only if the pessimistic forecast beats the floor on unseen authors, wins over 75% of pairs with the author-clustered interval above zero, and the owner prefers the pilot clips.
6. **Stop rules written beforehand:** end the run if it leaves the forecast band at 10, 25 or 50%.

## 8. Not verified

- No published FP16, CUDA-graph or scan timing for recurrent nets on a 2060 under Windows, nor a statement that CUDA graphs work there.
- Ranking and extrapolation evidence comes from images and tables, not small audio nets.
- No AVX2 measurement showing int8 faster than float32 for tens of recurrent units.
- No published training cost through a differentiable waveshaper.
- The [DAFx26 engine comparison](https://www.dafx.de/paper-archive/2026/papers/DAFx26_paper_16.pdf) was unreachable.
