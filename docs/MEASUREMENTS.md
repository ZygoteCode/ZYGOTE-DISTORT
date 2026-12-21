# ZYGOTE DISTORT - Misure

Generato da `scripts/measure.py` il 2026-12-20 (Windows-10-10.0.26200-SP0, Python 3.11.9). Ogni numero viene da un render del motore reale (`zdist_render`, blocchi da 512 campioni, 48 kHz) analizzato con FFT a 65536 punti, campionamento coerente (finestra rettangolare, toni su bin dispari). Protocollo: `docs/MEASUREMENT_PROTOCOL.md`.

Definizioni: **THD** = energia delle armoniche sotto Nyquist rispetto alla fondamentale; **inarmonico** = energia sotto 20 kHz che non e' fondamentale, armonica o DC (alias, intermodulazione, rumore), rispetto alla fondamentale; con un tono a 5000 Hz e' dominato dall'aliasing. La tabella 1 riporta anche l'inarmonico a banda piena (fino a Nyquist): tra 20 e 24 kHz compaiono prodotti dovuti alla banda di transizione dei filtri half-band attorno a Nyquist (per esempio H5 = 25 kHz di un tono a 5 kHz si ripiega a 23 kHz), indipendenti dal fattore di oversampling. **n/a**: nessuna fondamentale in uscita (raddrizzamento a onda intera: solo armoniche pari, l'ottava sopra), quindi i rapporti non hanno senso.

## 1. Aliasing contro oversampling e ADAA

Tono 5000.2 Hz a -6 dBFS, drive +18 dB, solo il modulo Distortion. Grafico: `measurements/aliasing_vs_oversampling.svg`.

![Aliasing contro oversampling](measurements/aliasing_vs_oversampling.svg)

| Tipo | OS | ADAA | THD (dB) | Inarmonico < 20 kHz (dB) | Inarmonico banda piena (dB) | Latenza (campioni) |
|---|---|---|---:|---:|---:|---:|
| Hard Clip | 1x | off | -10.3 | -20.8 | -15.0 | 5 |
| Hard Clip | 2x | off | -10.3 | -34.6 | -31.8 | 67 |
| Hard Clip | 4x | off | -10.3 | -50.6 | -36.9 | 74 |
| Hard Clip | 8x | off | -10.3 | -61.6 | -37.1 | 77 |
| Hard Clip | 16x | off | -10.3 | -71.0 | -37.2 | 78 |
| Hard Clip | 32x | off | -10.3 | -85.9 | -37.2 | 79 |
| Hard Clip | 1x | on | -18.9 | -38.4 | -37.8 | 5 |
| Hard Clip | 2x | on | -12.3 | -56.1 | -41.6 | 67 |
| Hard Clip | 4x | on | -10.8 | -75.3 | -38.3 | 74 |
| Hard Clip | 8x | on | -10.4 | -94.3 | -37.4 | 77 |
| Hard Clip | 16x | on | -10.3 | -107.8 | -37.2 | 78 |
| Hard Clip | 32x | on | -10.3 | -119.4 | -37.2 | 79 |
| Tube-Inspired | 1x | off | -7.9 | -18.4 | -18.4 | 5 |
| Tube-Inspired | 2x | off | -7.9 | -37.3 | -36.2 | 67 |
| Tube-Inspired | 4x | off | -7.9 | -59.6 | -59.1 | 74 |
| Tube-Inspired | 8x | off | -7.9 | -78.7 | -75.5 | 77 |
| Tube-Inspired | 16x | off | -7.9 | -97.0 | -78.6 | 78 |
| Tube-Inspired | 32x | off | -7.9 | -113.2 | -78.7 | 79 |
| Tube-Inspired | 1x | on | -11.4 | -34.3 | -34.3 | 5 |
| Tube-Inspired | 2x | on | -8.8 | -55.4 | -53.5 | 67 |
| Tube-Inspired | 4x | on | -8.1 | -83.9 | -76.3 | 74 |
| Tube-Inspired | 8x | on | -7.9 | -107.6 | -78.3 | 77 |
| Tube-Inspired | 16x | on | -7.9 | -117.7 | -78.6 | 78 |
| Tube-Inspired | 32x | on | -7.9 | -117.7 | -78.7 | 79 |
| Wavefold | 1x | off | -2.6 | 8.1 | 9.4 | 5 |
| Wavefold | 2x | off | -2.6 | -3.6 | 4.2 | 67 |
| Wavefold | 4x | off | -2.6 | -82.8 | -42.0 | 74 |
| Wavefold | 8x | off | -2.6 | -84.7 | -42.0 | 77 |
| Wavefold | 16x | off | -2.6 | -84.7 | -42.0 | 78 |
| Wavefold | 32x | off | -2.6 | -84.7 | -42.0 | 79 |
| Wavefold | 1x | on | -21.1 | -29.7 | -29.3 | 5 |
| Wavefold | 2x | on | -10.3 | -33.0 | -19.2 | 67 |
| Wavefold | 4x | on | -5.2 | -90.5 | -42.1 | 74 |
| Wavefold | 8x | on | -3.3 | -86.6 | -41.9 | 77 |
| Wavefold | 16x | on | -2.8 | -85.2 | -41.9 | 78 |
| Wavefold | 32x | on | -2.6 | -84.9 | -42.0 | 79 |

## 2. Distortion: 24 algoritmi

Drive +18 dB, oversampling Auto, ADAA attivo. Toni: 999.8 Hz a -12 dBFS e 5000.2 Hz a -6 dBFS. Valori in dB rispetto alla fondamentale. Ring Modulation, Sample Rate Reduction e Bit Reduction producono componenti inarmoniche per natura (bande laterali, alias, rumore di quantizzazione).

| Algoritmo | THD @1000 Hz | H2 | H3 | H4 | H5 | Inarm. @1000 Hz | Inarm. @5000 Hz | Latenza |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Soft Clip | -13.7 | < -200 | -13.9 | < -200 | -27.7 | -151.5 | -89.8 | 74 |
| Hard Clip | -12.7 | < -200 | -12.9 | < -200 | -27.0 | -101.1 | -75.3 | 74 |
| Symmetric Clip | -14.2 | < -200 | -14.3 | < -200 | -31.6 | -142.1 | -92.1 | 74 |
| Asymmetric Clip | -10.5 | -18.4 | -12.2 | -22.4 | -22.2 | -139.4 | -78.8 | 74 |
| Tube-Inspired | -5.6 | -6.1 | -23.7 | -19.1 | -21.2 | -131.7 | -83.9 | 74 |
| Diode-Inspired | -14.2 | -22.1 | -15.5 | -33.7 | -25.8 | -129.6 | -83.8 | 74 |
| Transistor-Inspired | -10.9 | -20.5 | -12.1 | -24.3 | -22.3 | -133.4 | -72.8 | 74 |
| Foldback | 6.9 | < -200 | 2.6 | < -200 | 0.7 | -72.3 | -48.8 | 74 |
| Wavefold | 7.4 | < -200 | 2.8 | < -200 | 0.5 | -133.0 | -90.5 | 74 |
| Rectifier | -5.3 | -5.5 | -195.1 | -19.5 | -185.2 | -98.8 | -78.7 | 74 |
| Full-Wave Rectification | n/a | n/a | n/a | n/a | n/a | n/a | n/a | 74 |
| Half-Wave Rectification | -7.2 | -7.5 | -190.8 | -21.4 | -185.9 | -100.7 | -80.6 | 74 |
| Polynomial | -11.7 | -23.6 | -12.4 | -26.6 | -24.2 | -102.9 | -75.9 | 74 |
| Chebyshev | -12.7 | -22.8 | -13.7 | -26.6 | -33.4 | -95.7 | -71.1 | 74 |
| Sine Shaper | 2.8 | < -200 | 1.0 | < -200 | -2.0 | -140.9 | -90.4 | 74 |
| Quantization | -9.8 | < -200 | -10.9 | < -200 | -18.4 | -61.1 | -31.3 | 74 |
| Bit Reduction | -74.2 | < -200 | -84.5 | < -200 | -84.5 | -63.0 | -68.5 | 74 |
| Sample Rate Reduction | -19.2 | -110.0 | -19.3 | -99.1 | -37.5 | -18.7 | 9.4 | 74 |
| Ring Modulation | -15.3 | -78.5 | -15.5 | -85.1 | -28.4 | -2.9 | -2.7 | 74 |
| Frequency Modulation | -2.2 | -3.3 | -22.0 | -9.8 | -26.1 | -111.7 | -13.8 | 74 |
| Feedback | -15.3 | < -200 | -15.5 | < -200 | -28.4 | -151.7 | -127.8 | 74 |
| Multi-Stage | -20.5 | < -200 | -20.6 | < -200 | -38.1 | -153.8 | -151.3 | 74 |
| Dynamic | -12.4 | < -200 | -12.7 | < -200 | -23.8 | -82.0 | -81.6 | 74 |
| Spectral | -16.1 | < -200 | -16.3 | < -200 | -30.4 | -151.5 | -82.5 | 74 |

## 3. Driver: 9 modi

Drive +12 dB, 2 stadi, oversampling Auto.

| Algoritmo | THD @1000 Hz | H2 | H3 | H4 | H5 | Inarm. @1000 Hz | Inarm. @5000 Hz | Latenza |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Clean | -13.5 | < -200 | -14.0 | < -200 | -23.5 | -152.2 | -79.2 | 68 |
| Warm | -12.6 | -19.7 | -14.6 | -23.3 | -25.5 | -72.0 | -79.3 | 68 |
| Tube | -5.2 | -6.2 | -35.0 | -14.5 | -17.6 | -53.8 | -56.0 | 68 |
| Solid State | -13.2 | < -200 | -13.4 | < -200 | -27.9 | -129.1 | -66.3 | 68 |
| Transformer | -14.8 | -28.0 | -15.3 | -35.6 | -27.5 | -81.4 | -97.9 | 68 |
| Push | -10.9 | -21.1 | -12.3 | -24.6 | -21.1 | -75.1 | -100.6 | 68 |
| Crunch | -8.5 | -11.4 | -14.5 | -15.5 | -34.0 | -71.2 | -73.1 | 68 |
| Heavy | -12.3 | -18.6 | -13.9 | -25.6 | -29.5 | -77.2 | -68.9 | 68 |
| Extreme | -12.6 | -23.6 | -13.2 | -30.0 | -27.9 | -77.1 | -65.2 | 68 |

## 4. Exciter: 8 modi

Amount 50 %, oversampling Auto. Ogni modo genera nella propria banda (Air 6-20 kHz, Presence 1.5-6 kHz, Body 120-700 Hz, Detail 3-12 kHz, Vocal Clarity 1-5 kHz, Transient 2-12 kHz, Low-End Harmonics sotto 120 Hz, Mastering 2-16 kHz): un tono fuori banda non riceve componenti, per costruzione.

| Algoritmo | THD @1000 Hz | H2 | H3 | H4 | H5 | Inarm. @1000 Hz | Inarm. @5000 Hz | Latenza |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Air | -107.3 | -111.9 | -112.5 | -127.7 | -114.3 | -150.6 | -91.0 | 66 |
| Presence | -31.6 | -43.0 | -32.0 | -52.7 | -56.0 | -136.5 | -78.8 | 66 |
| Body | -36.8 | -39.2 | -40.6 | -59.2 | -96.1 | -150.5 | -150.7 | 66 |
| Detail | -74.2 | -81.3 | -75.5 | -95.0 | -87.2 | -150.5 | -64.3 | 66 |
| Vocal Clarity | -21.8 | -43.4 | -22.1 | -44.9 | -33.9 | -123.8 | -85.7 | 66 |
| Transient | -62.7 | -66.1 | -65.6 | -79.5 | -81.7 | -150.2 | -74.7 | 66 |
| Low-End Harmonics | -75.2 | -75.3 | -192.0 | -101.4 | -191.6 | -150.6 | -151.0 | 66 |
| Mastering | -45.0 | -46.9 | -50.1 | -60.4 | -65.6 | -145.4 | -71.4 | 66 |

## 5. Saturator: 13 famiglie

Drive +12 dB, oversampling Auto.

| Algoritmo | THD @1000 Hz | H2 | H3 | H4 | H5 | Inarm. @1000 Hz | Inarm. @5000 Hz | Latenza |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Tube | -13.7 | -15.5 | -19.2 | -26.9 | -34.6 | -64.3 | -71.5 | 67 |
| Tape | -24.7 | -29.4 | -26.5 | -49.3 | -50.7 | -96.1 | -101.3 | 67 |
| Transformer | -52.1 | < -200 | -52.1 | < -200 | -107.8 | -150.7 | -151.1 | 67 |
| Console | -26.7 | -31.9 | -28.3 | -50.6 | -51.7 | -150.1 | -122.5 | 67 |
| Diode | -18.7 | -24.8 | -20.2 | -42.5 | -32.9 | -113.6 | -73.8 | 67 |
| Transistor | -19.3 | -21.7 | -24.1 | -30.8 | -37.9 | -116.5 | -60.1 | 67 |
| Soft | -23.5 | < -200 | -23.6 | < -200 | -45.3 | -151.2 | -125.6 | 67 |
| Asymmetric | -10.6 | -10.6 | -31.4 | -38.5 | -46.3 | -148.7 | -129.0 | 67 |
| Dynamic | -21.5 | < -200 | -21.6 | < -200 | -41.2 | -94.9 | -95.4 | 67 |
| Frequency-Dependent | -26.5 | < -200 | -26.5 | < -200 | -50.0 | -150.5 | -125.6 | 67 |
| Multi-Stage | -25.9 | < -200 | -25.9 | < -200 | -49.1 | -151.7 | -150.6 | 67 |
| Harmonic | -20.0 | -22.0 | -24.5 | -199.0 | -191.0 | -148.7 | -62.5 | 67 |
| Parallel | -25.3 | -39.7 | -26.6 | -56.3 | -33.4 | -110.2 | -70.5 | 67 |

## 6. Intermodulazione SMPTE (saturator)

60 Hz + 7 kHz in rapporto 4:1 a -12 dBFS; somma delle bande laterali 7 kHz +- 1..4 x 60 Hz rispetto al livello a 7 kHz.

| Famiglia | IMD (dB) |
|---|---:|
| Tube | -6.6 |
| Tape | -15.0 |
| Transformer | -7.3 |
| Console | -18.5 |
| Diode | -9.9 |
| Transistor | -10.8 |
| Soft | -14.6 |
| Asymmetric | -4.1 |
| Dynamic | -12.9 |
| Frequency-Dependent | -102.5 |
| Multi-Stage | -18.0 |
| Harmonic | -13.1 |
| Parallel | -16.5 |

## 7. Latenza

Latenza dichiarata all'host per un singolo modulo Distortion (Soft Clip); intera in campioni a 48 kHz.

| Filtro | 1x | 2x | 4x | 8x | 16x | 32x |
|---|---:|---:|---:|---:|---:|---:|
| High | 5 | 67 | 74 | 77 | 78 | 79 |
| Low Latency | 5 | 27 | 30 | 32 | 33 | 34 |

## 8. CPU

`zdist_perf`: tempo CPU del thread di elaborazione / durata dell'audio (percentuale di un core in tempo reale). Macchina di sviluppo; il carico di altri processi non entra nel tempo del thread, ma frequenza e cache sì.

| Configuration | 44.1 kHz | 48 kHz | 96 kHz | 192 kHz |
|---|---|---|---|---|
| Engine only (no module) | 2.34 % | 2.34 % | 5.08 % | 9.38 % |
| Saturator (default, Auto OS) | 5.47 % | 6.25 % | 8.98 % | 17.19 % |
| Distortion only (Soft Clip, Auto OS) | 4.69 % | 5.08 % | 7.42 % | 15.23 % |
| Driver only (Tube, 2 stages) | 8.59 % | 8.98 % | 11.72 % | 23.83 % |
| Exciter only (Presence) | 8.20 % | 7.03 % | 10.94 % | 23.44 % |
| All four modules, 1 band | 17.58 % | 19.92 % | 23.83 % | 48.83 % |
| All four modules, 4 bands | 43.36 % | 43.36 % | 73.83 % | 146.88 % |
| All four modules, 8 bands | 96.09 % | 111.72 % | 148.05 % | 292.58 % |
| Distortion at 32x | 32.42 % | 36.72 % | 75.00 % | 142.19 % |
| All modules + budget + conflict + EQs | 16.80 % | 16.80 % | 19.14 % | 40.62 % |

v0.2.0 (kernel FIR AVX2 + FMA). Confronto alla pari con v0.1.0 compilata e misurata nella stessa
sessione: 4 bande 48 kHz 43 % contro 77 %, 8 bande 112 % contro 149 %; a 32x e a 192 kHz con una
banda v0.2 costa circa il 20 % in più (filtri dei moduli alla frequenza del gruppo). Microbenchmark
oversampling 2x andata e ritorno: 13 ns per campione (v0.1: 52 ns); 4x: 16 ns (v0.1: 91 ns).

## Limiti

- Segnali sintetici stazionari: misurano il comportamento statico; le parti dinamiche (DHEE, TIE, budget) sono verificate dai test automatici (`Tests/Unit`).
- La latenza dei filtri di oversampling e' compensata, non nulla: vedere la tabella 7.
- Le armoniche sopra Nyquist sono escluse dalla THD per definizione; quelle che ricadono sotto Nyquist per aliasing compaiono come inarmonico.
