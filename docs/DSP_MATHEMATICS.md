# ZYGOTE DISTORT — Matematica DSP

Documento tecnico (italiano). Ogni formula qui descritta corrisponde al codice indicato; i
riferimenti bibliografici sono raccolti in `RESEARCH.md` (report e note di ricerca).

## 1. Notazione

| Simbolo | Significato |
|---|---|
| fs, F | frequenza di campionamento base, fattore di oversampling (1-32) |
| x, v = g·x | ingresso della curva, ingresso scalato dal drive g (lineare) |
| b | punto di lavoro (bias) della curva, già scalato dal drive: b = clamp(g·β, ±1.5) |
| f, F, f' | curva, sua antiderivata (F(0) = 0), sua derivata |
| y, r, d | uscita non lineare, uscita del gemello lineare, componenti generate d = y − r |

## 2. Curve senza memoria (`Source/DSP/Nonlinear/Shapers.*`)

Tutte le curve hanno f(0) = 0 e, tranne i raddrizzatori, f'(0) = 1: il guadagno a piccolo segnale
dipende solo dal drive. Tutte hanno antiderivata in forma chiusa, necessaria per l'ADAA.

| Curva | f(u) | Simmetria |
|---|---|---|
| Tanh | tanh u | dispari |
| Rational | u / (1 + \|u\|) | dispari |
| Arctan | (2/π) atan(πu/2) | dispari |
| Cubic | u − 4u³/27 per \|u\| ≤ 1.5, ±1 oltre | dispari, C¹ |
| KneeClip | lineare fino a 1 − k, ginocchio tanh di larghezza k | dispari, C¹ (k → 0: hard clip) |
| HardClip | clamp(u, −1, 1) | dispari, C⁰ |
| ExpSoft | sgn(u)(1 − e^(−\|u\|)) | dispari |
| DiodeAsym | 1 − e^(−u) (u ≥ 0); −a(1 − e^(u/a)) (u < 0) | asimmetrica (tetti 1 e −a) |
| AsymSoft | u/(1+u) (u ≥ 0); a·tanh(u/a) (u < 0) | asimmetrica |
| AsymKnee | knee clip, lato negativo scalato da a | asimmetrica |
| SineFold | (2/π) sin(πu/2) | ripiega oltre \|u\| = 1 |
| TriangleFold | (2/π) asin(sin(πu/2)) | riflette a ±1 (foldback) |
| SineShaper | sin u | dispari, ripiega oltre π/2 |
| FullRectifier | \|u\| | solo armoniche pari |
| HalfRectifier | max(u, 0) | lineare + pari |
| Chebyshev | u + Σ cₙ Tₙ(u), \|u\| ≤ 1 (clamp) | targeting armonico |
| Quantizer | Δ·round(u/Δ), scala mid-tread | quantizzazione |

### 2.1 Targeting armonico con Chebyshev

Per un ingresso u = cos θ, Tₙ(u) = cos(nθ): il termine cₙ Tₙ produce esattamente l'armonica n con
ampiezza relativa cₙ (a piena ampiezza). Il tipo Chebyshev imposta c₂…c₆ dai controlli H2-H6; i
test verificano il livello di ogni armonica entro 0.01 dB. Il tipo Polynomial usa
x² = (1 + T₂)/2 e x³ = (3T₁ + T₃)/4 per ottenere y = x + a₂x² + a₃x³.

## 3. HarmonicShaper: scomposizione esatta pari/dispari (`HarmonicShaper.h`)

Con v = g·x e f_b(v) = f(b + v) − f(b):

```
f_b(v) = s·v + e(v) + o(v),           s = f'(b)
e(v)   = (f_b(v) + f_b(−v)) / 2                 residuo pari    -> solo armoniche pari
o(v)   = (f_b(v) − f_b(−v)) / 2 − s·v           residuo dispari -> solo armoniche dispari
```

La scomposizione è esatta campione per campione, per qualunque ingresso, perché la parità di una
mappa senza memoria si conserva. L'uscita è

```
y = g^(−k) · [ s·g·x + α_e·e(v) + α_o·o(v) ] / s_n,      s_n = max(|s|, 0.25)   (1 per i raddrizzatori)
```

- α_e, α_o: guadagni pari/dispari (1, 1 = curva originale). Il controllo Even/Odd e ∈ [−1, 1] li
  mappa in modo che e = −1 dia solo dispari ed e = +1 solo pari; su curve simmetriche con b = 0 il
  residuo pari è nullo e il controllo positivo introduce un piccolo offset del punto di lavoro.
- k: compensazione del drive (0 = il drive alza il livello come un guadagno; 1 = guadagno a
  piccolo segnale costante, il drive cambia solo il contenuto armonico). Il parametro globale
  Drive Compensation è k.
- s_n: normalizzazione della pendenza con un pavimento 0.25, così un punto di lavoro in piena
  saturazione abbassa il guadagno invece di essere riportato all'unità (che amplificherebbe
  l'uscita saturata senza limite).
- Il bias è applicato prima del guadagno (b = g·β): l'asimmetria, e quindi H2/H1, resta presente
  anche ad alto drive invece di svanire quando l'escursione cresce.

## 4. Antialiasing

### 4.1 Oversampling (`Oversampling/Oversampler.*`)

Filtri FIR half-band con finestra di Kaiser, lunghezza N = 4p + 1 (metà dei coefficienti nulli),
struttura polifase con coppie simmetriche, in cascata per 2x…32x.

| Qualità | p per stadio (1°…5°) | Attenuazione | Latenza totale (campioni base, 2x/4x/8x/16x/32x) |
|---|---|---|---|
| High | 32, 8, 6, 4, 8 | 100 dB | 64 / 72 / 75 / 76 / 77 |
| Low Latency | 12, 4, 4, 4, 8 | 70 dB | vedi `MEASUREMENTS.md` |

Lo stadio s contribuisce c_s / 2^s campioni base; i progetti sono scelti perché la somma sia
intera. Il primo stadio (il più critico, lavora vicino a fs/2) è il più lungo. Misura: reiezione
immagini e alias a 2x −122.5 dB; null a 20 kHz tra −89 e −104 dB per 2x-32x; risposta all'impulso
simmetrica centrata sulla latenza dichiarata.

