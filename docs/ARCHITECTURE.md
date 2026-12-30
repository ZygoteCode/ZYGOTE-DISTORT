# ZYGOTE DISTORT — Architettura

Documento tecnico (italiano). Descrive come è costruito il plugin e perché. La matematica degli
algoritmi è in `DSP_MATHEMATICS.md`, il protocollo di misura in `MEASUREMENT_PROTOCOL.md`, i
risultati in `MEASUREMENTS.md`.

## 1. Strati

```
Source/
  DSP/            libreria C++20 indipendente da JUCE (target zdist_dsp)
    Core/         utilità numeriche, smoothing, delay, DC blocker, denormali
    Filters/      SVF TPT, Butterworth, tilt, Linkwitz-Riley, splitter multibanda, catena EQ
    Oversampling/ filtri half-band polifase, oversampler multistadio 1x-32x a latenza intera
    Nonlinear/    17 curve con antiderivata chiusa, HarmonicShaper (HGE)
    Modules/      ModuleBase + Distortion, Driver, Exciter, Saturator
    ZHIA/         K-weighting, loudness, transienti, descrittori, budget, conflitti
    Chords/       divisione degli accordi in flussi (Clean Chords): risonatori, note, gruppi
    Assist/       misure sul motore vero, ADAPT, LISTEN, modello del gusto
    Engine/       EngineParams, ParamTable, ZhiaEngine (intero percorso del segnale)
  Plugin/         processore JUCE, layout parametri, analizzatore armonico (HVE), cattura e assistente
  Presets/        PresetManager (JSON versionato, preset di fabbrica incorporati)
  UI/             tema, look-and-feel, controlli, meter, viste, barra preset (stile ZYGOTE COMP)
Tools/            zdist_render (render offline), zdist_assist (ADAPT e LISTEN su file), zdist_perf (CPU),
                  zdist_ui_snapshot (GUI -> PNG)
Tests/            Catch2: unit DSP, integrazione plugin, host VST3 reale
Presets/          Factory/ (JSON generati), Authoring/factory_presets.py (ricette e calibrazione)
scripts/          build.ps1, fetch_dependencies.ps1, measure.py, package_release.ps1
```

