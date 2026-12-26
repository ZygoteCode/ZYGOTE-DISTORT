# ZYGOTE DISTORT — Matematica dello studio sulle reti neurali

Allegato di `NEURAL_STUDY.md`. Tutto ciò che segue è ricavato su carta: nessuna prova è stata completata,
nessuna rete è stata addestrata. Dove un'ipotesi semplifica la realtà, è scritto. Le fonti dei dati pubblicati
sono nelle note in `research/research_notes/Reti neurali per la distorsione/`.

## 1. Quanto della distorsione è intermodulazione

Un segnale è una somma di note o strumenti indipendenti, `u = Σ u_i`, con potenze `p_i` (somma 1). Una curva
senza memoria genera componenti di ordine 2, 3, 4… Quanta di questa energia nasce da una sola sorgente
(armoniche) e quanta dall'interazione fra sorgenti (intermodulazione)?

### 1.1 Segnali densi

Se ogni sorgente è localmente gaussiana (molte parziali o rumore), la curva si sviluppa in polinomi di Hermite:
`d(u) = Σ_{m≥2} (c_m/m!) He_m(u)`. Per una somma vale lo sviluppo multinomiale

```
He_m(Σ √p_i z_i) = Σ_{|α|=m} (m!/α!) Π_i p_i^{α_i/2} He_{α_i}(z_i)
```

i cui termini sono ortogonali, con varianza `m! · (m!/α!) Π p_i^{α_i}`. Il termine è "pulito" solo se tutto l'ordine
viene dalla stessa sorgente (`α = m·e_i`). Quindi

```
quota armonica dell'ordine m:   S_m = Σ_i p_i^m
quota di intermodulazione:      1 − S_m
```

Lettura: il prodotto di ordine m estrae m volte una sorgente a caso, secondo la potenza. È pulito solo se
estrae sempre la stessa.

| Sorgenti di pari livello | ordine 2: intermodulazione | ordine 3: intermodulazione |
|---:|---:|---:|
| 1 | 0 % | 0 % |
| 2 | 50 % | 75 % |
| 3 | 67 % | 89 % |
| 4 | 75 % | 94 % |
| 6 | 83 % | 97 % |

Esempio di un mix con potenze 35 / 30 / 20 / 15 % (batteria, basso, altro, voce): `S_2 = 0.275`, `S_3 = 0.081`. Circa il
72 % dell'energia di ordine 2 e il 92 % di quella di ordine 3 è interazione fra strumenti.

### 1.2 Seni puri

Conteggio esatto per una curva cubica e N seni uguali a frequenze incommensurabili. In unità di `a⁶/2`: ogni
terza armonica vale 1/16, ogni prodotto `2f_i ± f_j` vale 9/16 (sono `2N(N−1)`), ogni prodotto `f_i ± f_j ± f_k` vale
9/4 (sono `4·C(N,3)`).

| N | armoniche | intermodulazione | quota armonica |
|---:|---:|---:|---:|
| 2 | 0.125 | 2.25 | 5.3 % |
| 3 | 0.1875 | 15.75 | 1.2 % |
| 4 | 0.25 | 49.5 | 0.5 % |
| 6 | 0.375 | 213.75 | 0.18 % |

I due casi estremi dicono la stessa cosa: distorcendo un accordo o un mix, quasi tutto ciò che si genera è
intermodulazione, non armoniche.

**Limite.** È un bilancio di energia, non di udibilità: parte dell'intermodulazione è mascherata, parte cade su
parziali già presenti ed è consonante. La quota udibile va misurata (prova G0 in `NEURAL_STUDY.md`).

## 2. Partizione dell'unità

Il segnale si divide in K flussi con pesi che sommano a uno in ogni punto tempo-frequenza:

```
x = Σ_b x_b      u_k = Σ_b M_kb(t) x_b      M_kb ≥ 0,  Σ_k M_kb = 1      ⇒  Σ_k u_k = x
y = r(x) + Σ_k d(u_k; g_k)
```