**Auto** sceglie il fattore per modulo e frequenza di campionamento, mirando a circa 4x 48 kHz per
il modulo Distortion (le non linearità più dure) e a circa 2x 48 kHz per gli altri, con ADAA attivo:
a fs < 60 kHz Distortion 4x e gli altri 2x; a fs < 120 kHz Distortion 2x e gli altri 1x; sopra,
1x. La scelta dipende solo da fs, quindi non cambia durante la riproduzione. Fattori diversi per
moduli diversi sono ammessi: il grafo allinea le latenze.

### 4.2 ADAA a box di due campioni

L'ADAA del primo ordine (Parker et al., DAFx-16; Bilbao et al., IEEE SPL 2017) sostituisce f(w_n)
con la media di f sull'intervallo dell'argomento interpolato linearmente:

```
f̄(w_n, w_{n−1}) = (F(w_n) − F(w_{n−1})) / (w_n − w_{n−1})     (f(punto medio) se |Δw| ≤ 1e−6·max(1, |w|))
```

Implementazione:

1. L'ADAA lavora sugli argomenti assoluti w± = b ± v: la media resta esatta quando b si muove
   (bias dinamico) e nessuna antiderivata va ricalcolata.
2. I residui si riferiscono al punto di lavoro a metà intervallo:
   e = (f̄₊ + f̄₋)/2 − f(b_mid), o = (f̄₊ − f̄₋)/2 − f'(b_mid)·v_mid (con bias statico f(b) e f'(b)
   vengono da una cache).
3. I residui passano per la media di due medie consecutive: una media su due intervalli, centrata
   esattamente un campione indietro.
4. La parte lineare s·g·x è ritardata di esattamente un campione (modulo piatto).

Risultato: ritardo intero di 1 campione con ADAA attivo o no, e parte lineare senza il passa-basso
e il mezzo campione di ritardo dell'ADAA classico. Percorso veloce: curva dispari con b = 0 → una
sola valutazione di F per campione.

Misura (hard clip, drive ×8, ~5 kHz a 48 kHz): inarmonico −14.9 → −37.7 dB a 1x, −32.0 → −42.3 dB
a 2x (ADAA off → on). Tabelle complete in `MEASUREMENTS.md`.

### 4.3 ADAA del secondo ordine (v0.3.0)

Con **ADAA Order = Second** le curve con antiderivata seconda in forma chiusa (16 su 17; il
quantizzatore resta al primo ordine) usano il nucleo triangolare di Bilbao et al. (IEEE SPL 2017):

```
y[n−1] = 2/(w_n − w_{n−2}) · ( D(w_n, w_{n−1}) − D(w_{n−1}, w_{n−2}) ),   D(a, b) = (F₂(a) − F₂(b)) / (a − b)
```

su entrambe le traiettorie w± = b ± v. Casi mal condizionati: D = F(punto medio) se |a − b| ≤ 1e−5·max(1, |a|);
se |w_n − w_{n−2}| ≤ 1e−3·max(1, |w|) si usa lo sviluppo attorno a x̄ = (w_n + w_{n−2})/2,
y = (2/Δ)(F(x̄) + (F₂(w_{n−1}) − F₂(x̄))/Δ), Δ = x̄ − w_{n−1}; se anche Δ è piccolo, f nel baricentro
(2x̄ + w_{n−1})/3. Le soglie tengono l'arrotondamento delle differenze di F₂ sotto circa −140 dB.

Il nucleo trasforma la parte lineare in (v_n + v_{n−1} + v_{n−2})/3: il residuo dispari sottrae
esattamente quella quantità (o = (f̄₊ − f̄₋)/2 − s·(v_n + v_{n−1} + v_{n−2})/3), quindi nella zona lineare il
residuo è nullo (differenza dal primo ordine < 1e−10) e la parte lineare in uscita resta senza filtro.

Antiderivate seconde (F₂(0) = 0; per le curve dispari F₂ è dispari):
- tanh: L₂(x) = ∫₀ˣ log cosh = x²/2 − x ln 2 + (Li₂(−e^{−2x}) + π²/12)/2 per x ≥ 0, con il dilogaritmo
  calcolato dalla serie di Bernoulli in y = −ln(1 − z), |y| ≤ ln 2, Li₂ = Σ B_n y^{n+1}/(n+1)! (10 termini
  pari, errore ~1e−16); la stessa L₂ serve a ginocchio morbido e asimmetrica;
- razionale: sgn(u)(a²/2 + a − (1 + a) ln(1 + a)); arcotangente: (2/π)[atan(ku)(k²u² − 1)/(2k²) +
  (u/2k)(1 − ln(1 + k²u²))]; cubica, hard clip, raddrizzatori e Chebyshev a tratti polinomiali (Chebyshev
  con J_m = ∫T_m = (T_{m+1}/(m+1) − T_{m−1}/(m−1))/2); esponenziali chiuse; sine fold
  (4/π²)(u − (2/π) sin(πu/2)); triangle fold ½u + P(φ) + 1/3, P periodica (la F del triangolo ha media ½).

Test: F₂′ = F su [−6, 6] per ogni curva (differenze centrate, 1e−6), Li₂ contro la serie diretta (1e−15).
Misure (moduli con oversampling Auto, 5 kHz a −6 dBFS, drive forte): Hard Clip −75 → −101 dB, Soft Clip
−64 → −82 dB, Tube-Inspired −55 → −71 dB, Foldback −49 → −66 dB, Chebyshev −54 → −74 dB.

## 5. Modulo e gemello lineare (`Modules/ModuleBase.*`)

Per ogni modulo, con core di profondità K campioni (alla frequenza sovracampionata) e oversampler di
latenza L_os:

```
L_modulo = L_os + ceil(K / F),     pad = L_modulo·F − K   (ritardo aggiunto dopo il core)
```

Profondità K: Distortion 4, Driver 5, Exciter 2, Saturator 3. Il gemello lineare `processLinear`
replica filtri pre/post, guadagno a piccolo segnale e ritardi, così d = y − r contiene solo le
componenti generate (null del gemello < −60 dB per tutti i tipi lineari a piccolo segnale,
< −50 dB per il Driver con i suoi filtri interstadio).

## 6. Algoritmi dei moduli (sintesi)

