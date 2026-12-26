# Intermodulation between notes and sources (research notes)

Compiled 2026-12-26 from the web. IM = intermodulation. **[R]** read in the source (web pages through an extraction tool, papers as extracted text); **[A]** abstract or landing page only; **[S]** search excerpt only; **[D]** my derivation. Patent status is from Google Patents, not legal advice.

## 1. Novelty

The building blocks exist. I did not find them combined: a learned, time-varying partition that sends partials to parallel waveshapers to reduce audible IM.

| Closest prior art | What it does | Distance from the idea |
|---|---|---|
| Hit'n'Mix RipX DAW [R] | Offline AI separation of a mix into notes. [Saturation since v7.0.0 (Nov 2023), Distortion new in v9.0.0 (11 Nov 2026)](https://hitnmix.com/changes/). On a note selection [each note gets its own effect](https://hitnmix.com/2023/07/16/ripx-deepcreate-for-revolutionary-music-recording-creation/) (the example given is Delay) | Closest product to per-note distortion of a mix. An editor, not a live insert. That Saturation also works per note is my inference |
| [iZotope Ozone 11](https://docs.izotope.com/ozone11/en/general-controls/index.html) [R] | Stem Focus limits the whole module chain to vocals, bass or drums. The Exciter also has a Transient/Sustain mode: two streams with separate settings that add back to the input when unprocessed | Saturation of neural stems and a two-stream partition with saturation already ship. The split ignores IM |
| [Laguerre & Scavone, DAFx](https://dafx2020.mdw.ac.at/proceedings/papers/DAFx20in21_paper_2.pdf) [R] | Mono guitar into 12 chromatic comb filters, one distortion each. IM falls 11.6 dB on average, against 34.4 dB with a real hex pickup (one interval, three products) | Closest paper. Fixed filters whose sum is not flat, so the linear part changes. No listening test |
| [Abel & Werner, DAFx-15](https://www.ntnu.edu/documents/1001201110/1266017954/DAFx-15_submission_72.pdf/6940422d-a958-4698-b861-4aea48a615ee) and [US10019980B1](https://patents.google.com/patent/US10019980) [R] | Distorts each mode, or group of modes, of a modal filter bank: no dissonant IM if modes are alone or harmonically related | Same principle, no assignment step. Patent active, expiry shown as 2036; its distortion claims (19-24) depend on a gated modal reverberator. Worth a professional check |
| [Moliner et al., DAFx 2020](https://acris.aalto.fi/ws/portalfiles/portal/51973173/Eloi2020_Virtual_bass_DAFx2020.pdf) [R] | Virtual bass: soft tonal/transient/noise masks that sum exactly to the input; the nonlinearity acts on transients only, where IM can be neglected | Same mask algebra, driven by rules. MUSHRA 47.0 against 29.4 for one nonlinear device (11 listeners) |
| [US7206419B1](https://patents.google.com/patent/US7206419) (expired), [US20080049950A1](https://patents.google.com/patent/US20080049950A1/en) (abandoned) [R] | Phase-matched multiband guitar distortion; the second adds cross-coupling between bands to bring some IM back | The fixed crossover to beat, and a precedent for an "IM amount" control |
| Per-string hardware: [Roland GR-D](https://www.roland.com/se/products/gr-d/), [Spicetone 6Appeal](https://cdn.shopify.com/s/files/1/0253/7907/files/Polyphonic_Distortion_with_Multichannel_Guitar_Pickups_9f462fe3-34e9-439c-bd50-9bbf23eb3abd.pdf), [Paradis 1984, Mathons VST 2005](https://matthiasgrob.org/pParad/WhyPolyDistortion.html) [R]; [SY-1000](https://www.soundonsound.com/node/4921062?page=2), [US4069732](https://patents.google.com/patent/US4069732) [S] | One distortion per string | Built around a hex pickup |

Also near: [PEEL STEMS 2](https://mixdownmag.com.au/news/zplane-cuts-stem-separation-latency-by-49-with-peel-stems-2/) separates four stems live at 245 ms latency [S]; [Dynamic Band Splitting](https://arxiv.org/abs/2610.14993) (Oct 2026) learns band edges, for separation only [A]. EHX's "polyphonic fuzz" is a [2020 forum idea](https://ehx.com/?p=86491) [R].

**Not found:** an IM-driven assignment (learned or not) in front of a distortion; max-k-cut or colouring applied to partials; an IM-based training loss; an IM-aware spectral clipper. This is absence from these searches, not proof. Espacenet, J-PlatPat and CNIPA were not searched.

**Novelty queries, as typed** (P = restricted to patent sites):
1. polyphonic distortion plugin separates notes before distortion no intermodulation chords per-note distortion
2. hexaphonic distortion guitar per-string fuzz intermodulation paper polyphonic pickup nonlinear processing each string separately
3. "polyphonic distortion" OR "polyphonic fuzz" pedal regular mono guitar pickup each note distorted separately DSP 2025 2026
4. patent source separation then apply distortion effect to each separated note or sound source reduce intermodulation guitar mono signal polyphonic
5. P: polyphonic distortion apparatus musical tone signal separate each pitch nonlinear processing suppress intermodulation chord patent
6. P: guitar effect per string distortion divided pickup intermodulation distortion generated between strings avoid patent
7. P: neural network stem separation then saturation or harmonic generation applied to separated components, recombined mix, reduce intermodulation distortion patent audio enhancement
8. patent "intermodulation" "time-frequency" mask split audio components separate nonlinear harmonic generation each component saturator "source separation" exciter tonal components individually distortion US patent 2020..2026
9. site:patents.google.com "polyphonic" "distortion" guitar "each note" OR "individual notes" separated from monophonic pickup signal digital signal processing fuzz effect pitch shifting filter bank
10. plugin 2026 AI stem-aware saturation distortion separates vocals drums bass from mix and saturates each source separately in real time
11. "without intermodulation" waveshaping polyphonic signal sinusoidal model OR "phase vocoder" harmonics per partial distortion paper DAFx
12. spectral clipper plugin clips each frequency band or FFT bin separately less intermodulation distortion "spectral clipping" mastering Newfangled Saturate 26 critical bands
13. adaptive crossover multiband distortion neural network time-varying band split minimise intermodulation learned saturation plugin paper

Also looked up by name: RipX, Ozone Stem Focus, Eventide Physion, EHX Attack Decay, Mathons, Roland/Boss, Abel & Werner, Fernández-Cid.

## 2. Perception

| Study | Relation with listeners' ratings |
|---|---|
| [Lee & Geddes 2003](https://cdn.shopify.com/s/files/1/0142/2848/8292/files/12465.pdf) [R] | THD r = -0.42, IMD -0.35, neither significant; GedLee Gm 0.68 (21 stimuli) |
| [Tan, Moore & Zacharov 2003](https://convexoptimization.com/TOOLS/Tuan.pdf) [R] | Multitone score DS, inverse: 0.98 speech / 0.97 music, then 0.87 / 0.80 in experiment 2 |
| [Aalborg thesis 2007](https://projekter.aau.dk/projekter/files/9852082/07gr1061_Thesis.pdf) [R] | THD -0.48, IMD -0.45. Detection thresholds in Rnonlin (1 = clean): 0.958-0.992 for quadratic and cubic curves, 0.996-0.999 for hard clipping (6 listeners each) |
| [Herbst 2019](https://pure.hud.ac.uk/ws/portalfiles/portal/15105454/Herbst_Distortion_and_Rock_Guitar_Harmony.pdf) [R] | 171 listeners, guitar chords. Spectral fluctuation -0.90, sharpness -0.74, loudness -0.67, classic roughness models only -0.41 and -0.56 |
| [Baltes et al. 2023](https://doi.org/10.1121/10.0020667) [A, via PubMed] | Pleasantness follows the *variability* of roughness, spectral centroid and intensity. It drops more for minor than major triads, and for asymmetric than symmetric curves |

- **IM against harmonics.** Tan et al.: products far from the original partials are heard more easily, and the IM in their stimuli always lowered quality.
- **Chord type decides.** [Herbst's ratings](https://pure.hud.ac.uk/ws/portalfiles/portal/15105454/Herbst_Distortion_and_Rock_Guitar_Harmony.pdf) (1-10), clean to distorted: power chord 7.40 to 6.06, major 7.52 to 5.61, minor 6.96 to 3.89, altered dominant 6.06 to 3.35.
- **When IM is welcome.** For a fifth (110 + 165 Hz) the products fall at [55 and 275 Hz](https://arxiv.org/abs/2504.04919): an octave below the root, and its major third [R]. Tempered thirds give close, beating components instead. US7206419 calls per-string distortion musically uninteresting; Spicetone found a hex plus mono blend pleasant.
- **Gap.** I found no blind test of the same chord with and without IM.

## 3. Networks, latency, resolution

| Latency | System | SDR | Cost |
|---|---|---|---|
| 5 ms | [TasNet's original window](https://arxiv.org/html/2402.17701v1) [R] | None found; the authors preferred 1024 samples | - |
| 23 ms | [HS-TasNet-Small](https://arxiv.org/html/2402.17701v1) [R] | 4.48 dB | 16 M parameters, [1.38 GMAC/s](https://arxiv.org/abs/2609.12201) |
| 23 ms | [RT-STT](https://arxiv.org/html/2511.13146v1) [R] | 5.17 dB | 383 k, [11.39 GMAC/s](https://arxiv.org/abs/2609.12201) |
| 46 ms (23 of it look-ahead) | [Analog Devices, on a DSP chip](https://arxiv.org/abs/2609.12201) [R] | 4.70 dB | 131 k, 1.89 GMAC/s |
| 92 ms | [Band-SCNet](https://www.isca-archive.org/interspeech_2025/yang25d_interspeech.html) [A] | 7.79 dB | 2.59 M |
| Offline | [BS-Locoformer Large](https://arxiv.org/html/2505.07631v1) [R] | 9.58 dB | - |
| Offline | [Six guitar strings, Wave-U-Net](https://robotics.ntua.gr/wp-content/uploads/sites/2/2025_Bastas_Deep-Guitar-StringSeparation-TablatureTranscription_TASLP_final.pdf) [R] | SDR 7.40, SIR 16.6 dB; 5.75 dB SDR from a real pickup mix, 0.90 dB from a microphone | - |

SDR on MUSDB18-HQ except the last row; definitions vary.

**Tiny models.** Speech masks run on [48-171 k parameters and about 35 MMAC/s with 32 ms windows](https://arxiv.org/html/2503.00340v2) [R]. The nearest relative of our network is [JIT-MPE](https://arxiv.org/abs/2610.33113) (Oct 2026), a causal note detector [R]: 86 k parameters, 0.68 GMAC/s, asymmetric 85 and 341 ms windows. At 50 ms it stays within -1.27 to +0.60 F1 points of its own 160 ms output. New notes are the weak spot: on one test set it catches 38.4% of frames in their first 20 ms (9.8% without look-ahead).

**Resolution needed [D].** Share of non-shared partials (first ten harmonics per note) lying at least two Hann bins (2/T) from the partials of other notes:

| Window T (ms) | 10 | 23 | 50 | 85 | 186 | 341 |
|---|---|---|---|---|---|---|
| Power chord E2-B2-E3 | 15% | 15% | 100% | 100% | 100% | 100% |
| Open E major | 8% | 23% | 62% | 73% | 81% | 85% |
| C4-E4-G4 | 8% | 46% | 75% | 75% | 92% | 100% |

**Realistic [D].** Below 10 ms: broad bands and transient/tonal only, steered by past audio. At 20-50 ms: rough stems and the fundamentals of wide intervals (E2-B2 needs 49 ms, E2-A2 72 ms). Offline: most partials.

**Leakage target.** [Spicetone](https://cdn.shopify.com/s/files/1/0253/7907/files/Polyphonic_Distortion_with_Multichannel_Guitar_Pickups_9f462fe3-34e9-439c-bd50-9bbf23eb3abd.pdf) wants crosstalk at -20 dB or better and measured pickups near -30 dB [R]. For two streams with leakage e and a weak curve, second-order IM scales as 2e(1-e) and 2f1-f2 as e(1-e) [D]: -20 dB leakage gives -15 and -21 dB, -30 dB gives -24 and -30 dB.

## 4. Data

| Set | Content | Format | Licence |
|---|---|---|---|
| [GuitarSet](https://zenodo.org/records/3371780) [R] | Acoustic guitar, six channels raw and debleeded, plus mic; [6 players, about 3 h](https://robotics.ntua.gr/wp-content/uploads/sites/2/2025_Bastas_Deep-Guitar-StringSeparation-TablatureTranscription_TASLP_final.pdf); 8.2 GB | 44.1 kHz | CC BY 4.0 |
| [EGDB](https://arxiv.org/pdf/2202.09907) [R] | Electric, hex pickup, 240 tabs, 118 min; the DI is the sum of six outputs | 44.1 kHz in their training | Not found, nor whether the six channels are released |
| [GIHME](https://orbi.umons.ac.be/bitstream/20.500.12907/43013/1/2022-GIHME-SMC.pdf) [R] | 10 h, clean and processed hex signals, overdrive included | 44.1 kHz, 16 bit | [Repository still says "soon"](https://github.com/numediart/GIHME) |
| [Guitar-TECHS](https://zenodo.org/records/14963133) [R] | Electric DI, amp, mics; per-string MIDI, no per-string audio stated; 4.1 GB | Not stated | CC BY 4.0 |
| [Slakh2100-redux](https://zenodo.org/records/4599666) [R] | 2,100 synthetic mixes, 145 h, 104.3 GB | 44.1 kHz, 16-bit FLAC | CC BY 4.0 |
| [MUSDB18 / HQ](https://sigsep.github.io/datasets/musdb.html) [R] | 150 songs, about 10 h, 4 stems | MUSDB18: AAC 256 kbps, **limited to 16 kHz**; HQ: WAV, up to 22 kHz | Academic use only |
| [MoisesDB](https://github.com/moises-ai/moises-db) [S] | 240 songs, finer stems | 44.1 kHz in the loader | Non-commercial; sources disagree on the exact text |

Synthetic data alone is weak: tablatures rendered from a GuitarSet note bank gave [0.74 dB SDR, 2.46 dB with a second synthetic set, against 5.75 dB on real recordings](https://robotics.ntua.gr/wp-content/uploads/sites/2/2025_Bastas_Deep-Guitar-StringSeparation-TablatureTranscription_TASLP_final.pdf) [R]. Non-commercial sets are a licence risk for weights shipped in an open-source plug-in [D].

## 5. Mathematical neighbours

- **Radio frequency planning.** Golomb rulers give channel sets free of third-order IM ([excerpt](https://en.wikipedia.org/wiki/Golomb_ruler) [S]). [Disjoint Golomb rulers](https://arxiv.org/html/2409.14409v1), first studied for mobile radio, split channels into several such sets [R]: our problem in discrete form. Harmonic partials are evenly spaced, the opposite case, so where a product lands matters more than whether it exists [D].
- **Max-k-cut.** [ROS](https://arxiv.org/html/2412.05146v2) relaxes each node to a point on the probability simplex, the same form as our masks; the relaxation always has an integer optimum, and sampling keeps the expected value [R].
- **Closed-form spectra.** [Bussgang](https://arxiv.org/pdf/2005.01597): output = scaled input + uncorrelated distortion; the theorem needs Gaussian input, the split itself does not [R]. [Zhou & Raich 2004](https://doaj.org/article/1995c7484dda4e6097a5092785fab12f) give the output spectrum for any polynomial order, Gaussian input [S]. I did not open a source for the Mehler/Hermite form.
- **Learning without stems.** Mixture-invariant pre-training, followed by supervised fine-tuning, raised music separation from [9.58 to 9.90 dB](https://arxiv.org/html/2505.07631v1) [R].

## 6. Consequences for the design [D]

1. **The naive loss has a trivial optimum.** Equal masks (K = 2) cut every second-order product by 6 dB and every third-order one by 12 dB, harmonics included. Score IM relative to harmonics, at matched loudness. By the same sum, an undecided network fails gently: with slow masks it only lowers the drive.
2. **Pairs are not enough.** f1+f2-f3 needs three partials in one stream: penalise the sum over streams of m1·m2·m3, not only graph edges.
3. **Exact targets exist without real stems.** For any two recordings, f(a+b) - f(a) - f(b) is exactly what they create together.
4. **Weight by beating and brightness**, not by IM energy; expose an IM amount control.
5. **Compensate drive per stream**: each is quieter than the mix.
6. **First test, no network:** on GuitarSet, blind-compare f(sum), the sum of f(string), comb filters and the present crossover. If the second is not preferred, stop.
