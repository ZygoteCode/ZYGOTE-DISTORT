# ZYGOTE DISTORT — Diario di sviluppo

Registro cronologico delle decisioni tecniche, dei risultati misurati e dei problemi incontrati.
Ogni numero riportato qui proviene da un test o da una misura ripetibile del repository.

## 2026-12-20 — Avvio del progetto

- Progetto separato da ZYGOTE COMP (stessa toolchain e stesso stile grafico, nessun file
  condiviso): cartella `Desktop\Developing\ZYGOTE-DISTORT`, repository pubblico
  `ZygoteCode/ZYGOTE-DISTORT`, licenza AGPL-3.0 (JUCE usato con l'opzione AGPLv3, come per COMP).
- Toolchain: JUCE 9.0.7, Catch2 3.16.1, Visual Studio 2026 (MSVC 14.52) con CMake 4.3 e Ninja
  inclusi in VS, C++20, runtime statico.
- Ricerca agentica avviata su sei filoni (note in `docs/research/research_notes/`).

### Fondamenta DSP (M2/M3, prima versione)

- **Curve** (`Source/DSP/Nonlinear/Shapers.h`): 16 funzioni di trasferimento senza memoria, tutte
  con f(0)=0, f'(0)=1 (tranne i raddrizzatori) e antiderivata in forma chiusa. Test numerico:
  F' = f e f' analitica entro 1e-6 / 1e-5 su 400 punti casuali per curva.
- **Motore HGE** (`HarmonicShaper.h`): scomposizione f_b(v) = s·v + e(v) + o(v) attorno al punto di
  lavoro b, con guadagni separati per residuo pari e dispari. Misurato: con guadagno pari = 0 le
  armoniche pari scendono sotto −200 dB anche su curve asimmetriche; con guadagno dispari = 0 le
  dispari sotto −200 dB.
- **ADAA**: media del residuo su due intervalli consecutivi (centrata esattamente un campione
  indietro) con parte lineare ritardata di un campione → latenza intera, parte lineare a modulo
  piatto. Misura (hard clip, drive ×8, tono a ~5 kHz, 48 kHz): componenti inarmoniche
  −14.9 dB → −37.7 dB a 1x; −32.0 dB → −42.3 dB a 2x.
- **Oversampling** (`Oversampler.h`): cascata di filtri half-band Kaiser polifase, 1x–32x, qualità
  High (primo stadio 129 prese, 100 dB) e Low Latency (49 prese, 70 dB). Lunghezze scelte perché la
  latenza totale sia un numero intero di campioni (High: 64/72/75/76/77 campioni a 2x/4x/8x/16x/32x).
  Misure: reiezione immagini e alias a 2x −122.5 dB; null test fino a 20 kHz tra −89 e −104 dB per
  2x–32x; risposta all'impulso simmetrica (fase lineare); uscita indipendente dalla suddivisione in
  blocchi.

### Quattro motori e motore ZHIA (M4–M9, prima versione)

- **Telaio comune dei moduli** (`ModuleBase`): guadagno d'ingresso → filtri lineari a fs →
  oversampling → core non lineare → ritardo di riempimento → decimazione → filtri lineari → mix con
  l'ingresso allineato. Ogni modulo ha una profondità massima del core K (Distortion 4, Driver 5,
  Exciter 2, Saturator 3) e latenza intera L = L_os(F) + ceil(K/F), indipendente dall'algoritmo scelto.
- **Riferimento lineare ("gemello")**: ogni modulo applica a un secondo segnale la propria risposta
  lineare a piccolo segnale; d = y − r isola ciò che la non linearità aggiunge. Problema trovato
  con i test: con filtri interni al core (cascate, enfasi, split, Driver) il gemello a fs non
  coincide con il percorso reale a F·fs (null da −69 dB a 59 Hz fino a 0 dB a 11.7 kHz, causa: le
  risposte TPT alla stessa frequenza di taglio divergono verso la Nyquist di base). Soluzione:
  per quei core il gemello passa per lo stesso oversampling (`twinOversampled`). Misura dopo la
  correzione: null < −60 dB per tutte le curve a piccolo segnale (−50 dB per il Driver, soglia del test).
