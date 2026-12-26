# Assistant, critic and preference learning for a distortion plugin

Web research, 2026-12-26. No measurements.

**Labels.** [R] read in the source. [A] only its abstract or record page read. [S] seen only in a search excerpt. [C] our arithmetic. [I] our inference. Distortion metrics already covered in `../Elaborazione armonica e distorsione digitale/psychoacoustics_distortion.md` (DS, GedLee, HAAQI) are not repeated.

## 1. Products

| Product | What it does for saturation |
|---|---|
| Neutron 5 | One analysis, one starting point. Its Saturation panel moves four Exciter controls (Drive, Classic/Trash mode, XY pad, Tone), the same on all three bands. Targets are tonal curves for the Sculptor module. How Drive is chosen is not documented; no alternatives or taste learning described. [R] [manual](https://docs.native-instruments.com/pdf-guides/neutron/Neutron_Manual.pdf) |
| Trash (2024) | No assistant: random draws of distortion types, impulse responses and presets. [R] [manual](https://docs.native-instruments.com/pdf-guides/trash/Trash_Manual.pdf) |
| Plasma | An adaptive saturator, not an adviser: the level in each spectral bin decides whether it is boosted into a tube stage, following a tuning profile the user picks. [R] [manual](https://docs.native-instruments.com/pdf-guides/plasma/Plasma_Manual.pdf) |
| Ozone 12 | Genre target, loudness target, modules can be excluded, gain-matched comparison. The guide does not mention the Exciter or several alternatives. [R] [guide](https://www.izotope.com/en/learn/how-to-use-master-assistant-in-ozone.html) |
| sonible smart:chain (2026) | One analysis sets every module, saturation included. [R] [review](https://blog.dubspot.com/sonible-smart-chain-2026) What it learns for saturation is unknown (manual not accessible). |
| Nectar 4 | A review links the assistant's Intensity to the compressor threshold; nothing found on Saturation. [S] [SOS](https://soundonsound.com/reviews/izotope-nectar-4-advanced) |
| Baby Audio TAIP | The network models the tape sound; nothing suggests it chooses settings. [S] [MusicTech](https://www.musictech.com/reviews/plug-ins/baby-audio-taip-review/) |

**User criticism**
- Ozone 12, June 2026: of six users on one page, three see much the same EQ suggestion every time and two find the result too bright. Several keep it as a second opinion. [R] [KVR](https://www.kvraudio.com/forum/viewtopic.php?p=9255439)
- Ozone 10, 2023: the thread opener says it loads many spectral modules even on good mixes. Others accept it as a starting point. [R] [KVR](https://www.kvraudio.com/forum/viewtopic.php?p=8744333)
- Neutron: it adds exciter and highs to material that already has too many. [S] [KVR thread](https://www.kvraudio.com/forum/viewtopic.php?p=6584935)

## 2. Automatic effect control

| Work | Controls | Result |
|---|---|---|
| [DeepAFx-ST](https://ar5iv.labs.arxiv.org/html/2207.08759) | EQ, compressor | No distortion, no listening test [R] |
| [Diff-MST](https://arxiv.org/html/2407.08889v1) | Mixing console | No saturation, no listening test [R] |
| [ST-ITO](https://arxiv.org/html/2410.21233v1) | 73 or 36, distortion included | About 1 min, against 1 s for direct prediction. 23 listeners: better on 3 of 10 cases, unclear on the rest. Authors: does not work well for guitar tone matching [R] |
| [ST-ITO with a prior](https://arxiv.org/html/2505.11315v2) | 130, no distortion | A Gaussian prior from 365 presets cuts parameter error from 7.76 to 5.17. Best mean in the listening test, not significant (p = .117, 16 listeners) [R] |
| [Text2FX](https://arxiv.org/html/2409.18847v2) | EQ 18, reverb 23 | One result judged positive in 45–53 % of cases (random settings 22–49 %); at least one of two in 67–74 % [R] |
| [FxSearcher](https://arxiv.org/html/2511.14138) | 26, distortion included | MOS 3.48 (speech) and 3.46 (instruments), against 2.28 and 3.19 for Text2FX; 16 raters. Without a prompt that penalises harsh, distorted sound: 3.47 → 2.99 overall [R] |

**Recognising distortion**
- Among 13 overdrive, distortion and fuzz plugins: type accuracy above 80 %, mean parameter error below 0.05 (0–1 scale) in most cases. [A] [Comunità et al.](https://arxiv.org/abs/2012.03216)
- A 113k-parameter encoder plus a small classifier identifies guitar effects at 87.9 %; the encoder never saw that data set. [R] [Open-Amp](https://ar5iv.labs.arxiv.org/html/2411.14972)
- Drive estimated from audio: ρ = 0.944 with a dedicated encoder, 0.852 with CLAP. [R] [ST-ITO](https://arxiv.org/html/2410.21233v1)
- Unknown distortion without paired recordings: a diffusion method stays stable with 18 s of audio; an adversarial one does better on heavy distortion. No listening test. [R] [DAFx25](https://arxiv.org/html/2504.04751v2)

**Effect versus content.** Finding the same effect chain on different music, top-1: Fx-Encoder++ 19.4 % (MUSDB18 mixtures) and 5.6 % (MedleyDB); CLAP 1.6 % and 0.8 %. [R] [Fx-Encoder++](https://arxiv.org/html/2507.02273v1) Embeddings recognise a guitar pedal well, but separate effect from content poorly on full mixes. [I]

**Search or direct prediction?**
- Effects: modest advantage for search (above).
- Synthesizers: clear. Search on a learned objective beat a direct-prediction network in 85 % of in-domain trials (18 listeners). [R] [Synth-JEPA](https://arxiv.org/pdf/2609.31024)
- The objective matters more than the renderer. With 2,048 renders each, in-domain spectral error was 15.86 with a log-mel distance and 9.48 with a learned one; direct prediction, without renders, reached 12.75. [R] same paper

## 3. Learning taste from comparisons

| Study | Dimensions | Answers | People | Benefit |
|---|---|---|---|---|
| [Nielsen 2015](https://api.openalex.org/works/doi:10.1109%2FTASLP.2014.2377581) | Up to 4 | 10–20 pairs, 5–10 min | 10 | Significantly preferred to the initial fitting [A] |
| [Widex, lab 2019](https://doi.org/10.1177/2331216519847413) | 3 | 20 graded pairs | 20 | Quality 66.5 against 60.0 for the automatic setting (0–100). Comfort and clarity: no overall effect. Two people rated it much lower [R] |
| [Widex, field 2021](https://doi.org/10.1055/s-0041-1735135) | 3 (2,197 settings) | At most 24, often fewer | 53 users | Over 70 % report an improvement somewhere. Early test: 8 of 10 preferred the result, 2 never converged [R] |
| [Sabin 2011](https://users.cs.northwestern.edu/~zra446/doc/Sabin-Rafii-Pardo%20-%20Weighting-Function%96Based%20Rapid%20Mapping%20of%20Descriptors%20to%20Audio%20Processing%20Parameters%20-%20JAES%202011.pdf) | 40-band EQ curve | 10–30 ratings | 19 | Predicts ratings (r = 0.67) about as well as listeners repeat themselves (0.69) [R] |
| [OracleBO 2023](https://rrajalaxmi.web.illinois.edu/papers/OracleBO_ML4A.pdf) | Hearing filter | 30 queries | 3 | +3.3 points of 10, on artificially degraded audio [R] |
| [Koyama 2020](https://arxiv.org/pdf/2005.04107) | 12 (photos) | 5.4 gallery steps, about 15 s each | 6 | Five of six satisfied within 15 steps. Authors: galleries may not suit sound design [R] |
| [PBO 2017](https://ar5iv.labs.arxiv.org/html/1704.03651) | 1–2 | Up to 200 simulated duels | – | The model doubles the search dimension [R] |

- Graded answers ("much better") carry more information than a forced choice. [R] [Widex 2021](https://doi.org/10.1055/s-0041-1735135)
- Widex later added a shortcut: one choice between two settings taken from clusters of other users' results. [R] same source. Good starting points can therefore come from a table, not only from a network. [I]

The two Widex articles were read through PubMed.

## 4. The critic

| Measure | Agreement with listeners |
|---|---|
| Linear and nonlinear models kept separate, then 0.3 × linear + 0.7 × nonlinear | r = 0.95 music, 0.89 speech; with real transducers 0.90 and 0.85 [R] [Moore 2020](https://www.jstage.jst.go.jp/article/ast/41/1/41_E19240/_pdf) |
| Rnonlin alone | r = 0.98, speech and music [R] same source |
| Roughness, Vassilakis model (log) | r = 0.82, same pitch 0.87; 40 instrument tones, 31 raters [R] [Vienna 2025](https://homepage.univie.ac.at/christoph.reuter/unterwegs/DAGA2025_Czedik-Eysenberg_Reuter_PAPER.pdf) |
| CLAP similarity to "rough" | r = −0.07 to 0.23 [R] same study |
| AudioCommons roughness | 0.56 across sources, 0.83 on guitar [R] [D5.7](https://audiocommons.github.io/assets/files/AC-WP5-Surrey-D5.7%20Evaluation%20report%20on%20the%20second%20prototypes%20of%20the%20timbral%20characterisation%20tools.pdf) |
| AudioCommons sharpness, warmth, hardness | 0.78; 0.79 (training data only); 0.76, on guitar 0.67 [R] same report |
| Roughness of DS-1 guitar chords | Goes with negative emotion; 20 sounds, 8 listeners [A] [CMMR 2025](https://zenodo.org/records/17497962) |

- The AudioCommons models are open Python (Apache-2.0), no longer maintained. [R] [repository](https://github.com/AudioCommons/timbral_models)
- Their brightness model failed on a voice with high-frequency distortion that, the authors think, listeners ignored. [R] D5.7. Masking should come first. [I]
- **Main caveat.** Moore's listeners rated loss of quality against a clean original. In creative distortion zero is not the goal, so these measures are coordinates (how much, what kind), not a score to minimise. The direction must come from taste. [I]
- No published correlation was found for the partial loudness of the generated part in saturation.

**Public human data on distortion**

| Data | Size | Licence |
|---|---|---|
| SAFE | 734 distortion samples out of 40,411 in the combined study; top terms crunch 27, warm 26, fuzz 17. Agreement on distortion terms is very low. [R] [Moffat 2022](https://plymsea.ac.uk/9746/1/21823.pdf) | Described as openly available [R]; no data licence found. Plugin code includes a GPLv3 file [R] [repository](https://github.com/semanticaudio/SAFE) |
| Does it Chug? | 960 guitar clips (12 takes × 80 amp presets), 110 adjectives, 2,038 annotations from 38 people, partly pairwise [R] [paper](https://arxiv.org/pdf/2412.11769) | Not stated; the repository holds no data [R] [repository](https://github.com/PratikStar/doesitchug) |
| AudioCommons ratings | 102–218 sounds per attribute, not about distortion [R] D5.7 | The cited record is a 56 kB Apache-2.0 code archive [A] [Zenodo](https://zenodo.org/records/1697212) |

None contains preference ratings of saturation. [I]

## 5. Search cost

| Search | Dimensions | Evaluations |
|---|---|---|
| Bayesian ([FxSearcher](https://arxiv.org/html/2511.14138)) | 26 | At most 100, about 72 s [R] |
| CMA-ES ([ST-ITO](https://arxiv.org/html/2410.21233v1)) | 36–73 | 64 × 25 = at most 1,600 [R][C] |
| Evolution plus gradient ([Synth-JEPA](https://arxiv.org/pdf/2609.31024)) | 139 | 2,048 [R] |
| CMA-ES on one synth sound ([Instrumental](https://arxiv.org/html/2603.15905)) | 28 | 90 % of the gain in the first 10,000; diverged at 29 [R] |

Bayesian optimisation is known to work poorly above about 20 dimensions. [R] [Koyama 2020](https://arxiv.org/pdf/2005.04107) No clean comparison at 5, 10 and 20 dimensions of audio effects was found.

**Applied to this engine** [C], from the 48 kHz column of `docs/MEASUREMENTS.md` §9 (taken on a busy machine). CPU time on one core for 8 s excerpts, critic excluded:

| Configuration | 100 renders | 1,600 renders |
|---|---|---|
| One module, one band | 1 min | 17 min |
| Four modules, one band | 3 min | 46 min |
| Four modules, eight bands | 19 min | 5 h |

So: search on 1–2 s passages at low oversampling, render 8 s only for finalists, and search 10–20 controls at a time after choosing the algorithm family. [I]

## 6. Consequences for the design [I]

- **Not described in any documentation read:** rendering candidates with the product's own engine on the user's audio, scoring the generated part separately, several alternatives, learning from A/B answers. Not new: starting points, targets, gain-matched comparison.
- **No network needed:** loudness matching, the linear/generated split, masking, roughness, sharpness, search, and a Gaussian-process preference model on few axes.
- **A network may help:** starting points (first compare with a table of presets per source) and, later, a learned objective if the hand-built critic fails listening tests.
- **Avoid:** CLAP as judge of harshness.
- **Taste:** 3–4 perceptual axes, graded answers, 10–20 comparisons spread over sessions. Always include the current setting, and stop if answers are inconsistent.
- **Expected benefit:** modest over a good start (Widex: +6.5 of 100).

## 7. Not verified

- AES pages (403): the original Rnonlin papers were not read; figures come from Moore's 2020 review.
- sonible manual (403), Plasma product page (429), Nectar manual not opened.
- EURASIP 2024 paper on blind extraction of guitar effects (503).
- SAFE project site (timeout): data licence and current size.
- Whether the synthesizer results transfer to effects.