La libreria DSP non dipende da JUCE: gli stessi oggetti girano nel plugin, nei test, nel render
offline (usato dalla calibrazione dei preset e dall'harness di misura) e nel profiler. JUCE serve
solo per host, parametri, stato, GUI.

## 2. Percorso del segnale (ZhiaEngine)

```
in -> clamp/sanitize -> input gain -> dominio stereo (L/R o M/S) -> HAE (transienti, descrittori,
loudness in) -> pre-EQ -> split in 1-8 bande (LR4/LR8, compensazione all-pass)
   -> per banda: grafo dei moduli (seriale / parallelo / due corsie) + gemello lineare
   -> mix/gain/solo/mute/bypass di banda -> somma
-> post-EQ (su uscita e riferimento) -> componenti generate d = y - r
-> SCM (conflitti per regione) -> EQ armonico (tilt, low/high cut su d) -> low preserve
-> harmonics amount: out = r + H * d -> decodifica M/S -> dry/wet con dry allineato
-> monitor (Normal / Delta / Harmonics) -> auto gain (BS.1770) -> output gain -> soft ceiling
-> bypass (dry ritardato della latenza, crossfade 5 ms)
```

### 2.1 Il gemello lineare (riferimento r)

Ogni modulo calcola, accanto all'uscita non lineare y, un'uscita r del suo **modello lineare a
piccolo segnale**: stessi filtri prima e dopo la curva, stesso guadagno a piccolo segnale della
curva, stessi ritardi. Per costruzione `d = y - r` contiene solo ciò che la non linearità ha
generato (armoniche, intermodulazione, compressione), mentre la colorazione lineare (EQ, filtri)
resta in r. Questo permette di:

- misurare in tempo reale l'energia generata (meter GENERATED, budget HBC, conflitti SCM);
- ascoltare solo le componenti generate (monitor Harmonics) o scalarle (Harmonics 0-200 %);
- filtrare solo le componenti generate (EQ armonico, Low Preserve) senza toccare il segnale pulito.

Quando un modulo contiene filtri che lavorano alla frequenza sovracampionata (Driver, Multi-Stage,
enfasi/tilt, split dipendente dalla frequenza, Tape), il gemello passa per lo stesso oversampler
(`twinOversampled()` / `coreLinearSample()`): un filtro TPT a fs e lo stesso filtro a F·fs non
coincidono in alto, e senza questo accorgimento il null degradava fino a 0 dB a 11.7 kHz.

### 2.2 Latenza intera e allineamento

Tutti i percorsi hanno latenza **intera** e nota:

- oversampler: ogni stadio half-band contribuisce un numero intero di campioni base
  (High: 64/72/75/76/77 campioni a 2x/4x/8x/16x/32x);
- core: ADAA a box di due campioni centrato un campione indietro; la parte lineare è ritardata di
  esattamente un campione (modulo piatto);
- ogni modulo dichiara `L = L_os + ceil(K/F)` e aggiunge il ritardo di padding mancante;
- nel grafo, i moduli più veloci vengono ritardati per allinearsi ai più lenti (padding per corsia),
  il dry è ritardato della latenza totale.

Così mix parallelo, dry/wet, delta e bypass sono allineati al campione e la latenza riportata
all'host è esatta (verificata da test: impulso, null del bypass).

### 2.3 Indipendenza dalla dimensione del blocco

`process()` divide il blocco dell'host in sotto-blocchi di massimo 32 campioni allineati a un
contatore globale. Tutto il lavoro a frequenza di controllo (envelope di controllo, budget, auto
gain, conflitti, cambi strutturali) avviene solo ai confini dei segmenti. Risultato: l'uscita è
**bit-identica** per blocchi host di 1, 32, 333, 512 campioni o casuali (test dedicati).

### 2.4 Cambi strutturali

Abilitare/disabilitare moduli, cambiare topologia, ordine, corsie, oversampling, numero di bande o
modo stereo cambia la latenza e lo stato dei filtri. Questi cambi sono applicati tra un fade-out e
un fade-in di 5 ms ai confini di segmento; la nuova latenza viene pubblicata e il processore la
comunica all'host dal message thread.

## 3. Moduli

Ogni modulo deriva da `ModuleBase`, che gestisce input/drive/output/mix, oversampling, target di
canale (Both / Left-Mid / Right-Side), gemello lineare, bypass e latenza. Il modulo implementa solo
il `core` (alla frequenza sovracampionata) e il suo modello lineare.

| Modulo | Contenuto |
|---|---|
| Distortion | 24 algoritmi: clip morbido/duro/simmetrico/asimmetrico, ispirati a valvola/diodo/transistor, foldback, wavefold, raddrizzatori, polinomio, Chebyshev (H2-H6), sine shaper, quantizzazione, riduzione bit, riduzione sample rate, ring modulation, FM (ritardo modulato dal segnale), feedback stabile, multistadio, dinamico, spettrale |
| Driver | 9 modi (Clean ... Extreme), 1-4 stadi in cascata con accoppiamento passa-alto e banda interstadio, bias, sag ispirato all'alimentazione, compressione, carico d'uscita, tono/presenza |
| Exciter | 8 modi (Air, Presence, Body, Detail, Vocal Clarity, Transient, Low-End Harmonics, Mastering): generazione in banda, rimozione della fondamentale (proiezione ai minimi quadrati), eccitazione adattiva su sibilanti/densità/livello |
| Saturator | 13 famiglie (Tube, Tape, Transformer, Console, Diode, Transistor, Soft, Asymmetric, Dynamic, Frequency-Dependent, Multi-Stage, Harmonic, Parallel), bilanciamento pari/dispari esatto, rumore deterministico opzionale |

I nomi "Tube", "Tape", "Transformer" ecc. indicano comportamenti algoritmici ispirati a quelle
famiglie, non emulazioni di apparecchi specifici.

## 4. ZHIA

| Componente | Implementazione |
|---|---|
| HAE (analisi) | rivelatore di transienti (inviluppi veloce/lento), descrittori spettrali (centroide, flatness, flux), loudness BS.1770 in/out, crest factor, correlazione, DC |
| HGE (generazione) | `HarmonicShaper`: curva con scomposizione pari/dispari esatta attorno al punto di lavoro, bias pre-gain, compensazione del drive, ADAA |
| HBC (budget) | energia generata pesata (Flat / Presence / Harshness / Low End / Air) relativa al riferimento; se supera il budget abbassa il drive di tutti i moduli (controllo a frequenza di controllo, attacco/rilascio) |
| DHEE (evoluzione dinamica) | drive su attacco, sustain, passaggi deboli, guardia di picco; per modulo, a frequenza di controllo |
| SCM (conflitti) | splitter sottrattivo a 4 regioni (<250 Hz, 250-2k, 2-6k, >6k) applicato a d e r; eccesso per regione; Guard/Strict attenuano solo d nelle regioni oltre soglia |
| TIE (transienti) | Preserve/Balanced riducono il drive e mescolano il dry sui transienti; Punch/Aggressive/Destroy li spingono |
| HRE (ricostruzione) | out = r + H·d, low preserve, EQ armonico, dry/wet allineato, M/S |
| HVE (verifica) | meter in tempo reale + analizzatore armonico in background (toni coerenti attraverso una copia del motore: H2-H10, THD, inarmonico, IMD, alias) |

Modi di intelligenza: **Manual** (nessuna azione automatica), **Assisted** (solo misura e
report), **Adaptive**, **Conservative** (limiti -3 dB), **Creative** (limiti +6 dB). In Manual e
Assisted il budget non agisce e SCM resta in monitor: nessun parametro cambia da solo.

## 5. Plugin (JUCE)

- `ParamTable` (DSP) è l'unica fonte dei ~250 parametri: ID stabili, unità naturali, scelte per
  nome. Da lì derivano il layout APVTS, la mappatura verso `EngineParams`, i preset, il render
  offline e la generazione delle pagine della GUI.
- Il processore legge i parametri con puntatori atomici in cache (nessuna ricerca per stringa nel
  callback), passa al motore un `EngineParams` e pubblica meter lock-free (atomici, picchi con
  compare-exchange) e tre tap mono in un ring SPSC per lo spettro.
- Routing (ordine e corsie) è stato del plugin (proprietà del ValueTree), salvato con la sessione,
  nei preset e negli slot A/B.
- `HarmonicAnalyzer`: thread a bassa priorità; riceve uno snapshot dei parametri dal message thread,
  attende che i valori si stabilizzino, rende toni coerenti attraverso un proprio `ZhiaEngine`.
  Il percorso audio non viene mai usato per queste misure.

### 5.1 Sicurezza real-time

Nel callback: nessuna allocazione (verificato con un contatore di allocazioni nei test), nessun
lock, nessun I/O. Tutta la memoria è allocata in `prepare()`. Ingressi NaN/Inf sono sanificati e
limitati a ±64 prima di qualunque stato. Parametri continui con smoothing; parametri strutturali con
fade.

## 6. GUI

Stesso linguaggio visivo di ZYGOTE COMP (palette grafite, metallo, un accento per motore, font Segoe
UI, contrasto testi ≥ 7:1):

- header: nome, barra preset (categorie, preferiti, salva/rinomina/duplica/elimina), A/B con copia,
  undo/redo, AUTO GAIN, BYPASS;
- toolbar: modo ZHIA, monitor, routing, stereo, filtro di oversampling, ADAA;
- spettro in tempo reale di ingresso, uscita e componenti generate;
- pannello armonico: misura HVE delle impostazioni correnti;
- grafo di routing interattivo (selezione, spostamento, corsia) con attività misurata per modulo;
- stato ZHIA in linguaggio semplice + barre per regione;
- striscia di letture (LUFS in/out, crest, correlazione, energia generata, budget, auto gain,
  centroide, latenza);
- pagine a schede generate dalla tabella parametri; i controlli non usati dal tipo corrente sono
  attenuati (restano automatizzabili).

## 7. Preset

JSON leggibile, schema `zygote-distort-preset` v1: nome, categoria, descrizione, sorgente e
risultato previsti, intensità, moduli, limiti, autore, versione, routing, parametri (unità naturali,
scelte per nome), dati di calibrazione. I parametri assenti tornano al default, quindi un preset
produce sempre lo stesso suono. I preset di fabbrica sono incorporati nel binario; quelli utente
stanno in `Documenti/ZYGOTE DISTORT/Presets/User`. Bypass e monitor non fanno parte dei preset.

## 8. Decisioni registrate

| Decisione | Motivo |
|---|---|
| Libreria DSP senza JUCE | testabilità, render offline identico al plugin |
| Oversampling FIR half-band a fase lineare | latenza intera e prevedibile, allineamento esatto di gemello/dry/bande |
| ADAA a box di due campioni con latenza intera | allineamento esatto con il percorso lineare |
| Gemello lineare per modulo | misura e controllo delle sole componenti generate |
| Sotto-blocchi da 32 campioni allineati | indipendenza dalla dimensione del blocco, test riproducibili |
| Preset calibrati in loudness | confronto senza "più forte = migliore" |
| Nessun ML | non necessario per gli obiettivi; comportamento deterministico e documentabile |

## Engine v2 (v0.2.0)

**Gruppi di oversampling.** I moduli non sovracampionano più da soli: lavorano alla frequenza F·fs
fissata da un `ModuleGroup`, che fa un solo up/down per una sequenza di moduli consecutivi (alla
frequenza più alta richiesta). I gruppi si separano tra moduli 1x e moduli sovracampionati (l'aliasing
voluto di Bit/Sample-Rate Reduction resta). Tutti i filtri dei moduli lavorano alla frequenza del modulo;
i percorsi lineari sono due: il riferimento della catena (twin) e la risposta lineare del singolo modulo
(own: Harmonics, Low Preserve e monitor per modulo). Latenza del gruppo:
L = L_os(S) + ceil(D/F), con D = somma (serie) o massimo (parallelo) delle profondità dei membri.

**Auto OS.** Per algoritmo (`autoStagesFor`) e per banda: una banda il cui decimo armonico resta sotto
Nyquist non sovracampiona oltre il necessario. FFT Spectral non sovracampiona mai.

**Grafo in due slot.** Un cambio strutturale (oversampling, topologia, bande, crossover, profondità di
un algoritmo, cabinet) costruisce il nuovo grafo nello slot inattivo, lo fa girare per latenza + 10 ms
(pre-roll) e poi dissolve in 20 ms; solo il cambio di modalità stereo usa una dissolvenza globale.

**Salti.** Un gruppo i cui membri sono tutti in bypass (o mix 0) e già sfumati è un ritardo intero
bit-esatto (ingresso e uscita con dissolvenza di un sotto-blocco); una banda in mute già sfumata non
viene elaborata.

**Topologie.** Serial, Parallel (un gruppo parallelo OS e uno 1x), Split (due corsie), Send/Return
(Pre: B riceve send·ingresso; Post: B riceve send·uscita di A; uscita = A + return·B). Feedback per
banda: fb·tanh(LP(DC(uscita ritardata))) sommato al solo percorso elaborato (ritardo minimo 32 campioni).

**Crossover.** LR4, LR8, Butterworth 6 dB/ott (somma = 1), Butterworth 18 dB/ott (somma = all-pass del
2° ordine, Q 1), fase lineare (passa-basso FIR Kaiser per convoluzione FFT partizionata, bande per
sottrazione: somma = ritardo puro, circa 21 ms). Con la fase lineare i controlli per campione
(transienti, drive dinamico) vengono ritardati come le bande.

**Stadi di uscita.** EQ grafica (pre o post), EQ dinamica (post), cabinet (convoluzione sul percorso
elaborato e sul riferimento, quindi le componenti generate restano coerenti), modulazione LFO/inviluppo
su drive, mix e bias, side-chain esterno per la rilevazione.

## Engine v3 (v0.3.0)

**Parametri effettivi.** L'host fornisce i valori dei parametri nell'ordine della tabella
(`setParameterValues`) e i parametri del motore (`setParameters`). Se matrice o morph sono attivi, a ogni
confine di 32 campioni `applyModulation()` costruisce i valori effettivi (morph, poi matrice) e li fa
passare per lo stesso percorso dei parametri dell'host (`applyParameters`): smoothing, richieste
strutturali e aggiornamento dei moduli restano quelli di sempre. Senza modulazione il percorso è quello
della v0.2.0, bit per bit (verificato sui 278 preset).

**Trasporto e MIDI.** Il processore passa tempo, posizione e stato di riproduzione all'inizio di ogni
chiamata del motore e le note MIDI con il loro offset; il motore le applica al campione esatto. L'orologio
in battute deriva dall'indice assoluto del campione (render identici con qualunque partizione).

**Snapshot A/B/C.** Gli slot di confronto sono anche gli snapshot del morph (lo slot attivo sono i
parametri dal vivo) e vengono salvati nello stato della sessione (figlio `ABSLOTS`, tolto prima di
`replaceState`). Morph e posizione non cambiano passando da uno slot all'altro.

**Percezione.** Il classificatore della sorgente gira sempre (circa 0.3 % di CPU a 48 kHz, decimato sopra
64 kHz); il modello di mascheramento solo con Masking attivo. Il budget e il Conflict Guard leggono le
quantità udibili a ogni fine segmento.

**Thread.** `BandWorkers` divide le bande di ogni sotto-blocco tra il thread dell'host e fino a tre worker
(la metà dei processori logici meno uno). I worker si svegliano all'inizio di ogni chiamata del motore e
prendono i lavori con un compare-and-swap su una parola che contiene la generazione. Girano con FTZ/DAZ e
alla priorità del chiamante. Si attivano da due bande in su; il parametro Multithreading (di sessione) li
esclude.

Quando non c'è lavoro, un worker attende in modo attivo circa 20 µs, poi dorme sulla parola dei lavori
finché il chiamante non ne pubblica di nuovi. Così le parti seriali del motore non tengono occupati i
core. Se il chiamante continua ad aspettarli più di quanto lavora, i worker restano fermi per un po'
(dettagli in `DSP_MATHEMATICS.md` 10).

Misura: con 8 bande × 4 moduli a 48 kHz e la macchina carica, la CPU totale scende da 273-464 % a circa
143 %; il percorso critico scende da 80-104 % a 44-48 %.

**Tap di analisi.** Oltre a ingresso, uscita e componenti generate, un quarto tap stereo trasporta la vista
scelta nell'editor (uscita, una banda, la parte generata di una banda, le armoniche di un modulo). La vista
di un modulo usa il percorso del monitor del gruppo in sola lettura.

**Strumenti.** `zdist_features` (caratteristiche del classificatore su file), `zdist_host_render` (qualunque
VST3 su un file, per il kit di confronto), `zdist_render` con `--bpm`, `--snapshot`, `--offline`, `--choices`.

**Latenza zero.** `Config::zero` fa parte della configurazione strutturale: cambiarlo passa per la
dissolvenza tra i due slot come un cambio di oversampling. Lo slot entrante configura i moduli con
`setZeroLatency` prima di `setStages`. Ogni modulo copia il flag nelle proprie impostazioni dello
shaper (`applyZeroDelay`, anche alla fine di `setParameters`). Profondità `K`, ritardi usati, latenza dei
gruppi, cabinet e ritardo del soffitto d'uscita derivano tutti dallo stesso flag. Il soffitto è unico
per il motore e segue lo slot udibile (`ceilingSettings.zeroDelay` cambia a fine dissolvenza).
Matematica in `DSP_MATHEMATICS.md` 10.1.

**Tetto dell'oversampling.** `ZhiaEngine::maxStagesAt (fs)` limita i fattori espliciti a 1.536 MHz di
elaborazione (`DSP_MATHEMATICS.md` 10.2); l'Auto era già limitato per algoritmo e per banda.

## Engine v4 (v0.4.0)

**Clean Chords.** Il separatore (`Chords/ChordSplitter`) lavora sul segnale di lavoro, dopo pre-EQ e modalità
stereo e prima dello split in bande. Produce tre flussi che sommano all'ingresso. Ogni banda ha un grafo
principale, che elabora il segnale intero come sempre, e fino a tre copie (una per flusso), con gli stessi
parametri e lo stato proprio. `splitChords()` riempie i flussi a ogni sotto-blocco da 32 campioni,
`mergeChords()` sostituisce la sola parte generata, prima di EQ armonico, conflitti e Low Preserve. Tutto ciò
che segue (budget, monitor, mix, auto gain) vede quindi un segnale solo, come prima.

- **Le copie si allocano fuori dal thread audio.** `chordGraphsMissing()` dice al timer del processore che la
  funzione è accesa e le copie mancano; `allocateChordGraphs()` le crea e le passa con un flag atomico. Chi non
  usa la funzione non paga memoria.
- **Le copie girano solo quando serve**: finché c'è almeno una parziale fuori dal primo flusso, più il tempo
  della latenza. Note singole, voci e batterie non costano più di prima, a parte l'analisi.
- **Studio** è un ritardo intero davanti alla catena, parte della latenza dichiarata e della configurazione
  strutturale (dissolvenza tra i due slot). In Zero Latency vale sempre Live.
- **Thread**: i lavori per `BandWorkers` sono bande × (1 + flussi).
- A funzione spenta il percorso è quello della 0.3.0, bit per bit (278 preset verificati).

**ADAPT.** `adapt` è un guadagno davanti alla catena con l'inverso, ritardato della latenza, dopo la chain;
`adaptTrim` si somma all'uscita. Sono parametri normali: si salvano nella sessione, si possono automatizzare,
non entrano nei preset, nel morph e nella matrice.

**Assistente.** `Plugin/InputCapture` è un anello senza lock scritto dal thread audio: ingresso prima di ogni
elaborazione, solo quando c'è segnale. `Plugin/AssistService` è un thread a priorità bassa che tiene un lavoro
alla volta: una richiesta nuova sostituisce quella in corso. Le misure usano istanze di `ZhiaEngine` proprie,
create quando c'è un lavoro e distrutte alla fine. Il thread audio non aspetta mai.

**Audizione.** LISTEN fa sentire una proposta senza toccare i parametri: il processore passa al thread audio un
insieme completo di valori, che prende il posto di quelli dell'host finché il pannello è aperto. KEEP scrive i
parametri in un solo passo di annullamento. La ripresa in loop sostituisce l'ingresso allo stesso modo.

**Gusto.** `Documents/ZYGOTE DISTORT/taste.json`: al massimo 120 risposte, cinque numeri per ogni suono
confrontato. Nessun audio, niente in rete.

**Parametri "MIDI CC".** Il wrapper VST3 di JUCE aggiungeva 2080 parametri finti (130 controller × 16 canali). Il
plugin non ascolta i controller, quindi `JUCE_VST3_EMULATE_MIDI_CC_WITH_PARAMETERS=0` li toglie: nelle liste
dell'host restano solo quelli veri.