- **Distortion**: 24 algoritmi; **Saturator**: 13 tipi (Transformer a flusso: THD a 50 Hz +0.66 dB
  contro −52.5 dB a 2 kHz con drive +18 dB — le basse saturano per prime come previsto);
  **Driver**: 9 modi, 1–4 stadi con filtri interstadio, sag, compressione, tone stack, load;
  **Exciter**: 8 modi, generazione sulla banda laterale con rimozione della componente proporzionale
  al segnale (la fondamentale non cambia: −0.002 dB; H2 −36 dB, H3 −17 dB su tono a 2 kHz in Presence).
- **Motore ZHIA**: routing seriale/parallelo/a due corsie, multibanda 1–8 bande LR4/LR8 compensate
  (ricostruzione piatta entro 6e-7 dB su 20 Hz–20 kHz), EQ pre/post, EQ delle armoniche, Mid/Side,
  budget armonico (budget −30 dB su hard clip +30 dB: −30.8 dB misurati, riduzione 21.5 dB; in
  Manual nessuna azione automatica), gestione conflitti per regione, transient integrity, auto-gain
  BS.1770 (scarto finale 0.001 LU su rumore a 30 s), monitor Delta e Harmonics (null −154 dB).
- **Invarianza ai blocchi**: due difetti trovati dai test (lavoro di controllo per chiamata invece
  che per segmento di 32 campioni: aggiornamento dell'auto-gain e snapshot dell'exciter) e corretti;
  ora l'uscita con blocchi da 1, 32, 512 e casuali è identica bit per bit.
- Suite: 32 casi di test, 1 452 592 asserzioni, tutte superate.

## 2026-12-20 — Plugin, GUI, strumenti (M1, M10, prima versione)

- **ParamTable**: ~250 parametri con ID stabili; nomi host resi unici (il test d'integrazione ha
  trovato tre parametri "Bias", tre "Density" ecc.: ora "Saturator Bias" ecc.; l'editor mostra la
  forma breve). Test unitario aggiunto sull'unicità dei nomi.
- **Processore JUCE**: lettura parametri da atomici in cache, routing (ordine e corsie) come stato del
  ValueTree salvato con sessione, preset e slot A/B; meter lock-free; tap mono in ring SPSC; latenza
  pubblicata dal thread audio e comunicata all'host dal message thread.
- **HVE in background** (`HarmonicAnalyzer`): toni coerenti attraverso una copia del motore (FFT
  16384): H2-H10, THD, inarmonico, IMD 60 Hz + 7 kHz, alias con tono a 5 kHz. Mai sul percorso audio.
- **Editor** nello stile ZYGOTE COMP (stessa palette, look-and-feel, barra preset, meter), pagine
  generate dalla tabella parametri con attenuazione dei controlli non usati dal tipo corrente.
- **Difetto trovato con lo snapshot della GUI — budget armonico**: con Driver Warm a 2 stadi il
  budget saliva a 24 dB di riduzione (massimo) ma il generato restava a −18.7 dB (budget −24).
  Indagine: il gemello era corretto (Crunch a −12 dB di drive: −115 dB); la causa è fisica: la curva
  u/(1+u) ha curvatura all'origine (H2 proporzionale al livello) e con 2 stadi il drive per stadio è
  g^(1/2), quindi −24 dB di drive tolgono solo ~12 dB per stadio. Soluzione: il budget agisce prima
  sul drive e poi, per l'eccesso residuo, sulle sole componenti generate (trim, attacco 10 ms,
  rilascio 150 ms). Misura: −30.1 dB con budget −30 (drive −24 dB, trim −15.2 dB). Test aggiunto.
