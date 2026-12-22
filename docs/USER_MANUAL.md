# ZYGOTE DISTORT — Manuale utente

ZYGOTE DISTORT riunisce quattro motori armonici — **Distortion**, **Driver**, **Exciter**,
**Saturator** — in un solo plugin, con un sistema comune di analisi e controllo (**ZHIA**) che
misura ciò che i motori generano e, se richiesto, lo tiene sotto controllo. Interfaccia e preset sono
in inglese; questo manuale descrive ogni sezione.

## 1. Installazione

1. Copia `ZYGOTE DISTORT.vst3` in `C:\Program Files\Common Files\VST3\`.
2. Riapri l'host (o riesegui la scansione dei plugin). Il plugin compare come effetto
   *Fx / Distortion* del produttore *ZygoteCode*.
3. La versione Standalone (`ZYGOTE DISTORT.exe`) funziona senza host, utile per provare i preset.

Formati: VST3 e Standalone, Windows x64, mono o stereo (ingresso = uscita), 44.1-192 kHz.

## 2. Panoramica dell'interfaccia

```
+-- header: nome | preset < menu > preferito SAVE ... | A B COPY | UNDO REDO | AUTO GAIN | BYPASS --+
+-- toolbar: ZHIA | MONITOR | ROUTING | STEREO | OS FILTER | ADAA -------------------------------+
| IN  | spettro (input / output / generated)          | harmonics of these settings   | OUT |
|     | routing graph  [< >][LANE]                     | ZHIA status                   |     |
|     | readouts: LUFS in/out, crest, corr, generated, budget, auto gain, centroid, latency |     |
| IN  | GLOBAL DRIVE | HARMONICS | DRIVE COMP | LOW PRESERVE | MIX                         | OUT |
+-- schede: DISTORTION | DRIVER | EXCITER | SATURATOR | ZHIA | BANDS | EQ | STEREO / OUTPUT --+
|   controlli della scheda selezionata                                                          |
```

Ogni controllo ha un tooltip; doppio clic riporta al valore di default; Shift + trascinamento per
regolazioni fini; Ctrl+Z / Ctrl+Y annulla e ripete. La finestra è ridimensionabile (1000×700 -
2000×1400).

## 3. Header

- **Preset**: frecce per scorrere, clic sul nome per il menu per categoria (con i preferiti in cima),
  stella per i preferiti, SAVE per salvare un preset utente, "..." per rinominare, duplicare,
  eliminare e aprire la cartella (`Documenti\ZYGOTE DISTORT\Presets\User`). Un asterisco indica che
  il suono è stato modificato rispetto al preset caricato. Passando sopra il nome compaiono
  descrizione, sorgente prevista, risultato, moduli, intensità e limiti.
- **A / B / COPY**: due slot di confronto completi (routing incluso); COPY copia lo slot attivo
  nell'altro.
- **UNDO / REDO**: ogni gesto (trascinamento, caricamento preset, interruttore) è un passo.
- **AUTO GAIN**: allinea la loudness d'uscita a quella d'ingresso (ITU-R BS.1770, con gating, 3 s)
  per confronti onesti; il guadagno applicato è nella striscia delle letture.
- **BYPASS**: il segnale passa ritardato della latenza del plugin (nessun salto di fase quando si
  confronta), con crossfade di 5 ms.

## 4. Toolbar

- **ZHIA** (modo di intelligenza): *Manual* (nessuna azione automatica), *Assisted* (misura e
  mostra, non agisce), *Adaptive*, *Conservative* (limiti più stretti di 3 dB), *Creative* (limiti
  più larghi di 6 dB).
- **MONITOR**: *Normal*; *Delta* (uscita meno il dry allineato: ciò che il plugin aggiunge o toglie);
  *Harmonics* (solo le componenti generate dalle non linearità).
- **ROUTING**: *Serial* (moduli nell'ordine del grafo), *Parallel* (tutti alimentati dall'ingresso,
  uscite mediate), *Split* (due corsie seriali A e B miscelate con Lane Balance).
- **STEREO**: Stereo (L/R collegati), Dual Mono, Mid/Side, Mid Only, Side Only.
- **OS FILTER**: filtri di oversampling *High* (100 dB, più latenza) o *Low Latency* (70 dB).
- **ADAA**: antialiasing ad antiderivata su tutte le curve che lo supportano (consigliato acceso).

## 5. Display

- **Spettro**: ingresso (grigio), uscita (chiaro) e componenti generate (arancio), in tempo reale.
- **Harmonics of these settings**: misura delle impostazioni correnti con toni di prova, calcolata in
  background su una copia del motore (non sull'audio della traccia): barre H2-H10 relative alla
  fondamentale (pari in verde, dispari in rosso), THD, energia inarmonica, IMD (60 Hz + 7 kHz),
  alias + rumore con un tono a 5 kHz, latenza.
- **Routing graph**: clic su un modulo per selezionarlo (si apre la sua scheda); `<` e `>` lo spostano
  nella catena; LANE A/B lo sposta nell'altra corsia (Split). Ogni nodo mostra lo stato e l'energia
  generata misurata.
- **ZHIA status**: spiega in chiaro cosa sta facendo ZHIA (budget, conflitti, transienti, eccitazione
  adattiva) e mostra l'accumulo di componenti generate per regione (<250 Hz, 250-2k, 2-6k, >6k).
- **Letture**: LUFS in/out (short-term), crest factor, correlazione, energia generata, riduzione del
  budget, auto gain, centroide spettrale, latenza (campioni e ms).

## 6. Controlli principali

| Controllo | Funzione |
|---|---|
| Input / Output | guadagno prima di tutto / dopo mix e auto gain |
| Global Drive | offset di drive per tutti i moduli attivi |
| Harmonics | scala delle sole componenti generate: 0 % = solo il percorso lineare (EQ e filtri), 100 % = normale, 200 % = esagerato |
| Drive Comp | 0 %: il drive alza il livello come un guadagno; 100 %: il livello a piccolo segnale resta costante e il drive cambia solo il contenuto armonico |
| Low Preserve | sotto questa frequenza non viene aggiunta nessuna componente generata: il basso resta lineare |
| Mix | dry/wet globale; il dry è allineato alla latenza, quindi il mix parallelo non crea filtri a pettine |

## 7. Schede dei moduli

Ogni modulo ha: ON, BYPASS, SOLO; tipo/modo; **Oversampling** (Auto o 1x-32x, indipendente per
modulo); **Channels** (Both, Left/Mid, Right/Side: in Mid/Side permette di elaborare solo il centro o
solo i lati); Input, Drive, Output, Mix del modulo. I controlli non usati dal tipo scelto appaiono
attenuati (restano automatizzabili).

### 7.1 Distortion (28 algoritmi)

Clip (Soft, Hard, Symmetric, Asymmetric), ispirati a valvola/diodo/transistor, Foldback, Wavefold,
raddrizzatori (**Rectifier**: quantità di raddrizzamento regolabile con Shape; **Half-Wave** e
**Full-Wave**: raddrizzatori ideali, il secondo produce solo armoniche pari, l'ottava sopra),
Polynomial, **Chebyshev** (H2-H6 indipendenti, targeting esatto), Sine Shaper, **Quantization**
(quantizzatore compandato μ-law: passi fini vicino allo zero, grossi ad alto livello; Shape = μ),
**Bit Reduction** (bitcrusher lineare senza antialiasing; Bits), Sample Rate Reduction (Rate),
Ring Modulation (Ring Frequency, Shape = profondità), Frequency Modulation (Shape = profondità),
Feedback (Feedback, Feedback Tone; sempre stabile), Multi-Stage, **Dynamic** (il drive segue
l'inviluppo: con Shape 0.5 i passaggi forti sono spinti di più, con Shape 0 quelli deboli),
**Spectral** (drive dipendente dalla frequenza: alte spinte di più di default, Shape sposta il tilt
da −6 a +18 dB).

Controlli: Threshold, Bias, Symmetry, Shape, Knee, Density (verso un ginocchio duro), Even/Odd
(bilanciamento esatto tra armoniche pari e dispari), Tone (pre-enfasi e de-enfasi: sposta dove
nascono le armoniche senza cambiare la risposta pulita), Dynamics, Transient Preserve, Output
Ceiling (+6 dB = spento).

### 7.2 Driver (11 modi, 1-4 stadi)

Clean, Warm, Tube, Solid State, Transformer, Push, Crunch, Heavy, Extreme: comportamenti
algoritmici (curva, bias, banda interstadio, voicing), non emulazioni di amplificatori specifici.
Stages, Stage Gain, Bias, Headroom, Load (risonanza bassa e roll-off alto del carico), Tone,
Presence, Low-End e High-End Response, Compression, **Sag** (cedimento ispirato all'alimentazione:
compressione progressiva e spostamento del bias), Interstage Coupling. Nessuna simulazione di
cassa è inclusa.

### 7.3 Exciter (8 modi)

Ogni modo genera in una propria banda, con un proprio carattere, e somma il risultato al segnale
intatto (la fondamentale non cambia):

| Modo | Banda | Carattere |
|---|---|---|
| Air | 6-20 kHz | morbido, tendente alle pari |
| Presence | 1.5-6 kHz | neutro |
| Body | 120-700 Hz (armoniche fino a ~2 kHz) | caldo, tendente alle pari |
| Detail | 3-12 kHz | ordini più alti, tendente alle dispari |
| Vocal Clarity | 1-5 kHz | evita le sibilanti più degli altri |
| Transient | 2-12 kHz | segue i transienti |
| Low-End Harmonics | sotto 120 Hz (armoniche sopra) | basso percepito su altoparlanti piccoli |
| Mastering | 2-16 kHz | delicato, limite proprio più basso |

Amount, Harmonic Order, Even/Odd, **Focus Shift** (sposta banda e fuoco del modo di ±2 ottave),
**Band Width** (stringe o allarga la banda, 0.5x-2x), Density, **Dynamic Sensitivity** (eccitazione
adattiva: meno su sibilanti, passaggi densi o forti), Transient Sensitivity, Saturation, Softness.

### 7.4 Saturator (15 famiglie)

Tube, Tape, Transformer, Console, Diode, Transistor, Soft, Asymmetric, Dynamic,
Frequency-Dependent (Low/High Saturation), Multi-Stage (2 stadi, 3 con Density oltre il 50 %),
Harmonic, Parallel. Amount (scala delle
componenti generate), Bias, Harmonic Balance (pari/dispari), Density, Softness, Headroom,
Frequency Response, Dynamic Response, Noise (rumore deterministico opzionale, −120 dB = spento).

## 8. ZHIA

- **Harmonic Budget**: limita l'energia delle componenti generate rispetto al segnale (pesata:
  Flat, Presence, Harshness, Low End, Air). Agisce prima abbassando il drive di tutti i moduli e, se
  non basta, riducendo direttamente le componenti generate. Solo in Adaptive, Conservative, Creative.
- **Conflict Guard**: Monitor mostra l'accumulo per regione; Guard e Strict attenuano solo le
  componenti generate nelle regioni oltre la soglia.
- **Dynamics**: Attack Drive, Sustain Drive, Low-Level Drive, Peak Guard (evoluzione del drive con
  la dinamica del segnale), scalati da Dynamics.
- **Transient Mode**: Preserve e Balanced mantengono puliti gli attacchi; Punch li enfatizza;
  Aggressive e Destroy li spingono. Transient Amount ne regola la profondità.

## 9. Bande, EQ, stereo

- **BANDS**: 1-8 bande con crossover Linkwitz-Riley 24 o 48 dB/oct (somma piatta). Per banda:
  Solo, Mute, Bypass, quali moduli usare, Drive, Mix, Output. Ogni banda esegue il grafo dei moduli.
- **EQ**: Pre EQ (prima delle bande: cambia cosa viene spinto), Post EQ (dopo), Harmonic EQ (solo
  sulle componenti generate: tilt, low cut, high cut). Pre/Post: passa-alto e passa-basso 12/24/48
  dB/oct, shelf bassi e alti, due campane, tilt.
- **STEREO / OUTPUT**: Stereo Link, **Harmonic Spread** (offset speculare del punto di lavoro tra i
  canali: allarga con armoniche pari decorrelate, senza decorrelazione casuale), Channel Offset,
  Lane Balance (Split), soft ceiling d'uscita.

## 10. Preset

260 preset di fabbrica in 10 categorie (Vocals, Drums, Bass, Guitars, Synths, Piano & Keys, Mix
Bus, Mastering, Creative, Multi-Module), ciascuno con descrizione, sorgente prevista, risultato,
intensità, moduli e limiti. Sono **calibrati in loudness** su materiale di riferimento sintetico
della categoria (entro 0.5 LU), così si possono confrontare senza che "più forte" sembri "migliore";
su materiale reale la differenza può essere di qualche LU: usare AUTO GAIN per confronti esatti.
Caricare un preset reimposta tutti i parametri (bypass e monitor esclusi) e il routing.

## 11. Latenza e CPU

La latenza dipende dall'oversampling dei moduli attivi e dalla qualità dei filtri ed è comunicata
all'host (compensazione automatica). Con *Low Latency* e oversampling basso si riduce; con **Zero
Latency** (scheda OUTPUT / QUALITY) è nulla: le curve lavorano sul campione corrente, l'oversampling
Auto si spegne (l'ADAA tiene basso l'aliasing), i fattori scelti a mano usano filtri a fase minima,
soffitto d'uscita e cabinet non ritardano. Restano, dichiarati all'host, solo i ritardi che fanno parte
dell'effetto: distorsione *FFT Spectral*, wow e flutter del nastro, crossover a fase lineare. Il prezzo è
l'oversampling: sorgenti brillanti molto spinte producono più aliasing che in modalità standard.

L'oversampling scelto a mano non supera mai 1.536 MHz (32x a 48 kHz): a 44.1 e 48 kHz non cambia nulla,
a 96 kHz il 32x lavora a 16x, a 176.4 e 192 kHz 16x e 32x lavorano a 8x (stessa frequenza di
elaborazione, un quarto della CPU). Le configurazioni più pesanti (molte bande × quattro moduli)
richiedono molta CPU: con Multithreading le bande si dividono tra più core. Vedere `MEASUREMENTS.md`.

## 12. Limiti noti

- Solo Windows x64 in questa versione; formati VST3 e Standalone.
- Il riconoscimento della sorgente distingue cinque categorie (Vocal, Drums, Bass, Instrument, Mix): su
  materiale insolito può sbagliare; la scelta Auto della pesatura del budget lo segue.
- I nomi dei modi indicano comportamenti ispirati a famiglie di circuiti, non emulazioni di prodotti.

## Novità della versione 0.2.0

- **Routing**: Send/Return (Pre: la corsia B elabora l'ingresso; Post: elabora l'uscita della corsia A;
  Return dosa B), Feedback per banda (quantità, ritardo, tono), modalità stereo per banda (Global, L/R,
  M/S). Nel grafo del routing i moduli si trascinano per cambiare ordine o corsia.
- **Per modulo**: Harmonics (dose delle componenti generate da quel modulo) e Low Preserve (niente
  componenti generate sotto la frequenza). Monitor "Module Harmonics" + Monitor Module per ascoltare
  solo ciò che genera un modulo.
- **Oversampling**: qualità Minimum Phase (latenza minima, fase non lineare) e Ultra (nessun ripiegamento
  sopra fs/2). Auto sceglie per algoritmo e per banda.
- **Crossover**: Butterworth 6 e 18 dB/ott, Linear Phase (circa 21 ms di latenza).
- **EQ grafica** (scheda EQ > GRAPHIC EQ): 31/15/10 bande, Pre o Post, Accurate. Cursori: trascinare,
  doppio clic azzera, tastiera (frecce, Shift per passi fini, Canc).
- **EQ dinamica** (EQ > DYNAMIC EQ): quattro bande; Range negativo taglia quando la banda supera la
  soglia, positivo la esalta.
- **Algoritmi nuovi**: FFT Spectral, Chebyshev Level Lock, Tape Hysteresis (Bias = bias del nastro,
  Wow, Flutter), Triode (WDF).
- **MOD / CAB**: LFO e inviluppo verso Drive, Mix e Bias; Side-chain Detection (attivare il bus
  side-chain nell'host); Cabinet con cinque risposte sintetiche o un IR caricato con LOAD IR…
- **Spettro**: FREEZE, PEAK, ZOOM (anche rotella del mouse; doppio clic ripristina), BANDS; le linee dei
  crossover e le maniglie 1/2 delle campane del Post EQ si trascinano (rotella sulla maniglia = Q).
- **Altro**: mappa armonica (MAP), cronologia ZHIA (HISTORY), suggerimenti in modalità Assisted (APPLY),
  browser dei preset (BROWSE o Ctrl+B), scala dell'interfaccia 75–200 %, A/B/C, Ctrl+1…9 per le schede.

## Novità della versione 0.3.0

- **Modelli a circuito**: Distortion *Diode Clipper (WDF)* (Shape = taglio del filtro RC, Symmetry > 0 =
  diodi asimmetrici), *Op-Amp Clipper (WDF)* (Shape = guadagno dello stadio), *Transistor Fuzz* (Bias = punto
  di lavoro dei transistor: dopo un passaggio forte il fuzz "respira"); Driver *Power Amp (Sag)* (Sag =
  cedimento dell'alimentazione, Feedback = reazione negativa: più stretto e più duro); Saturator
  *Transformer Hysteresis* (le basse saturano per prime).
- **ZHIA**: *Masking* (il budget e il Conflict Guard contano solo le armoniche non mascherate dal segnale)
  e riconoscimento della sorgente (riga *Source* nello stato ZHIA); la pesatura *Auto (Source)* segue la
  sorgente riconosciuta.
- **Scheda MATRIX**: otto slot sorgente → destinazione → quantità (le destinazioni sono raggruppate per
  sezione; la barra sotto ogni slot mostra la sorgente in movimento); LFO 2; sincronizzazione al tempo
  dell'host (LFO 1 Sync, LFO 2 Sync, divisioni); step sequencer di 16 passi (si disegna trascinando, doppio
  clic azzera un passo; Steps, Step, Glide); *Retrigger*: ogni nota MIDI fa ripartire LFO e sequencer (le
  sorgenti Velocity, Gate e Note richiedono che la traccia invii MIDI al plugin); *Morph*: con Morph acceso
  il controllo Morph A-B-C passa con continuità dagli slot A, B e C del confronto (gli interruttori cambiano
  a metà strada); la matrice può muovere il morph.
- **Qualità** (scheda OUTPUT / QUALITY): *ADAA Order Second* (antialiasing del secondo ordine: 15-25 dB di
  aliasing in meno sui clipper con l'oversampling Auto), *Max Quality Offline* (durante il bounce
  l'oversampling Auto sale e i filtri passano a Ultra), *Multithreading* (bande su più core, stesso risultato).
- **Crossover** *Linear Phase (Low Latency)*: fase lineare con circa 6 ms di latenza (transizioni più larghe).
- **Analisi**: *VIEW* sopra lo spettro mostra una banda, la sua parte generata o le armoniche di un modulo
  senza cambiare l'ascolto; il riquadro a destra passa tra HARMONICS, SCOPE (oscilloscopio) e TRANSFER
  (curva di trasferimento reale della catena); nelle letture *LUFS-I* d'ingresso e d'uscita (clic sulle
  letture per ripartire) e *TP* (true peak in dBTP).
- **SIMPLE / ADVANCED** (header): Simple mostra solo l'essenziale dei quattro motori in una pagina.
  **GUIDE** (o F1) apre la guida integrata. Ctrl+0 apre la decima scheda.
- **Zero Latency** (scheda OUTPUT / QUALITY): latenza nulla, vedere il capitolo 11.
- **Oversampling ad alte frequenze di campionamento**: il fattore scelto a mano non supera 1.536 MHz di
  elaborazione (capitolo 11).
- **Kit di confronto** (`scripts/blind_test_kit.py`): prepara un test d'ascolto alla cieca contro altri
  plugin installati sulla stessa macchina, con distorsione e loudness pareggiate (vedere
  `MEASUREMENT_PROTOCOL.md`).
- 17 preset nuovi per modelli a circuito, ZHIA percettivo, modulazione a tempo, sequencer, ADAA del
  secondo ordine e crossover lineare a bassa latenza (295 in tutto).
