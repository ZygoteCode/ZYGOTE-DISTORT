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
| M0 | Audit repository, ricerca, gap analysis, architettura, piano test | Ricerca fatta: 6 note di ricerca (antialiasing, modelli non lineari, psicoacustica, concorrenti e lamentele, crossover/EQ/stereo/loudness, analisi e misure); report di sintesi in scrittura |
| M1 | Core: skeleton plugin, audio engine, parametri, real-time safety, bypass, I/O, metering | **Fatto**: processore JUCE, ~250 parametri dalla tabella, meter lock-free, bypass con latenza, test d'integrazione e hosting VST3 |
| M2 | Fondamenta non lineari: waveshaping, soft/hard clip, asimmetria, polinomi, analisi armonica, test | **Prima versione fatta**: 16 curve con antiderivata chiusa, motore HGE (scomposizione esatta pari/dispari, bias, compensazione drive), test armonici |
| M3 | Anti-aliasing: oversampling, filtri, ADAA, misure alias e CPU | **Prima versione fatta**: oversampling half-band polifase 1x–32x (due qualità, latenza intera), ADAA a box di due campioni con latenza intera; misure iniziali nei test |
| M4 | Distortion Engine | **Prima versione fatta e testata** |
| M5 | Saturator Engine | **Prima versione fatta e testata** |
| M6 | Driver Engine (multistadio) | **Prima versione fatta e testata** |
| M7 | Exciter Engine | **Prima versione fatta e testata** |
| M8 | ZHIA: integrazione (HAE, HBC, DHEE, SCM, TIE, HRE, HVE) | **Prima versione fatta**: riferimento lineare, budget, conflitti, transienti, ricostruzione, meter |
| M9 | Routing, multibanda, crossover, stereo, Mid/Side, EQ | **Prima versione fatta** (EQ grafico ed EQ dinamico rimandati) |
| M10 | GUI professionale (stile grafico ZYGOTE COMP) e visualizzatori | **Prima versione fatta**: spettro in/out/generato, misura armonica HVE, grafo di routing, stato ZHIA, letture, pagine generate |
| M11 | Preset (obiettivo 250+) | Da fare |
| M12 | Validazione e release | Da fare |

## Piano di release

- **v0.1.0** (prima release completa): quattro motori funzionanti e misurati, ZHIA di base,
  routing seriale/parallelo/split, multibanda, EQ pre/post, stereo/M-S, confronto a livello
  compensato, GUI nello stile ZYGOTE COMP, libreria preset, test automatici, pacchetto VST3.
- Versioni successive: EQ grafico 10/15/31 bande ed EQ dinamico, Harmonic Map, A/B/C, feedback di
  routing, filtri di oversampling a fase minima, ulteriori algoritmi, test d'ascolto.

## Criteri di accettazione (estratto dalla specifica, sezione 19)

Nessun modulo è "completo" se non funziona da solo e in combinazione, se l'oversampling è solo
nominale, se l'ADAA non è validato, se i controlli non agiscono sul DSP, se i preset non sono
verificati, se la GUI mostra dati non corrispondenti all'audio, se il callback alloca memoria,
se produce NaN/Inf o click, se la compensazione di livello è ingannevole, se i test non sono
ripetibili o se la documentazione non descrive gli algoritmi.