- **Meter di attività dei moduli**: confrontava l'uscita ritardata con l'ingresso non allineato su
  32 campioni (fluttuazioni di ±10 dB sui transienti); ora usa l'ingresso allineato e una media di 300 ms.
- **Spettro**: curva "a gradini" a bassa frequenza (massimo su finestre di 1/12 d'ottava); ora
  interpolazione sotto un bin per pixel e massimo sul solo intervallo del pixel sopra.
- **Render offline**: loudness integrata BS.1770-4 (gating −70 LUFS / −10 LU), picchi, `--setfile`.
- Suite: 50 test (DSP + integrazione plugin + hosting del bundle VST3 compilato), tutti superati.

## 2026-12-20 — Verifica delle misure: algoritmi non distinti, metriche, ceiling

L'harness di misura (`scripts/measure.py`) e l'analisi dei preset calibrati hanno trovato difetti
reali, corretti prima della release:

- **Exciter**: Air, Presence, Detail e Mastering producevano numeri identici; la banda dipendeva solo
  dai parametri assoluti condivisi (Lower/Upper/Focus, default 1.5-16 kHz), e Body con Lower 1.5 kHz
  non agiva sul corpo. Ora ogni modo ha banda, fuoco e carattere propri (Air 6-20 kHz, Presence
  1.5-6 kHz, Body 120-700 Hz, Detail 3-12 kHz, Vocal Clarity 1-5 kHz, Transient 2-12 kHz, Low-End
  Harmonics < 120 Hz, Mastering 2-16 kHz); i parametri diventano relativi (Focus Shift in ottave,
  Band Width). Misura: tono a 300 Hz, Body −18 dB contro Presence −88 dB.
- **Tipi uguali con i parametri di default**: Dynamic e Spectral coincidevano con il knee clip
  (dynamics 0, enfasi 0), Rectifier con Half-Wave, Saturator Multi-Stage con Soft (1 stadio con
  density 0), Chebyshev con Hard Clip nei default della struct (armoniche a 0), Quantization con Bit
  Reduction (solo ADAA diverso, −58 dB). Ora ognuno ha un comportamento proprio (vedi
  `DSP_MATHEMATICS.md` 6). Nuovo test: tutte le coppie di algoritmi di ogni motore differiscono di
  più di −50 dB su materiale misto (418 confronti).
- **Metrica dell'aliasing**: il plateau a −37 dB da 4x a 32x non era aliasing della curva ma la
  banda di transizione dei filtri half-band attorno a Nyquist (H5 = 25 kHz di un tono a 5 kHz si
  ripiega a 23 kHz). Le tabelle riportano ora l'inarmonico sotto 20 kHz e, per trasparenza, a banda
  piena; l'analizzatore del plugin usa la banda udibile.
- **Raddrizzatore a onda intera** senza fondamentale: i rapporti esplodevano (226 dB); ora "n/a".
- **Rapporto del generato**: con riferimento lineare nullo (ring modulation al 100 %, raddrizzatori)
  il meter mostrava −120 dB; ora +60 dB (limite). Nel render offline il rapporto è integrato su
  tutto il file e su tutti i canali (prima: ultimo blocco, tap mono che perdeva il Side).
- **Soft ceiling**: overshoot fino a +1.6 dB con ADAA su fronti ripidi; ora clamp di sicurezza al
  valore del ceiling (test dedicato).

## 2026-12-21 — v0.2.0

Correzioni (stato preset/undo/A-B-C, misura del generato, spettro stereo), engine v2 (gruppi di
oversampling condivisi, OS per banda e per algoritmo, salto di gruppi e bande inattivi, crossfade tra
grafi), routing (Send/Return, feedback, stereo per banda, Harmonics e Low Preserve per modulo),
oversampling SIMD (SSE2/AVX2, 4–6x più veloce) con qualità Minimum Phase e Ultra, crossover Butterworth e a
fase lineare, EQ grafica e dinamica, FFT Spectral, Chebyshev Level Lock, Tape Hysteresis con wow/flutter,
Triode WDF, cabinet, side-chain, modulazione, nuova interfaccia (spettro con strumenti e maniglie,
drag & drop, mappa armonica, cronologia, suggerimenti, browser, scala, accessibilità), 18 preset nuovi.
Preset Air verificati su registrazioni reali (VocalSet, copia locale): prima +0.1 dB sopra 9 kHz,
ora circa +1.8 dB. Tutti i test passano; misure in MEASUREMENTS.md.

## 2026-12-22 — v0.3.0

Modelli fisici risolti per campione:
- Distortion: diodi e op-amp in WDF, fuzz a due transistor;
- Driver: finale push-pull con reazione negativa e sag;
- Saturator: trasformatore con isteresi.

ZHIA percettivo:
- modello di mascheramento (Bark, spreading, tonalità, soglia in quiete, mascheramento in avanti);
- riconoscimento della sorgente: regressione logistica su 21 caratteristiche, addestrata sulle anteprime
  MUSDB18 e su voci asciutte (copie locali, non nel repository), 90.8 % e 89.9 % su materiale escluso.

Modulazione:
- matrice di 8 slot su 211 parametri, due LFO a tempo, sequencer di 16 passi, sorgenti MIDI;
- morph A-B-C dagli slot di confronto.

Prestazioni e latenza:
- bande su worker con uscita identica al bit;
- crossover lineare a bassa latenza, qualità massima offline;
- ADAA del secondo ordine;
- tap di analisi in sola lettura, true peak, LUFS-I, oscilloscopio e curva di trasferimento;
- modalità Semplice/Avanzata e guida.

Ultimi pezzi:
- **Zero Latency**: shaper con parte lineare istantanea, profondità zero nei moduli, filtri a fase
  minima non compensati, soffitto e cabinet senza ritardo (testa diretta di 32 coefficienti più coda
  partizionata). Il test confronta il picco della correlazione con la modalità standard: si sposta
  esattamente della latenza.
- **Tetto dell'oversampling** a 1.536 MHz di elaborazione: a 192 kHz un 32x costava 155 % di un core
  per nulla di udibile.

Confronto:
- `zdist_host_render` e `blind_test_kit.py`: drive calibrato sul livello non lineare, loudness BS.1770,
  player MUSHRA, ritardo vero di ogni concorrente;
- nelle prove locali uno stile di un concorrente aggiunge rumore indipendente dal segnale e non si
  calibra: sostituito con uno stile vicino.

Verifiche:
- regressione dei 278 preset della v0.2.0: nulli −338 dB, stessa latenza;
- 17 preset nuovi.

Non fatto:
- SIMD nei nuclei dei moduli su più bande: l'obiettivo, cioè non superare un core, è raggiunto con i
  thread;
- sessioni d'ascolto: il kit è pronto, l'ascolto spetta a persone.

Rilascio 0.3.0, ultime correzioni:
- **Thread dei worker.** Con la macchina carica di altre sessioni l'attesa solo attiva dei worker
  costava il 273-464 % di CPU totale per 8 bande, e il percorso critico non migliorava (80-104 % contro
  121 %). Ora l'attesa attiva dura circa 20 µs, poi i worker dormono sulla parola dei lavori. È stata
  aggiunta una pausa automatica se il chiamante continua ad aspettarli più di quanto lavora. Risultato:
  44-48 % di percorso critico e circa 143 % di CPU in totale, con uscita sempre identica al bit (test
  ripetuti).
- **Solutori dei circuiti.** Un difetto latente: alla radice il passo di Newton può arrotondarsi a zero
  e cadere su un estremo dell'intervallo. La bisezione allora allontanava l'iterata, con rischio di un
  campione sbagliato e iterazioni sprecate. Ora la convergenza si controlla prima dell'intervallo.

## 2026-12-26 — Studio sulle reti neurali

Richiesta del committente: capire dove l'intelligenza artificiale alza davvero la qualità, senza implementare né addestrare.
Quattro ricerche in rete (circuiti neurali, intermodulazione, assistenti, training veloce) e i calcoli su carta sono in
`NEURAL_STUDY.md`, `NEURAL_MATHEMATICS.md` e nelle note di ricerca.

- Idea più forte: dividere le note in 2-3 flussi distorti separatamente, con la parte lineare intoccabile.
- Senza reti si possono già avere preset che si tarano sul materiale e un budget predittivo.
- Bocciata prima di addestrare la separazione degli strumenti di un mix in tempo reale: circa 1.5 dB di guadagno previsto.
- Tre prove numeriche locali sono state avviate per errore durante un training su questo PC e interrotte: nessun risultato.

## 2026-12-30 — v0.4.0: Clean Chords, ADAPT, LISTEN

Richiesta del committente: le tre idee promosse dallo studio, fatte al meglio, provate, pubblicate e installate, senza la minima
regressione. Le reti erano facoltative: nessuna delle tre ne ha avuto bisogno.

**Clean Chords, cosa è servito perché funzionasse.** Banco di prova: 16 accordi tenuti (sintetici e di strumenti veri), progressioni,
voci di un coro. Distorsione di riferimento a 12 dB di drive. Prodotti dissonanti: −13.0 dB senza, −24.0 dB con l'algoritmo, −28.7 dB con la
separazione perfetta.

- Un filtro stretto per parziale non basta: lascia passare le vicine. I risonatori con un errore di previsione comune no.
- Ogni parziale sulla serie di una nota appartiene a quella nota, anche se è più forte del previsto.
- Parziali quasi coincidenti di note diverse: lo spettro vede un picco solo, ma le note ne prevedono la posizione.
- Quinte divise per un pareggio fra due soluzioni: ora separarle ha un costo.
- Ai cambi di accordo la prima versione faceva peggio di prima. La "fiducia" (quota di segnale prevista) riporta alla distorsione di sempre
  dove il riconoscimento non è ancora arrivato.
- Nei primi istanti di un attacco le parziali alte sembrano note proprie: finché l'attacco non è passato non si divide nulla.

**ADAPT.** Tre rese del preset sul segnale dell'utente bastano quasi sempre. Dove il preset non può arrivare al suo obiettivo si dice, e non si
tocca nulla.

**LISTEN, difetti trovati provandolo.**
- Le misure dipendevano da ciò che lo stesso motore aveva misurato prima (guadagni ancora in movimento). Ora ogni misura parte da un motore a riposo.
- Il gusto imparato riordinava le proposte senza cambiarle. Ora sposta la quantità e la brillantezza cercate.
- La ricerca del drive saltava oltre il bersaglio, perché il livello udibile sale ripido uscendo dal mascheramento. Passi più corti: errore medio 0.5 dB.
- "Come questo disco": da sei materiali a sei gradi di distorsione risulta che la distorsione di un disco non si legge dal disco. Le proposte sono
  quattro quantità, dalla leggera alla pesante.

**Interfaccia.** Nella 0.3.0 il nome del preset spariva alla dimensione predefinita: l'header è stato rifatto. Via i 2080 parametri "MIDI CC" che
il wrapper VST3 mostrava all'host.

**Verifiche.** 149 test automatici. A funzioni spente: 278 preset con null −338 dB, i 17 preset della 0.3.0 e 64 impostazioni casuali
identici bit per bit fra i due VST3 completi. Trovati e corretti rileggendo il codice: chiudere la finestra con LISTEN aperto lasciava
suonare la proposta; una sessione di una versione precedente, caricata in un'istanza già in uso, non riportava i parametri nuovi al
valore iniziale; preparazione e allocazione delle copie potevano incrociarsi negli host che preparano su un altro thread.
