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