- **Feedback**: y = f(x + φ·LP(y_{n−1}) / g_ss), con φ ≤ 0.95 e normalizzazione per il guadagno a
  piccolo segnale g_ss: il guadagno d'anello |φ|·pendenza < 1 → stabile per piccoli segnali e
  limitato per grandi (la curva è limitata).
- **Multi-Stage** (Distortion e Saturator): tre stadi tanh con drive g^(1/3) ciascuno e filtri
  passa-alto/passa-basso interstadio.
- **Quantization**: quantizzatore mid-tread con ADAA dentro un compander μ-law,
  c(x) = sgn(x)·ln(1 + μ|x|)/ln(1 + μ), μ = 1 + 254·Shape, espansione inversa dopo il quantizzatore;
  **Bit Reduction**: quantizzatore uniforme senza antialiasing.
- **Rectifier**: raddrizzatore a semionda con guadagno del residuo pari 0.5 + 1.5·Shape (Half-Wave =
  1, ideale); **Dynamic**: offset di drive proporzionale all'inviluppo, coefficiente
  Dynamics + 2·Shape − 0.5; **Spectral**: pre/de-enfasi tilt di 6 + 24·(Shape − 0.5) dB attorno a 1 kHz.
- **Ring Modulation**: v = f(x)·((1 − δ) + δ·sin(2π f_r t)).
- **Sample Rate Reduction**: sample-and-hold a fase frazionaria con interpolazione opzionale (Shape).
- **Frequency Modulation**: lettura frazionaria (Catmull-Rom) di una linea di ritardo con ritardo
  d = d₀·F·fs·(1 + δ·tanh(2v)).
- **Driver**: 1-4 stadi; ogni stadio = curva del modo + accoppiamento passa-alto + banda interstadio;
  sag: g_stadio /= 1 + 2·sag·min(env·g, 4); bias e headroom per modo.