`r(x)` è la parte lineare, calcolata dall'ingresso intero come oggi; `d` è la parte generata di ogni flusso.

**Proprietà 1: la rete non può rovinare il suono pulito.** `r(x)` non dipende da M. Qualunque errore della rete tocca
solo le componenti generate. A drive nullo l'uscita è esatta con qualunque maschera. È la differenza rispetto a
un separatore di sorgenti, i cui errori si sentono direttamente.

**Proprietà 2: ritorno sicuro.** Con `M = e_1` (tutto nel primo flusso) il motore è quello di oggi. Una manopola o la
confidenza della rete `c ∈ [0,1]` danno `M(c) = (1−c)·e_1 + c·M`: il caso peggiore è il plugin attuale.

**Proprietà 3: uscita limitata.** Ogni curva è limitata e i flussi sono combinazioni convesse: non può esplodere.

### 2.1 Guadagno teorico

A parità di livello generato, con flussi riportati allo stesso livello normalizzato (`g_k ∝ 1/√P_k`, `P_k` = potenza del
flusso k):

```
S_m(partizione) = Σ_k P_k^{1−m} Σ_{i∈k} p_i^m
```

Per N sorgenti uguali in K flussi uguali: `S_m = (N/K)^{1−m}`. Rapporto fra intermodulazione e armoniche, ordine 3:

| Note | 1 flusso | 2 flussi | 3 flussi | una nota per flusso |
|---:|---:|---:|---:|---:|
| 4 | +11.8 dB | +4.8 dB | — | nessuna |
| 6 | +15.4 dB | +9.0 dB | +4.8 dB | nessuna |

### 2.2 Quanti flussi servono davvero

Non tutte le coppie danno fastidio. I prodotti di due note con rapporto semplice cadono sui multipli del massimo
comune divisore delle frequenze:

- **ottava (1:2)**: tutti i prodotti stanno sulla serie armonica della nota bassa, quindi sono consonanti;
- **quinta (2:3)**: cadono sulla serie della fondamentale un'ottava sotto. È il motivo per cui i power chord
  funzionano. In temperamento equabile lo scarto è 0.0034·f₁, meno di 1 Hz fino a C4;
- **terza maggiore (4:5)**: la serie comune sta due ottave sotto (prodotti fitti) e il temperamento sposta
  `5f₁` e `4f₂` di 0.04·f₁: 3 Hz sul Mi basso, 10 Hz su C4. Qui nasce il fango.

Quindi basta separare le note che non sono in rapporto di ottava o quinta:

| Accordo | gruppi senza conflitto | flussi |
|---|---|---:|
| power chord | {1, 5, 8} | 1 |
| triade maggiore o minore | {1, 5} {3} | 2 |
| settima maggiore | {1, 5} {3, 7} | 2 |
| minore settima | {1, 5} {♭3, ♭7} | 2 |
| settima di dominante | {1, 5} {3} {♭7} | 3 |

**K = 3 copre quasi tutta la musica**, e la spesa di CPU è al massimo tre volte quella dei moduli.

### 2.3 Quanto deve essere brava la rete

Una frazione ε della potenza di una sorgente finisce nel flusso sbagliato (`ε = 10^(−SIR/10)`). La quota pulita diventa
`(1−ε)^m + ε^m ≈ 1 − mε`. Ordine 3, contro il 94 % di intermodulazione di quattro sorgenti non separate, con flussi
riportati allo stesso livello generato:

| Interferenza residua | ε | intermodulazione | riduzione |
|---:|---:|---:|---:|
| 6 dB | 0.25 | 56 % | −2.2 dB |
| 10 dB | 0.10 | 27 % | −5.4 dB |
| 15 dB | 0.032 | 9 % | −10 dB |
| 20 dB | 0.010 | 3 % | −15 dB |

La stessa formula applicata alle separazioni pubblicate:

