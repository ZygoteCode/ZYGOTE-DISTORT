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

## 8. Multibanda e stereo

- Crossover Linkwitz-Riley LR4/LR8 ad albero con compensazione all-pass (somma LR4 = all-pass del
  2° ordine, Q = 1/√2): somma piatta entro 5.9e−7 dB per 1-8 bande (misura).
- M/S: M = (L + R)/2, S = (L − R)/2, decodifica esatta (trasparenza < 1e−6).
- Harmonic Spread: offset del punto di lavoro speculare tra i canali (+β, −β): le armoniche pari
  si decorrelano e allargano l'immagine senza decorrelazione casuale.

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