- **Exciter**: banda del modo [lo, hi] con fuoco f_c (Air 6-20 kHz, Presence 1.5-6 kHz, Body
  120-700 Hz, Detail 3-12 kHz, Vocal Clarity 1-5 kHz, Transient 2-12 kHz, Low-End Harmonics
  20-120 Hz, Mastering 2-16 kHz), spostata e allargata nel dominio logaritmico:
  c = √(lo·hi)·2^shift, r = (√(hi/lo))^width, banda [c/r, c·r], fuoco f_c·2^shift; filtro di banda
  → curva (con offset pari/dispari e d'ordine propri del modo) → rimozione della fondamentale per
  proiezione ai minimi quadrati λ = E[res·s]/E[s²] (res − λ·s) → posizionamento → somma al dry
  intatto; eccitazione adattiva (meno su sibilanti, passaggi densi o forti, limite proprio
  sull'energia generata).
- **Saturator Frequency-Dependent**: split a due vie, saturazione separata (Low/High Saturation).

### 6.1 Modelli a circuito (v0.3.0, `Nonlinear/CircuitModels.h`)

Ogni modello lavora in volt, prende l'ingresso normalizzato (1 = inizio della saturazione) e restituisce
un'uscita normalizzata a guadagno unitario ai piccoli segnali; ha il proprio gemello lineare esatto
(la stessa struttura senza gli elementi non lineari) per il riferimento r. Coppia di diodi:
i(v) = Is(e^{v/Vf} − e^{−v/Vr}), Is = 2.52 nA, Vf = 1.752 Vt (Vr = 2 Vf con Symmetry > 0). Le equazioni
implicite si risolvono con Newton protetto da un intervallo (la funzione è monotona: la soluzione esiste
ed è unica).

**Solutori.**
- Il punto di partenza è la soluzione del campione precedente; per op-amp e fuzz è estrapolata
  linearmente dalle ultime due. Nel clipper a diodi e nel finale l'estrapolazione supera gli spigoli del
  clipping ed entra nella zona esponenziale, dove Newton striscia: lì si usa la soluzione precedente.
- Se il primo passo supera mezza scala di tensione del diodo (Vf/2; Vt/2 per la base) o esce
  dall'intervallo, l'ingresso è saltato e il solutore riparte una volta dalla forma chiusa del diodo che
  conduce, v + r₀Is·e^{v/Vf} = a ⇒ v = a − Vf·ω(ln(r₀Is/Vf) + a/Vf); per la base,
  V_b + c·e^{V_b/Vt} = k ⇒ V_b = k − Vt·ω(ln(c/Vt) + k/Vt). ω è la funzione omega di Wright: stima di
  D'Angelo, Gabrielli e Turchet (DAFx-19), poi Newton su ω + ln ω = x fino alla precisione di macchina.
- La convergenza si controlla prima dell'intervallo: alla radice il passo può arrotondarsi a zero e
  cadere su un estremo, e una bisezione allontanerebbe l'iterata. Basta un passo sotto 1e−9: con la
  convergenza quadratica l'errore che resta è circa passo²/(2Vf), sotto 1e−16 V.
- Esponenziali condivisi tra residuo e pendenza.
- Verifica: radici uguali a una bisezione di 200 passi entro 8.9e−16 V, da qualunque punto di partenza.
- Costo per campione rispetto alla prima versione: 2.6x più veloce il clipper a diodi, 3.3x l'op-amp,
  1.75x il fuzz, 2.3x il finale.

- **Diode Clipper (WDF)**: R = 2.2 kΩ in serie, C verso massa (Shape: taglio 1.5-15 kHz), diodi alla
  radice di un adattatore parallelo: a = g_R·V_in + (1 − g_R)·z, v + r₀ i(v) = a, z ← 2v − z
  (condensatore bilineare). Gemello: i diodi a riposo sono una resistenza r_d = 1/i′(0).
- **Op-Amp Clipper (WDF)**: stadio non invertente, ramo di massa R_g = 4.7 kΩ + C_g = 47 nF
  (i = V_in·Y_g(s), Y_g = sC_g/(1 + sR_gC_g)), retroazione R_f ∥ C_f (51 pF) ∥ diodi (WDF come sopra),
  R_f = 51 k + 500 k·Shape²; uscita V_in + V_f limitata dalle tensioni di alimentazione (4.5 tanh(·/4.5)),
  normalizzata dal guadagno a 1 kHz del prototipo analogico.
- **Transistor Fuzz**: due stadi a emettitore comune (Ebers-Moll in zona attiva, Is = 1e−14, β = 100,
  Vcc = 9 V, R_c 18 k / 4.7 k, punto di lavoro 0.25 / 0.9 mA da un Thevenin di 100 k, Bias ±0.15 V),
  condensatori d'accoppiamento trapezoidali; il collettore del primo stadio è caricato dal condensatore
  del secondo: V_c1 = A + B·V_b2 e l'equazione di base del secondo stadio resta in una sola incognita;
  in saturazione V_c1 = V_sat. I condensatori si caricano attraverso le giunzioni sui picchi: il punto di
  lavoro si sposta dopo un passaggio forte e torna in decine di ms. Uscita: passa-alto 10 nF / 500 k,
  normalizzata dal guadagno ai piccoli segnali.
- **Power Amp (Sag)**: push-pull in classe AB, I = softplus_w(b + u)^{3/2} per metà (w = 0.05),
  uscita (I₁ − I₂)/pendenza limitata da head = 1.6·supply; reazione negativa globale risolta senza ritardo
  (y = head·tanh(D(u)/head), u = 0.4x − fb·y, residuo crescente in y: Newton protetto), normalizzata a
  guadagno unitario; l'alimentazione segue la corrente media sopra il riposo (30 ms in discesa, 150 ms in
  risalita): supply = 1 − 1.5·Sag·(avg − idle)/I_pieno (≥ 0.4) e abbassa la tensione delle griglie schermo
  (b − 0.8(1 − supply)). Gemello lineare: l'identità.
- **Transformer Hysteresis**: il flusso del nucleo (integrale con perdita del segnale, unitario a 100 Hz)
  magnetizza il modello di Jiles-Atherton della Tape Hysteresis; la deviazione dalla magnetizzazione
  lineare torna attraverso l'inverso dell'integratore: le basse frequenze saturano per prime.

Oversampling Auto a 48 kHz: Diode Clipper 4x, Op-Amp Clipper e Transistor Fuzz 16x, Power Amp 4x (un
circuito risolto non ha antiderivata). Op-amp e fuzz a 16x costano quanto costavano a 8x prima dei
solutori veloci, con 35 e 12 dB di aliasing in meno (tono a 5 kHz: −114 e −81 dB).

## 7. ZHIA

### 7.1 Loudness (`ZHIA/Zhia.h`)

K-weighting ITU-R BS.1770 dal prototipo analogico (libebur128), valido a ogni fs:
shelf f₀ = 1681.974450955533 Hz, G = 3.999843853973347 dB, Q = 0.7071752369554196,
V_b = V_h^0.4996667741545416; passa-alto f₀ = 38.13547087602444 Hz, Q = 0.5003270373238773.
A 48 kHz riproduce i coefficienti della norma (b = [1.53512485958697, −2.69169618940638,
1.19839281085285], a = [1, −1.69065929318241, 0.73248077421585]). Momentary 0.4 s, short-term
3 s; il render offline calcola la loudness integrata con gating assoluto −70 LUFS e relativo
−10 LU.

### 7.2 Budget armonico (HBC)

Energia generata pesata relativa al riferimento, che approssima E_h = Σ_k w_k |H_k|² con un filtro
di pesatura W applicato a d (somma dei canali):

```
E_d = media_200ms[(W·d)²],   E_r = media_200ms[r²],   ρ = 10·log10(E_d) − 10·log10(E_r)   (dB)
```

Pesature: Flat (nessuna), Presence (campana 2.5 kHz +6 dB), Harshness (shelf 3 kHz +6 dB e campana
6 kHz +4 dB), Low End (shelf 200 Hz +9 dB), Air (shelf 9 kHz +9 dB). Controllo una volta per
sotto-blocco (dt = n/fs), con budget B (Conservative B − 3 dB, Creative B + 6 dB):

```
se agisce:  eccesso = ρ − B;  R += 20·eccesso·dt  (eccesso > 0)   altrimenti  R −= 6·dt;   0 ≤ R ≤ 24 dB
se non agisce (Manual, Assisted, budget off):  R −= 24·dt fino a 0
```

R (dB) si sottrae al drive di tutti i moduli. Misura: budget −30 dB → −30.78 dB ottenuti (−0.92 dB
senza budget), riduzione 21.5 dB; in Manual riduzione 0.

### 7.3 Conflitti spettrali (SCM)

Splitter sottrattivo a 4 regioni (<250 Hz, 250-2k, 2-6k, >6k) le cui parti sommano esattamente al
segnale, applicato a d e a r. Per regione, con potenze mediate nel tempo:

```
x = 10·log10(E_d) − 10·log10(E_r) − soglia          (eccesso, dB)
Guard:  g = −0.5 · max(0, x)       Strict: g = −0.75 · max(0, x)       g ≥ −24 dB
```

Il guadagno di regione segue g con attacco e rilascio (frequenza di controllo) e si applica solo
alla regione di d; Monitor misura e mostra l'eccesso senza agire.

### 7.4 Transienti (TIE) e dinamica (DHEE)

Rivelatore: rapporto tra inviluppo veloce e lento. Preserve/Balanced: drive ridotto e dry mescolato
sui transienti (dry allineato dal ritardo `transientDelay`); Punch/Aggressive/Destroy: drive
aumentato. DHEE: offset di drive per attacco, sustain, livello basso (relativo al massimo recente) e
guardia di picco, calcolati a frequenza di controllo per canale.

### 7.5 Ricostruzione (HRE)

```
out = r + H·LP_preserve(EQ_armonico(SCM(d)))      H = Harmonics (0-200 %)
```

Low Preserve: passa-alto Butterworth su d (le componenti generate sotto la frequenza vengono
rimosse; il basso resta lineare come in ingresso).

### 7.6 Mascheramento psicoacustico (PMM, v0.3.0, `ZHIA/Perception.*`)

Ogni N/2 campioni (N = 1024 a 48 kHz) spettri con finestra di Hann di tre flussi, sommati in potenza sui
canali: il riferimento lineare r (il mascheratore), le componenti generate prima del Conflict Guard e
quelle misurate dal budget. Energie nelle 25 bande critiche (tabella di Zwicker, 0-24 Bark, l'ultima fino a
20 kHz: sopra non si sente nulla), in unità di valore quadratico medio. Soglia per banda:

```
S_k = Σ_j SF(z_k − z_j)·E_r,j / Σ_j SF(z_k − z_j)            SF: Schroeder et al. (1979), in dB
SF(Δz) = 15.81 + 7.5(Δz + 0.474) − 17.5 √(1 + (Δz + 0.474)²)
O_k = α(14.5 + k) + (1 − α)·5.5 dB, α = min(SFM_dB / −60, 1)    tonalità di Johnston (1988), SFM del riferimento
T_k = max(S_k·10^{−O_k/10}, ATH_k, T_k(t−1)·10^{−2.5·Δt/0.01})
```

ATH di Terhardt con un seno a fondo scala = 100 dB SPL; mascheramento in avanti: la soglia scende al
massimo di 25 dB in 100 ms. La parte udibile del generato in una banda è max(0, E_d,k − T_k) (come il
rapporto rumore/maschera di NMR e PEAQ). Totali mediati su 200 ms: il budget usa Σ w_k·max(0, E_d − T)/Σ E_r
(w_k = |W(f_k)|² della pesatura scelta, calcolata dalla risposta all'impulso dei filtri del profilo), il
Conflict Guard le stesse quantità per regione. Con Masking spento il motore è identico al bit alla v0.2.0.

### 7.7 Riconoscimento della sorgente (SRC, v0.3.0)

Frame di N = 2048 campioni (Hann, salto N/2, zero padding a 2N per un'autocorrelazione lineare) del mono
d'ingresso, a circa 48 kHz (sopra 64 kHz filtro passa-basso Butterworth del 4° ordine a 20 kHz e
decimazione). Per ogni frame sopra −60 dBFS: livello, centroide, roll-off 85 %, quote sotto 200 Hz e sopra
4 kHz, flatness 100 Hz-8 kHz, flusso su 40 bande logaritmiche (40 Hz-16 kHz), quota di frame con attacco
(flusso > 3 dB), forza e fondamentale dell'autocorrelazione normalizzata (divisa per quella della finestra,
60 Hz-1 kHz), quota di frame intonati, profilo su 8 ottave, modulazione sillabica del livello (passa-banda
2-8 Hz alla frequenza dei frame). Medie esponenziali con correzione della polarizzazione su circa 3 s: 21
caratteristiche, standardizzate, regressione logistica multinomiale (5 classi). Addestramento:
`scripts/train_source_classifier.py`, con le caratteristiche calcolate dallo stesso codice C++
(`zdist_features`), sul train delle anteprime MUSDB18 e su voce asciutta (canto e parlato, un terzo dei
cantanti e degli speaker esclusi). Accuratezza sul test MUSDB18: 90.8 % (bilanciata 90.8 %); voci mai
sentite: 89.9 %. Isteresi: la classe cambia solo se la nuova supera la corrente di 0.15.

## 8. Multibanda e stereo

- Crossover Linkwitz-Riley LR4/LR8 ad albero con compensazione all-pass (somma LR4 = all-pass del
  2° ordine, Q = 1/√2): somma piatta entro 5.9e−7 dB per 1-8 bande (misura).
- M/S: M = (L + R)/2, S = (L − R)/2, decodifica esatta (trasparenza < 1e−6).
- Harmonic Spread: offset del punto di lavoro speculare tra i canali (+β, −β): le armoniche pari
  si decorrelano e allargano l'immagine senza decorrelazione casuale.

## 9. Modulazione (v0.3.0, `Engine/Modulation.*`)

Sorgenti: LFO 1 (anche le sue mandate dirette di drive, mix e bias), LFO 2, inviluppo, step sequencer,
velocity, gate (5 ms), nota ((n − 60)/24). Orologio in battute: in riproduzione ppq dell'host ancorato
all'indice assoluto del campione (ppq₀ = ppq − n·bpm/60/fs, ri-ancorato su salti e cambi di tempo), da
fermo libero al tempo dell'host: il risultato non dipende dalla dimensione dei blocchi. LFO sincronizzati:
fase = frac((battute − origine)/durata); sequencer: passo = ⌊pos⌋, con glide nella frazione finale g del
passo (smoothstep). Retrigger MIDI: fasi a zero, origine = battuta della nota.

Matrice: 8 slot, destinazioni = 211 parametri continui senza effetti strutturali (lista congelata,
nuove destinazioni solo in coda). Ogni 32 campioni:

```
u = clamp(norm_p(v_host) + amount·s, 0, 1),   v = denorm_p(u)
```

con norm_p la mappatura della manopola (skew di JUCE: u = x^skew, skew = ln 0.5 / ln((c − min)/(max − min))).
Morph A/B/C: per i parametri continui interpolazione nello spazio della manopola (A a 0, B a ½, C a 1),
per scelte e interruttori il più vicino (soglie ¼ e ¾); gli snapshot arrivano al thread audio da una casella
senza lock (stati 0 libero, 1 in scrittura, 2 pronto, 3 in lettura). I parametri effettivi passano per lo
stesso percorso dell'host (cambi strutturali compresi). Senza slot attivi e senza morph il motore è quello
della v0.2.0, bit per bit.

## 10. Prestazioni, analisi e misure (v0.3.0)

- **Bande in parallelo**: ogni sotto-blocco di 32 campioni le bande sono lavori indipendenti presi con un
  compare-and-swap su una parola (generazione, numero, indice); ogni banda scrive solo i propri buffer e la
  somma è in ordine fisso: uscita identica al bit con o senza thread (test con blocchi casuali e cambi di
  struttura). Fino a 3 worker, alla priorità del thread dell'host. Dentro una chiamata un worker senza lavoro
  attende in modo attivo per circa 20 µs (contatore del processore), poi dorme sulla parola dei lavori: la
  pubblicazione dei lavori lo sveglia, e il thread dell'host notifica solo se qualcuno dorme. Il
  dormiente annuncia il sonno e poi rilegge la parola, quindi una pubblicazione nel frattempo non va
  persa. Se per 16 chiamate di fila il thread dell'host aspetta più di 1.5 volte il tempo in cui lavora,
  i worker restano fermi per 512 chiamate e poi vengono ritentati.
- **Crossover a fase lineare a bassa latenza**: stessa divisione sottrattiva con FIR di 511 coefficienti a
  48 kHz (1023 a 96 kHz, 2047 a 192 kHz, Kaiser 70 dB): latenza 255 + 32 campioni contro 992 + 32, transizioni
  circa 400 Hz; somma esatta (1e−12).
- **Qualità offline**: con Max Quality Offline, nel prepare dopo il passaggio dell'host all'offline,
  l'oversampling Auto sale di due stadi dove sovracampiona e il filtro High diventa Ultra.
- **True peak** (BS.1770-4, Annex 2): interpolazione polifase 4x sotto 60 kHz (2x sotto 120 kHz), seno
  finestrato Kaiser, 12 coefficienti per fase, guadagno unitario a DC per fase.
- **Loudness integrata**: blocchi di 400 ms con sovrapposizione 75 %, gate assoluto −70 LUFS e relativo −10 LU,
  istogramma di 0.05 LU (casi EBU Tech 3341 1 e 3: −23.0 LUFS).
- **Vista di analisi**: banda, parte generata di una banda o armoniche di un modulo (percorso del monitor
  in sola lettura: il percorso principale non viene riscritto se non cambiano Harmonics o Low Preserve).

### 10.1 Latenza zero (v0.3.0)

**Shaper.** In modalità standard l'uscita dello shaper ha un ritardo intero di un campione, con o senza
ADAA: parte lineare `s·v[n−1]` e residuo centrato in `n − 1` (media di due medie consecutive). Con
`zeroDelay` la parte lineare è il campione corrente:

    y[n] = g^(−k) [ f'(b) g x[n] + α_e e + α_o o ] / s_n

- senza ADAA i residui `e`, `o` si valutano in `(b[n], v[n])`: lo stadio non ha alcun ritardo;
- con ADAA del primo ordine il residuo è la sola media dell'ultimo intervallo,
  `(F(w_n) − F(w_{n−1})) / (w_n − w_{n−1})`, centrata mezzo campione indietro;
- con ADAA del secondo ordine il residuo è centrato un campione indietro.

La parte lineare coincide quindi con il segnale asciutto: un mix dry/wet non ha filtraggio a pettine, e
solo la parte generata conserva la frazione di campione.

**Moduli e gruppi.** In modalità zero ogni modulo dichiara profondità `K = 0` (nessun riempimento fisso),
salvo ciò che è ritardo per natura: telaio STFT della *FFT Spectral*, centro della linea di wow e
flutter. Gli allineamenti interni che seguivano il ritardo di un campione dello shaper (eccitatore,
stadio di flusso del Driver, trasformatore del Saturator) usano il campione corrente. Il gruppo dichiara
solo `(D + P) / F`: il ritardo di gruppo dei filtri IIR a fase minima non viene compensato, come in un
apparecchio analogico.

**Motore.** Auto → 1x, filtri *Minimum Phase* per i fattori espliciti, niente spinta offline (la
latenza non deve cambiare durante il bounce). Il soffitto d'uscita usa lo shaper senza ritardo e segue la
configurazione udibile: cambia alla fine della dissolvenza strutturale.

**Cabinet.** Con risposta `h` di lunghezza `N` e blocco `B = 32` della convoluzione partizionata (latenza
esattamente `B`):

    y[n] = Σ_{k<B} h[k] x[n−k]  +  Σ_{k≥B} h[k] x[n−k]

Il primo termine si calcola in forma diretta su una linea di `B` campioni scritta due volte (finestra
sempre contigua); il secondo è la convoluzione partizionata di `h[B..N)`, che esce `B` campioni dopo:
proprio l'offset della coda. La somma è la risposta intera senza ritardo. Verifica: stessa risposta
della modalità standard anticipata di 32 campioni, entro 1e−9 del picco.

**Verifica di sistema.** Per ogni configurazione di prova la latenza dichiarata è 0 e il picco della
correlazione incrociata tra ingresso e uscita si sposta esattamente della latenza standard. Restano solo
i ritardi dei filtri che fanno parte del suono, gli stessi della modalità standard.

### 10.2 Tetto della frequenza di elaborazione (v0.3.0)

Fattore esplicito `2^s` alla frequenza `fs`: `s ≤ s_max(fs)`, con `s_max` il massimo tale che
`fs · 2^s ≤ 32 · 48000 = 1.536 MHz`. A 44.1 e 48 kHz `s_max = 5` (nessun cambiamento); a 88.2 e 96 kHz
`s_max = 4`; a 176.4 e 192 kHz `s_max = 3`. Sopra 768 kHz di Nyquist nessuna armonica che possa
ripiegarsi sotto 20 kHz ha ampiezza rilevante (la parte che ripiega dovrebbe superare 1.5 MHz), quindi
il tetto toglie solo costo.

## 11. Clean Chords (v0.4.0, `Chords/ChordSplitter.*`, `Engine/ZhiaEngineChords.cpp`)

**Il problema.** Una curva vede la somma delle note. Con quattro note pari livello circa il 94 % dell'energia di terzo ordine è
intermodulazione (`NEURAL_MATHEMATICS.md` 1): suoni che nell'accordo non ci sono.

**Uscita.** Con `x` ingresso, `T` risposta lineare della catena, `d` parte generata, `u_k` i tre flussi:

```
y = T(x) + (1 − c) d(x) + c · m · Σ_k ρ_k d(u_k / ρ_k)        Σ_k u_k = x
c = manopola · fiducia · apertura
```

- `T(x)` viene sempre dal segnale intero: la parte lineare non passa mai dal separatore. Con `Harmonics` a 0 % l'uscita è la stessa
  con e senza la funzione (provato: errore sotto 1e-6).
- `ρ_k² = P_k / P`, quota di potenza del flusso su 60 ms, minimo 0.01. Ogni flusso colpisce la curva al livello del segnale intero:
  la manopola non abbassa la distorsione. Anche sag, bias dinamico e compressori lavorano così allo stesso punto.
- `m`: pareggio della loudness (pesatura K, 400 ms) fra la parte generata divisa e quella intera, entro ±6 dB.

### 11.1 Il banco di risonatori

```
e[n]   = x[n] − Σ_q Re(r_q z_q[n−1])          r_q = e^{jω_q}
z_q[n] = r_q z_q[n−1] + g_q e[n]              u_1, u_2 = Σ_q m_kq Re z_q ,   u_0 = x − u_1 − u_2
```

Tutti i risonatori condividono l'errore. Ognuno ha guadagno infinito nell'anello sulla propria frequenza, quindi a regime l'errore lì è
nullo: `Re z_q` vale 1 sulla propria parziale e **0 su quelle di tutti gli altri**, a qualunque distanza. Un filtro stretto normale lascia
invece passare le parziali vicine.

- **Somma esatta.** `u_0` è definito per differenza: i flussi sommano all'ingresso qualunque sia la decisione (provato: 1e-14).
- **Nessuna latenza.** La stima costa tempo, il suono no.
- **Non può esplodere.** Con ingresso nullo `V = Σ|z_q|²/g_q` cala a ogni campione: `ΔV = −e² (2 − Σ g_q) ≤ 0`, perché le rotazioni sono unitarie
  e `Σ g_q` resta molto sotto 2.
- **Banda.** `g = 2πB/f_s`, costante di tempo `1/(πB)`. `B` è 0.7 volte la distanza dal vicino, fra 12 e 60 Hz. Per una coppia isolata la
  risposta più rapida senza oscillazione è `B = Δf`.
- **Frequenza.** Rivelatore di fase `θ = −Σ e·Im z / (|z|²/2)` su 32 campioni; `ω += 0.6 (πB/f_s)² · 32 · θ`. Una nota che si muove (vibrato, bending)
  chiede una banda maggiore: `B ≥ 1.6 √(2π h s / 0.15) / π`, con `s` = velocità misurata della fondamentale in Hz/s.

### 11.2 Le decisioni

Ogni 10.7 ms, su un segnale decimato a circa 24 kHz: spettro di 170 ms (separa le parziali vicine) e degli ultimi 85 ms (cosa suona adesso).

1. **Picchi**: parabola sui logaritmi, 55 dB sotto il più forte.
2. **Note**: la candidata con il punteggio migliore `Σ_h 0.84^{h−1} √a_h − buchi` toglie dai picchi ciò che spiega, poi si ricomincia. I buchi nelle prime
   cinque armoniche costano: senza questa regola un accordo Do-Mi-Sol sarebbe scambiato per le armoniche 4, 5, 6 di un Do due ottave sotto.
   Fondamentale e inarmonicità (`f_h = h f_0 (1 + B h²/2)`) si affinano parziale dopo parziale.
3. **Gruppi**: si provano tutte le assegnazioni (al più 3⁷) e si tiene quella di costo minimo: conflitti rimasti dentro un flusso, più il costo di
   spostare ciò che già suona, di lasciare il primo flusso e di separare note che condividono parziali. Conflitto 0 per unisoni, ottave, quinte e
   quarte: i loro prodotti cadono sulla serie di un suono comune più grave. Tutti gli altri intervalli valgono 1.
4. **Parziali quasi coincidenti** di note diverse (per esempio la quinta armonica del Do e la quarta del Mi, 5 Hz di distanza): lo spettro vede un picco
   solo, ma le due note ne prevedono la posizione esatta. Due risonatori con quelle frequenze le separano grazie all'errore comune.

### 11.3 Fiducia

`fiducia = S(1 − E[e²]/E[x²]; 0.35, 0.80)`, medie di 4 ms, discesa 2 ms, salita 20 ms. È la quota di segnale che i risonatori prevedono. Su attacchi,
rumore e note non ancora riconosciute scende a zero e si sente la distorsione di sempre. La funzione non può quindi fare peggio di oggi dove non
capisce il segnale.

Le copie della catena girano solo quando qualche parziale è fuori dal primo flusso. Una nota sola passa identica al bit.

### 11.4 Studio

Tutto ciò che entra nella catena aspetta 85.3 ms, il separatore no: le decisioni arrivano in tempo per l'attacco. La latenza è dichiarata all'host. In
Zero Latency vale sempre Live.

## 12. ADAPT (v0.4.0, `Assist/Adapt.*`)

```
y = g⁻¹ · catena(g · x) · t
```

`g` è il guadagno davanti alla catena, `g⁻¹` lo segue (allineato alla latenza): la parte lineare non cambia, cambia solo quanto si distorce. `t` riporta la
loudness a quella dell'ingresso.

- **Obiettivo**: `G(g) = G_preset`, con `G` = energia generata su energia del riferimento lineare e `G_preset` = il valore misurato quando il preset è stato
  creato (`calibration.generatedDb`; per i preset dell'utente, quello degli ultimi secondi prima del salvataggio).
- **Prima stima**, immediata: `g₀ = −20 LUFS − loudness`, il livello a cui i preset di fabbrica sono stati tarati.
- **Soluzione**: secante dentro un intervallo sulla `G` vera, misurata con il motore sui 3 secondi più energici. Di solito bastano tre rese.
- Se il preset non può arrivare a 12 dB dall'obiettivo (per esempio lavora solo sui lati e la traccia è mono) non si tocca nulla.

Un preset contiene più moduli, bande, circuiti con memoria e controlli automatici: una formula sulla sola curva non basta. Il motore stesso è la formula esatta.

## 13. LISTEN (v0.4.0, `Assist/Listen.*`, `Assist/TasteModel.*`, `Assist/Probe.*`)

### 13.1 Dalla forma d'onda alla prima stima

Per una curva senza memoria basta l'istogramma `p(a)` delle ampiezze (320 classi da mezzo dB):

```
G(g) = 10 log10 ( E[(f(ga) − f'(b) g a − media)²] / E[(f'(b) g a)²] )
```

Il drive che dà la quantità voluta si trova così senza elaborare audio. Il motore lo corregge poi in due o tre rese da 1.6 s.

### 13.2 Cinque coordinate

| Coordinata | Misura | Un'unità |
|---|---|---:|
| quantità | energia generata **udibile** (sopra la soglia di mascheramento) sul riferimento | 6 dB |
| alto | quota di quella energia sopra 2.5 kHz | 5 dB |
| basso | quota sotto 500 Hz | 6 dB |
| ruvidità | modello di Vassilakis sui 24 picchi più forti, uscita meno riferimento | 0.06 |
| densità | fattore di cresta tolto | 2 dB |

Tutte sono relative all'obiettivo scelto: 0 è l'idea dell'obiettivo.

### 13.3 Scelta

36 ricette di partenza, dai quattro motori. Ognuna è portata alla quantità udibile dell'obiettivo (a turno un po' meno e un po' più) con al massimo cinque rese:
secante dentro un intervallo, passi di 9 dB al più, perché il livello udibile sale ripido quando esce dal mascheramento. Chi resta oltre 10 dB sotto la quantità
chiesta non ha materia su cui lavorare in quel suono e non viene proposto.

Punteggio = `−Σ w_j z_j²` (peso per coordinata) più il gusto imparato. Le quattro proposte si scelgono una alla volta con una penalità per quelle già vicine a una
scelta. Poi ciascuna è portata alla loudness dell'ingresso sugli 8 secondi interi.

**Con un riferimento.** Quanto è distorto un disco non si ricava in modo affidabile dal disco. Misurato su sei materiali e sei gradi di distorsione: fattore di
cresta, curtosi, pendenza e piattezza dello spettro cambiano fra una voce e una chitarra più di quanto li cambi la distorsione. Le proposte sono quindi quattro
quantità (−26, −18, −11, −5 dB udibili), dalla leggera alla pesante, ciascuna con la ricetta più vicina al disco per equilibrio tonale (bande di Bark a gruppi di
cinque, differenze limitate a 12 dB) e per fattore di cresta.

### 13.4 Il gusto

`h(z)` è un processo gaussiano con nucleo `exp(−|z−z'|²/2·1.6²) + 0.35² z·z'`: una zona preferita e una direzione ("sempre un po' più scuro"). Una risposta "a è meglio
di b" ha probabilità `Φ((h(a) − h(b) − m) / (√2 · 0.7))`, con `m = 0` per "meglio" e `m = 1` per "molto meglio". Lavorando sulle differenze `δ_i = h(a_i) − h(b_i)` ogni risposta guarda una
sola variabile: la verosimiglianza è separabile e l'approssimazione di Laplace si risolve con pochi passi di Newton (Cholesky di `I + W^½ K W^½`). Al massimo 120
risposte, le più vecchie si dimenticano. Il contributo al punteggio è `2 h / (1 + σ)`: conta quanto è certo.

Il gusto non riordina soltanto: il massimo di "accordo con l'obiettivo + gusto" su una griglia di quantità e brillantezza sposta il punto cercato. Chi trova tutto
troppo distorto riceve proposte meno distorte; chi preferisce armoniche brillanti le riceve con l'EQ armonica inclinata (6.5 dB per unità).

Le coordinate sono relative all'obiettivo, quindi ciò che si impara chiedendo calore vale anche quando si chiede grinta. Nessuna rete, nessun training.

## Aggiunte v0.2.0

**Oversampling IIR a fase minima.** Mezza banda polifase H(z) = 0.5 (A0(z²) + z⁻¹ A1(z²)), sezioni
passa-tutto del primo ordine A(z) = (c + z⁻¹)/(1 + c z⁻¹); coefficienti ellittici in forma chiusa
(nomo q della transizione, serie di Jacobi, come in HIIR). Stadio 0: 10 coefficienti, 108.5 dB, banda
passante fino a 0.45 fs. Il decimatore tiene la fase dispari: il percorso di andata e ritorno è
A0(z)·A1(z), un passa-tutto (nessuna ondulazione), con ritardo a DC Σ (1−c)/(1+c).

**Ultra.** Primo stadio passa-basso FIR (329 coefficienti, Kaiser 120 dB) con banda passante 0.45 fs e
attenuazione da 0.5 fs: nulla tra fs/2 e 0.55 fs si ripiega.

**Kernel SIMD.** y[i] = Σ_k h[k] x[i+k] vettorializzato sulle uscite (SSE2: 8 uscite per passo; AVX2 +
FMA: 16), ogni uscita è la stessa somma ordinata qualunque sia la posizione nel blocco: risultato
indipendente dalla partizione del flusso.

**FFT Spectral.** STFT 1024 punti, Hann in analisi e sintesi, sovrapposizione 75 % (somma 1.5), uscita
esattamente 1024 campioni in ritardo. Per frame: |X_k| ≤ max|X|/drive (clipping spettrale), quantizzazione
in dB (Density), media mobile ±r bin (Shape), traslazione ±24 bin (Bias), fase + rumore (Symmetry),
energia del frame conservata. Omogenea (scalare l'ingresso scala l'uscita esattamente).

**Chebyshev Level Lock.** u = d / e, e = inviluppo di picco di d = g·x (attacco 0.5 ms, rilascio
150 ms, minimo 0.01): y = e · P(u) · g^(−k); i rapporti armonici non dipendono più dal livello.

**Tape Hysteresis (Jiles-Atherton, Ms = 1).**
dM/dH = [(1−c) δ_M (Man − M)/((1−c) δ k − α (Man − M)) + c Man'] / (1 − c α Man'),
Man = L(Q), Q = (H + αM)/a, L = Langevin; RK4 nel campo (lineare nel campione). Il bias AC è modellato
come miscela verso la curva anisteretica (Bias: 0.6 … 1.0). Wow e flutter: ritardo modulato (centro
1.5 ms, due parziali lente e due veloci) identico su tutti i percorsi, quindi anche sul riferimento.

**Triode (WDF).** Stadio a catodo comune 12AX7 (B+ 250 V, Rp 100 k, Rk 1.5 k ∥ Ck 22 µF, accoppiamento
7.2 Hz), modello di Koren. Albero WDF: adattatore serie (sorgente resistiva, rete di catodo come
adattatore parallelo di Rk e del condensatore bilineare) con il tubo come radice; Vk è lineare nell'onda
riflessa della radice, quindi l'equazione della radice si risolve in modo implicito (Newton con derivate
analitiche). Uscita normalizzata dal guadagno ai piccoli segnali. Il riferimento lineare contiene la
mensola di catodo (1 + sτ)/(1 + K + sτ), τ = Rk Ck, K = (gm + 1/rp) Rk/(1 + Rp/rp), e il passa-alto
d'accoppiamento: null −116 dB.

**EQ grafica.** Campane SVF a Q costante sui centri ISO 1/3 ottava; modalità Accurate: iterazioni di
Jacobi g_i += 0.8 (target_i − risposta_i) sulle magnitudini esatte finché l'errore ai centri è < 0.01 dB.

**Cabinet.** Convoluzione partizionata uniforme (blocchi 32, FFT 64), latenza 32 campioni; risposte
sintetiche (cascata minima fase: passa-alto, risonanza, break-up, notch del microfono, passa-basso
ripido) normalizzate a 0 dB a 800 Hz.