| Sistema | separazione | riduzione prevista |
|---|---|---:|
| musica in tempo reale, 23 ms | SDR 4.5-5.2 dB | circa −1.5 dB |
| musica, 92 ms | SDR 7.8 dB | −3.5 dB |
| musica, offline | SDR 9.6 dB | −5 dB |
| sei corde di chitarra, offline | SIR 16.6 dB | −11.6 dB |
| pickup esafonico reale | circa −30 dB | −25 dB |

L'SDR conta anche errori diversi dall'interferenza, quindi le prime tre righe sono prudenti. Un costruttore di pedali
esafonici chiede almeno −20 dB di diafonia.

**Conseguenza sul progetto, prima di ogni training:** separare gli strumenti di un mix in tempo reale non vale la spesa.
Separare le note di un accordo con una finestra lunga sì.

### 2.4 Risoluzione e ritardo

Per separare due parziali distanti Δf con una finestra di Hann serve circa `4/Δf` (lobi disgiunti), `2/Δf` se la rete usa
anche la storia. Terza maggiore sul Mi basso: Δf = 21 Hz, quindi 190 ms o 95 ms. Su C4: 68 Hz, quindi 59 o 29 ms. Sotto
10 ms non si separano le note di un accordo: nessuna rete può aggirare questo limite.

**Versione dal vivo a ritardo zero.** Si paga il ritardo della decisione, non quello del suono. I flussi 2…K sono banchi
di risonatori stretti accordati sulle parziali scelte, il primo flusso è la differenza:

```
u_k = Σ_{q∈k} Re z_q[n]     z_q[n] = (1−ρ) x[n] + ρ e^{iω_q} z_q[n−1]     u_1 = x − Σ_{k≥2} u_k
```

(con `z_q` normalizzato a guadagno 1 e fase 0 in `ω_q`). La somma è esattamente x, senza latenza. Con banda di 12 Hz il
risonatore si carica in circa 26 ms: l'attacco resta tutto nel primo flusso e suona come oggi, la coda dell'accordo si
pulisce. Una parziale a 60 Hz di distanza passa attenuata di circa 20 dB, cioè nella zona utile della tabella 2.3.

## 3. Il costo da minimizzare

I nodi sono le parziali (o le bande) del frame, con ampiezza `a_p` e frequenza `f_p`. Con maschere `m_kp` (somma 1 su k), un
prodotto generato da due o tre parziali viene moltiplicato in ampiezza per

```
c_pq = Σ_k m_kp m_kq          c_pqr = Σ_k m_kp m_kq m_kr
```

che vale 1 se le parziali stanno tutte nello stesso flusso, 0 se sono divise. Il costo confronta l'intermodulazione rimasta
con le armoniche che si vogliono tenere:

```
I_2 = Σ_{p≠q} c_pq² E_pq u(f_pq)          H_2 = Σ_p c_pp² E_pp
I_3 = Σ_{p,q,r non uguali} c_pqr² E_pqr u(f_pqr)      H_3 = Σ_p c_ppp² E_ppp
J(M) = Σ_t [ Σ_m v_m · 10·log10( I_m / H_m )
             + λ_s Σ_p a_p² ‖m_p(t) − m_p(t−1)‖²  +  λ_1 Σ_p a_p² (1 − m_1p(t)) ]
```

