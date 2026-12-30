# ZYGOTE DISTORT — Roadmap di sviluppo

Progetto: processore armonico unificato (Distortion, Driver, Exciter, Saturator) con architettura
condivisa **ZHIA** (ZYGOTE Harmonic Intelligence Architecture). Specifica di riferimento: il
"Master Engineering & Product Development Prompt" fornito dal committente (2026-12-20).

Regole di processo: ogni chunk di lavoro → commit + push su GitHub; ogni aggiornamento importante →
nuova versione e **release GitHub completa (non pre-release)** con changelog inglese, VST3 e
quanto serve; README inglese sempre aggiornato. Documentazione tecnica in italiano.

## Stato delle milestone

| Milestone | Contenuto | Stato |
|---|---|---|
| M0 | Audit repository, ricerca, gap analysis, architettura, piano test | **Fatto**: 6 note di ricerca e report di sintesi (235 fonti, `RESEARCH.md`) |
| M1 | Core: skeleton plugin, audio engine, parametri, real-time safety, bypass, I/O, metering | **Fatto**: processore JUCE, ~250 parametri dalla tabella, meter lock-free, bypass con latenza, test d'integrazione e hosting VST3 |
| M2 | Fondamenta non lineari: waveshaping, soft/hard clip, asimmetria, polinomi, analisi armonica, test | **Prima versione fatta**: 17 curve con antiderivata chiusa, motore HGE (scomposizione esatta pari/dispari, bias, compensazione drive), test armonici |
| M3 | Anti-aliasing: oversampling, filtri, ADAA, misure alias e CPU | **Prima versione fatta**: oversampling half-band polifase 1x–32x (due qualità, latenza intera), ADAA a box di due campioni con latenza intera; misure iniziali nei test |
| M4 | Distortion Engine | **Prima versione fatta e testata** |
| M5 | Saturator Engine | **Prima versione fatta e testata** |
| M6 | Driver Engine (multistadio) | **Prima versione fatta e testata** |
| M7 | Exciter Engine | **Prima versione fatta e testata** |
| M8 | ZHIA: integrazione (HAE, HBC, DHEE, SCM, TIE, HRE, HVE) | **Prima versione fatta**: riferimento lineare, budget, conflitti, transienti, ricostruzione, meter |
| M9 | Routing, multibanda, crossover, stereo, Mid/Side, EQ | **Prima versione fatta** (EQ grafico ed EQ dinamico rimandati) |
| M10 | GUI professionale (stile grafico ZYGOTE COMP) e visualizzatori | **Prima versione fatta**: spettro in/out/generato, misura armonica HVE, grafo di routing, stato ZHIA, letture, pagine generate |
| M11 | Preset (obiettivo 250+) | **Fatto**: 260 preset in 10 categorie con metadati, calibrati in loudness (entro 0.25 LU) su materiale sintetico di riferimento, test di caricamento e livello |
| M12 | Validazione e release | **v0.1.0**: 51 test automatici (DSP, integrazione, hosting VST3 reale), misure (`MEASUREMENTS.md`), pacchetto e release completa. Da fare: pluginval, test in DAW, test d'ascolto |

## Piano di release

- **v0.1.0** (prima release completa): quattro motori funzionanti e misurati, ZHIA di base,
  routing seriale/parallelo/split, multibanda, EQ pre/post, stereo/M-S, confronto a livello
  compensato, GUI nello stile ZYGOTE COMP, libreria preset, test automatici, pacchetto VST3.
- Versioni successive: EQ grafico 10/15/31 bande ed EQ dinamico, Harmonic Map, A/B/C, feedback di
  routing, filtri di oversampling a fase minima, ulteriori algoritmi, test d'ascolto.

## Studio reti neurali (2026-12-26, solo carta)

`NEURAL_STUDY.md` (idee, giudizi, cancelli prima del training) e `NEURAL_MATHEMATICS.md` (calcoli). Niente è implementato e nessun
training parte senza ordine del committente. Ordine proposto: ascolto alla cieca del tetto per gli accordi, ADAPT e ZHIA predittivo
(senza reti), assistente LISTEN, accordi puliti, lettore `.nam`, ampli completi.

**Esito (v0.4.0, 2026-12-30).** ADAPT, LISTEN e gli accordi puliti sono nel plugin, senza reti e senza training. Restano
aperti, su ordine del committente: lettore `.nam`, ampli completi, budget predittivo di ZHIA.

## Criteri di accettazione (estratto dalla specifica, sezione 19)

Nessun modulo è "completo" se non funziona da solo e in combinazione, se l'oversampling è solo
nominale, se l'ADAA non è validato, se i controlli non agiscono sul DSP, se i preset non sono
verificati, se la GUI mostra dati non corrispondenti all'audio, se il callback alloca memoria,
se produce NaN/Inf o click, se la compensazione di livello è ingannevole, se i test non sono
ripetibili o se la documentazione non descrive gli algoritmi.
