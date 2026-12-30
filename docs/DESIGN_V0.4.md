# ZYGOTE DISTORT 0.4.0 — Progetto: Clean Chords, ADAPT, LISTEN

30 dicembre 2026. Ordine del proprietario: le tre idee promosse dallo studio (`NEURAL_STUDY.md`), fatte al meglio, provate,
pubblicate e installate. Vincolo: nessuna regressione. A funzioni spente l'uscita resta identica al bit alla 0.3.0.
Nessuna rete e nessun training in questa versione.

## 1. Clean Chords (accordi puliti)

- Il segnale si divide in 3 flussi che sommano esattamente all'ingresso. Ogni flusso passa da una copia della catena; si somma solo
  la parte generata. La parte lineare viene dalla catena di sempre, calcolata sull'ingresso intero.
- Uscita: `y = T(x) + (1-c) d(x) + c * kappa * somma_k rho_k d(u_k / rho_k)`, con `c` = manopola, `rho_k` = radice della quota di
  potenza del flusso (ogni flusso colpisce la curva allo stesso livello del segnale intero), `kappa` = pareggio di loudness della
  parte generata. A `c = 0` il motore è quello di oggi.
- Divisione nel dominio del tempo, senza latenza: banco di risonatori con errore in comune (osservatore). A regime ogni risonatore
  vale 1 sulla propria parziale e 0 sulle altre; il residuo (rumore, attacchi) resta nel primo flusso.
- Chi decide: picchi dello spettro -> note (più altezze insieme) -> gruppi. Ottave, quinte e quarte restano insieme, terze, seste,
  seconde e settime vanno in flussi diversi.
- Due modi: Live (0 campioni di latenza in più) e Studio (circa 85 ms, le decisioni arrivano in tempo per l'attacco).

## 2. ADAPT

- Un guadagno `adapt` prima della catena e il suo inverso dopo: la parte lineare non cambia, cambia solo quanto si distorce.
- Obiettivo: il livello generato misurato quando il preset è stato creato (`calibration.generatedDb`).
- Prima stima immediata dal livello del segnale, poi correzione con il motore vero, in sottofondo, sugli ultimi secondi suonati.
- Il risultato è un parametro normale, salvato nella sessione. Non si muove mai da solo durante il brano.

## 3. LISTEN

- 8 secondi di segnale attivo, un obiettivo (calore, grinta, densità, presenza, distruzione, oppure un riferimento).
- 36 ricette di partenza. L'istogramma delle ampiezze dà la prima stima del drive, il motore vero la corregge e misura; 4 proposte
  diverse a pari loudness. Con un riferimento: quattro quantità, dalla leggera alla pesante.
- Gusto: processo gaussiano sulle risposte, che sposta anche quantità e brillantezza cercate; coordinate percettive relative all'obiettivo, salvato in Documenti\ZYGOTE DISTORT.

## 4. Altro in questa versione

- Via i 2080 parametri "MIDI CC" che il wrapper VST3 mostrava all'host.