(`v_m` = quota dell'ordine m generata dalla curva scelta.)

- **rapporto I/H per ogni ordine, non I da sola.** Con maschere tutte uguali a 1/K ogni prodotto scende, armoniche comprese:
  minimizzare solo l'intermodulazione premierebbe una rete che si limita a distorcere meno. Nel rapporto, preso ordine per
  ordine, questa scorciatoia non rende nulla;
- **termini a tre parziali.** I prodotti `f_p + f_q − f_r` sono i più energici negli accordi (paragrafo 1.2) e un costo fatto di
  sole coppie non li vede;
- **`λ_s`**: ogni cambio di flusso è una modulazione udibile, quindi costa;
- **`λ_1`**: se non c'è niente da guadagnare, tutto resta nel primo flusso e il suono è quello di oggi.

`u(f)` pesa quanto dà fastidio un prodotto, secondo la distanza Δ dalla parziale presente più vicina:

- Δ sotto circa 1 Hz: innocuo, si fonde con la parziale;
- Δ di pochi hertz: battimento lento, probabilmente il caso peggiore. Con 171 ascoltatori la gradevolezza degli accordi
  distorti segue la fluttuazione spettrale (r = −0.90) molto più della ruvidità classica (−0.41 e −0.56);
- Δ di decine di hertz: ruvidità;
- Δ grande: nota estranea, che si sente facilmente se non è mascherata.

La forma di `u` va tarata sull'ascolto, insieme alla soglia di mascheramento del plugin. Le parziali della stessa nota generano
prodotti sulla propria serie, quindi pesano quasi zero: **il costo scopre le note da solo**, senza stimarne l'altezza.

Con sole coppie e maschere intere il problema è un Max-K-Cut, parente dell'assegnazione delle frequenze radio senza
intermodulazione; il rilassamento sul simplesso è già usato per questo tipo di tagli. J è derivabile, non richiede etichette e si
calcola sugli spettri, senza generare audio. Il problema esatto è NP-difficile: la rete impara a risolverlo in un passo e con
continuità nel tempo. Prima della rete va provato l'algoritmo classico (assegnazione golosa e scambi locali): se basta quello, la
rete non serve.

**Obiettivo esatto quando ci sono le sorgenti.** Per due registrazioni qualsiasi, `f(a+b) − f(a) − f(b)` è esattamente ciò che
creano insieme. Serve per la rifinitura e per l'esame.

**Origine.** Le parti sono note: maschere che sommano all'ingresso, distorsione per gruppi di modi, Max-K-Cut, spettri in forma
chiusa. Nelle ricerche fatte non è comparsa la loro unione: assegnare le parziali a distorsori paralleli minimizzando
l'intermodulazione udibile. Non è una prova che non esista.

## 4. Prevedere la distorsione senza calcolarla

### 4.1 Livello generato, esatto

Per una curva senza memoria basta l'istogramma `p(a)` delle ampiezze del materiale (dopo i filtri d'ingresso), qualunque
sia la statistica del segnale:

```
c(g)   = ∫ a f(ga)/g p(a) da / ∫ a² p(a) da            guadagno della parte lineare
E_d(g) = ∫ [f(ga)/g − c(g) a]² p(a) da                  potenza generata
```

Sono due prodotti scalari su qualche centinaio di punti. Il drive che dà un livello generato voluto si trova con pochi
passi di Newton: per le curve che saturano `E_d(g)/c(g)²` cresce con g; per quelle che piegano serve una griglia di drive.
Così si possono valutare migliaia di combinazioni di algoritmo e drive senza elaborare audio.

**Uso immediato, senza reti:** ogni preset di fabbrica contiene già il livello generato misurato quando è stato creato
(`calibration.generatedDb`). Il plugin può riportare quel livello sul materiale dell'utente, invece di riusare un drive tarato
su un segnale di riferimento.

### 4.2 Spettro generato, approssimato

Con densità spettrale normalizzata `S(f)` e coefficienti di Hermite `c_m(gσ)` della curva:

```
S_d(f) = Σ_{m≥2} (c_m² / m!) S^{*m}(f)        S^{*m} = convoluzione di S con sé stessa m volte
```

Vale per materiale denso (mix, accordi, rumore). Su una nota sola le parziali sono agganciate in fase e l'errore cresce.
I moduli con memoria (nastro, sag, fuzz, trasformatore) non rientrano: per loro serve una correzione, che è un compito
adatto a una rete piccola:

```
bande_generate = formula(4.2) + rete(descrittori del materiale, parametri)
```

L'insegnante è il motore stesso, quindi i dati sono illimitati e senza problemi di licenza. Con la rete spenta resta la
formula: la previsione peggiora ma non crolla.

**Uso in ZHIA:** oggi il budget misura il generato su 200 ms e corregge a 20 dB al secondo. Una previsione dallo spettro
d'ingresso permetterebbe di correggere il drive nello stesso istante.

## 5. Imparare il gusto con poche risposte

La separazione esatta fra parte lineare `r` e generata `g`, che il plugin possiede già, riduce qualunque regolazione a poche
coordinate percettive:

```
φ = ( quanto: loudness di g non mascherata da r,  asprezza aggiunta,  battimenti aggiunti,  calore )
```

Il modello del gusto lavora in questo spazio, non sui 300 parametri. Preferenza fra due proposte a e b:

```
P(a ≻ b) = Φ( (h(φ_a) − h(φ_b)) / (√2 σ) )       h ~ processo gaussiano con media iniziale dall'intento scelto
```

La coppia successiva è quella che riduce di più l'incertezza sul massimo. Con quattro coordinate bastano 10-20 confronti, il
numero trovato negli studi sugli apparecchi acustici, e non cresce con il numero di algoritmi. Le risposte graduate ("molto
meglio") informano più di una scelta secca. Non c'è training: il modello è un calcolo chiuso su poche decine di punti.

Il beneficio atteso è reale ma non enorme: in quegli studi +6.5 punti su 100 rispetto alla regolazione automatica, e qualcuno
non converge mai. Per questo la regolazione attuale resta sempre fra le proposte e la ricerca si ferma se le risposte si
contraddicono.

## 6. Allievi stabili per i circuiti

Un circuito risolto a 64x (l'insegnante) viene imitato da una rete a stati che gira a 1x-2x:

```
h[n+1] = Λ h[n] + B σ̄(v_n, v_{n−1})       v_n = W h[n] + V x[n] + b(θ)       Λ diagonale, |λ_i| ≤ ρ < 1
y[n]   = rail · tanh((C h[n] + D x[n]) / rail)
σ̄(v, v') = (Σ(v) − Σ(v')) / (v − v'),   Σ' = σ      attivazione con antiderivata (ADAA dentro la rete)
```

`θ` sono le manopole. L'insegnante viene limitato in banda prima della decimazione, quindi l'obiettivo è privo di aliasing. **Da
solo non basta:** in letteratura otto reti su otto hanno prodotto aliasing udibile, anche quelle addestrate su registrazioni di
pedali veri, perché lo crea la rete stessa. Servono l'attivazione con antiderivata a 2x, oppure una rifinitura su sinusoidi
pulite, che costa 3-6 dB di precisione.

Bias del fuzz e sag cambiano in secondi. Una rete più larga non li impara (errore 0.505 contro 0.502); un percorso lento
separato sì (0.279). Quindi lo stato si divide in una parte veloce e una lenta, aggiornata ogni 32 campioni, che modula la
veloce.

**Stabilità garantita.** σ̄ è la media di σ fra i due argomenti: le due pendenze sono positive e la loro somma non supera 1.
Se in norma infinito `ρ + ‖B‖·‖W‖ < 1`, il sistema è contrattivo: due stati iniziali diversi convergono, quindi nessuna deriva, nessuna
esplosione, nessuna dipendenza dal passato lontano. La condizione si impone con una riparametrizzazione dei pesi, non con
una penalità. L'uscita è comunque limitata dalle tensioni di alimentazione.

**Attenzione:** la condizione è sufficiente, non necessaria, e restringe la rete. Le memorie lente (sag, spostamento di bias)
richiedono |λ| vicino a 1 e lasciano poco margine al termine non lineare. Va provata contro la stessa rete senza vincolo.

**Costo stimato.** Una rete ricorrente da 24 stati costa circa 2500 moltiplicazioni per campione e canale: a 48 kHz sono 0.12
miliardi al secondo. È una stima di conteggio, non una misura.
