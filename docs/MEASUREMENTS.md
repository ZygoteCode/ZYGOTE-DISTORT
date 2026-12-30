# ZYGOTE DISTORT - Misure

Generato da `scripts/measure.py` il 2026-12-22 (Windows-10-10.0.26200-SP0, Python 3.11.9). Ogni numero viene da un render del motore reale (`zdist_render`, blocchi da 512 campioni, 48 kHz) analizzato con FFT a 65536 punti, campionamento coerente (finestra rettangolare, toni su bin dispari). Protocollo: `docs/MEASUREMENT_PROTOCOL.md`.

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

## 2. Distortion: 28 algoritmi

Drive +18 dB, oversampling Auto, ADAA attivo. Toni: 999.8 Hz a -12 dBFS e 5000.2 Hz a -6 dBFS. Valori in dB rispetto alla fondamentale. Ring Modulation, Sample Rate Reduction e Bit Reduction producono componenti inarmoniche per natura (bande laterali, alias, rumore di quantizzazione).

| Algoritmo | THD @1000 Hz | H2 | H3 | H4 | H5 | Inarm. @1000 Hz | Inarm. @5000 Hz | Latenza |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Soft Clip | -13.8 | < -200 | -13.9 | < -200 | -27.8 | -130.9 | -64.0 | 67 |
| Hard Clip | -12.7 | < -200 | -12.9 | < -200 | -27.0 | -101.1 | -75.3 | 74 |
| Symmetric Clip | -14.2 | < -200 | -14.3 | < -200 | -31.7 | -117.3 | -68.6 | 67 |
| Asymmetric Clip | -10.6 | -18.4 | -12.3 | -22.4 | -22.3 | -106.2 | -62.6 | 67 |
| Tube-Inspired | -5.7 | -6.1 | -23.8 | -19.2 | -21.3 | -107.4 | -55.4 | 67 |
| Diode-Inspired | -14.3 | -22.2 | -15.6 | -33.8 | -25.9 | -104.3 | -63.9 | 67 |
| Transistor-Inspired | -10.9 | -20.5 | -12.1 | -24.4 | -22.4 | -98.1 | -58.3 | 67 |
| Foldback | 6.9 | < -200 | 2.6 | < -200 | 0.7 | -72.3 | -48.8 | 74 |
| Wavefold | 7.4 | < -200 | 2.8 | < -200 | 0.5 | -133.0 | -90.5 | 74 |
| Rectifier | -5.3 | -5.5 | -195.1 | -19.5 | -185.2 | -98.8 | -78.7 | 74 |
| Full-Wave Rectification | n/a | n/a | n/a | n/a | n/a | n/a | n/a | 74 |
| Half-Wave Rectification | -7.2 | -7.5 | -190.8 | -21.4 | -185.9 | -100.7 | -80.6 | 74 |
| Polynomial | -11.7 | -23.6 | -12.5 | -26.7 | -24.3 | -84.5 | -58.3 | 67 |
| Chebyshev | -12.8 | -22.9 | -13.7 | -26.7 | -33.5 | -77.4 | -53.6 | 67 |
| Sine Shaper | 2.8 | < -200 | 1.0 | < -200 | -2.0 | -140.9 | -90.4 | 74 |
| Quantization | -9.8 | < -200 | -10.9 | < -200 | -18.4 | -48.2 | -28.4 | 67 |
| Bit Reduction | -74.1 | < -200 | -84.5 | < -200 | -84.3 | -56.8 | -62.6 | 5 |
| Sample Rate Reduction | -19.2 | -94.7 | -19.3 | -94.4 | -37.7 | -17.9 | 8.2 | 5 |
| Ring Modulation | -15.3 | -78.5 | -15.5 | -85.1 | -28.4 | -2.9 | -2.7 | 74 |
| Frequency Modulation | -2.2 | -3.3 | -22.0 | -9.8 | -26.1 | -111.7 | -13.8 | 74 |
| Feedback | -15.3 | < -200 | -15.5 | < -200 | -28.4 | -151.7 | -127.8 | 74 |
| Multi-Stage | -20.5 | < -200 | -20.6 | < -200 | -38.2 | -153.8 | -151.3 | 67 |
| Dynamic | -12.5 | < -200 | -12.8 | < -200 | -23.9 | -81.9 | -66.8 | 67 |
| Spectral | -16.2 | < -200 | -16.3 | < -200 | -30.6 | -133.8 | -66.9 | 67 |
| FFT Spectral | -159.1 | < -200 | -197.9 | < -200 | -183.5 | -26.4 | -26.4 | 1029 |
| Diode Clipper (WDF) | -15.3 | < -200 | -15.5 | < -200 | -29.2 | -152.4 | -87.6 | 74 |
| Op-Amp Clipper (WDF) | -12.8 | < -200 | -13.7 | < -200 | -21.3 | -150.8 | -125.0 | 78 |
| Transistor Fuzz | -13.6 | -18.8 | -15.6 | -26.3 | -49.6 | -104.8 | -77.3 | 78 |

## 3. Driver: 11 modi

Drive +12 dB, 2 stadi, oversampling Auto.

| Algoritmo | THD @1000 Hz | H2 | H3 | H4 | H5 | Inarm. @1000 Hz | Inarm. @5000 Hz | Latenza |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Clean | -13.5 | < -200 | -14.0 | < -200 | -23.6 | -152.2 | -78.9 | 68 |
| Warm | -12.6 | -19.7 | -14.6 | -23.3 | -25.5 | -72.0 | -78.7 | 68 |
| Tube | -5.2 | -6.2 | -35.2 | -14.5 | -17.6 | -53.7 | -54.9 | 68 |
| Solid State | -13.2 | < -200 | -13.4 | < -200 | -28.0 | -127.7 | -66.1 | 68 |
| Transformer | -14.8 | -28.0 | -15.3 | -35.6 | -27.6 | -81.4 | -96.6 | 68 |
| Push | -11.0 | -21.1 | -12.3 | -24.6 | -21.2 | -74.9 | -97.7 | 68 |
| Crunch | -8.5 | -11.4 | -14.5 | -15.5 | -34.2 | -71.2 | -97.6 | 75 |
| Heavy | -12.3 | -18.6 | -13.9 | -25.5 | -29.4 | -77.1 | -92.4 | 75 |
| Extreme | -12.5 | -23.6 | -13.2 | -29.9 | -27.8 | -77.2 | -83.8 | 75 |
| Triode (WDF) | -13.3 | -19.9 | -14.9 | -24.9 | -30.9 | -87.9 | -49.0 | 68 |
| Power Amp (Sag) | -28.3 | < -200 | -28.4 | < -200 | -44.2 | -150.8 | -91.0 | 75 |

## 4. Exciter: 8 modi

Amount 50 %, oversampling Auto. Ogni modo genera nella propria banda (Air 6-20 kHz, Presence 1.5-6 kHz, Body 120-700 Hz, Detail 3-12 kHz, Vocal Clarity 1-5 kHz, Transient 2-12 kHz, Low-End Harmonics sotto 120 Hz, Mastering 2-16 kHz): un tono fuori banda non riceve componenti, per costruzione.

| Algoritmo | THD @1000 Hz | H2 | H3 | H4 | H5 | Inarm. @1000 Hz | Inarm. @5000 Hz | Latenza |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Air | -107.3 | -111.9 | -112.5 | -127.7 | -114.3 | -150.6 | -91.0 | 66 |
| Presence | -31.6 | -43.0 | -32.0 | -52.7 | -56.0 | -136.5 | -78.8 | 66 |
| Body | -36.8 | -39.2 | -40.6 | -59.2 | -96.3 | -150.4 | -150.7 | 66 |
| Detail | -74.2 | -81.3 | -75.5 | -95.0 | -87.2 | -150.5 | -64.3 | 66 |
| Vocal Clarity | -21.8 | -43.4 | -22.1 | -44.9 | -33.9 | -123.8 | -85.7 | 66 |
| Transient | -62.7 | -66.1 | -65.6 | -79.5 | -81.7 | -150.2 | -74.7 | 66 |
| Low-End Harmonics | -75.2 | -75.3 | -192.9 | -101.4 | < -200 | -150.6 | -151.0 | 66 |
| Mastering | -45.0 | -46.9 | -50.1 | -60.4 | -65.6 | -145.4 | -71.4 | 66 |

## 5. Saturator: 15 famiglie

Drive +12 dB, oversampling Auto.

| Algoritmo | THD @1000 Hz | H2 | H3 | H4 | H5 | Inarm. @1000 Hz | Inarm. @5000 Hz | Latenza |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Tube | -13.7 | -15.5 | -19.2 | -26.9 | -34.7 | -64.3 | -71.5 | 67 |
| Tape | -24.7 | -29.4 | -26.5 | -49.3 | -50.8 | -96.3 | -101.3 | 67 |
| Transformer | -52.4 | < -200 | -52.4 | < -200 | -108.4 | -150.7 | -151.1 | 4 |
| Console | -26.7 | -31.9 | -28.3 | -50.6 | -51.7 | -150.1 | -122.5 | 67 |
| Diode | -18.7 | -24.8 | -20.2 | -42.5 | -32.9 | -113.6 | -73.8 | 67 |
| Transistor | -19.3 | -21.7 | -24.1 | -30.8 | -37.9 | -116.5 | -60.1 | 67 |
| Soft | -23.5 | < -200 | -23.6 | < -200 | -45.3 | -151.2 | -125.6 | 67 |
| Asymmetric | -10.6 | -10.6 | -31.4 | -38.5 | -46.3 | -148.7 | -129.0 | 67 |
| Dynamic | -21.5 | < -200 | -21.6 | < -200 | -41.2 | -95.0 | -95.4 | 67 |
| Frequency-Dependent | -26.5 | < -200 | -26.5 | < -200 | -50.0 | -150.5 | -125.6 | 67 |
| Multi-Stage | -25.9 | < -200 | -25.9 | < -200 | -49.1 | -151.7 | -150.6 | 67 |
| Harmonic | -20.0 | -22.0 | -24.5 | -199.0 | -191.0 | -148.7 | -62.5 | 67 |
| Parallel | -25.3 | -39.7 | -26.6 | -56.3 | -33.4 | -110.2 | -70.5 | 67 |
| Tape Hysteresis | -20.4 | < -200 | -20.5 | < -200 | -37.4 | -115.5 | -100.7 | 74 |
| Transformer Hysteresis | -44.2 | < -200 | -44.4 | < -200 | -59.9 | -97.4 | -84.6 | 67 |

## 6. Aliasing di tutti i 62 algoritmi

Inarmonico sotto 20 kHz (dB rispetto alla fondamentale; dominato dall'aliasing) con le stesse impostazioni delle tabelle 2-5: con l'oversampling Auto (fattore scelto dal motore a 48 kHz) a 5000 Hz e a 10000 Hz (-6 dBFS), e senza oversampling (1x) a 5000 Hz con ADAA spento, di primo e di secondo ordine; l'ultima colonna e' l'Auto con ADAA di secondo ordine (impostazione ADAA Order). Sotto -100 dB il residuo e' rumore numerico. Gli algoritmi che generano componenti inarmoniche per natura (modulazioni, quantizzatori, riduzione di frequenza, spettrali) non sono confrontabili con la colonna 1x.

| Motore | Algoritmo | OS Auto | Auto @5 kHz | Auto @10 kHz | 1x ADAA off | 1x ADAA 1 | 1x ADAA 2 | Auto ADAA 2 @5 kHz |
|---|---|---:|---:|---:|---:|---:|---:|---:|
| Distortion | Soft Clip | 2x | -64.0 | -56.7 | -22.2 | -39.8 | -53.6 | -82.2 |
| Distortion | Hard Clip | 4x | -75.3 | -63.7 | -20.8 | -38.4 | -52.0 | -101.1 |
| Distortion | Symmetric Clip | 2x | -68.6 | -61.9 | -23.0 | -40.6 | -55.2 | -89.6 |
| Distortion | Asymmetric Clip | 2x | -62.6 | -45.6 | -17.7 | -36.2 | -43.6 | -80.2 |
| Distortion | Tube-Inspired | 2x | -55.4 | -43.6 | -18.4 | -34.3 | -37.5 | -71.2 |
| Distortion | Diode-Inspired | 2x | -63.9 | -54.0 | -23.8 | -42.3 | -52.4 | -83.0 |
| Distortion | Transistor-Inspired | 2x | -58.3 | -46.6 | -18.1 | -36.4 | -44.9 | -74.5 |
| Distortion | Foldback | 4x | -48.8 | -41.1 | 8.9 | -27.3 | -31.7 | -66.2 |
| Distortion | Wavefold | 4x | -90.5 | -52.2 | 8.1 | -29.7 | -32.7 | -97.8 |
| Distortion | Rectifier | 4x | -78.7 | -69.4 | -24.9 | -41.4 | -43.3 | -102.2 |
| Distortion | Full-Wave Rectification | 4x | n/a | n/a | n/a | n/a | n/a | n/a |
| Distortion | Half-Wave Rectification | 4x | -80.6 | -71.3 | -26.9 | -43.3 | -45.3 | -104.2 |
| Distortion | Polynomial | 2x | -58.3 | -48.7 | -19.2 | -37.2 | -46.7 | -76.8 |
| Distortion | Chebyshev | 2x | -53.6 | -50.4 | -20.8 | -38.5 | -46.9 | -73.7 |
| Distortion | Sine Shaper | 4x | -90.4 | -98.9 | 16.9 | -19.8 | -32.3 | -95.2 |
| Distortion | Quantization | 2x | -28.4 | -20.2 | -16.1 | -16.1 | -16.1 | -28.4 |
| Distortion | Bit Reduction | 1x | -62.6 | -62.6 | -62.6 | -62.6 | -62.6 | -62.6 |
| Distortion | Sample Rate Reduction | 1x | 8.2 | 17.2 | 8.9 | 8.2 | 8.2 | 8.2 |
| Distortion | Ring Modulation | 4x | -2.7 | -3.0 | -2.7 | -3.0 | -2.9 | -2.7 |
| Distortion | Frequency Modulation | 4x | -13.8 | -10.4 | 0.6 | 3.0 | -0.9 | -13.2 |
| Distortion | Feedback | 4x | -127.8 | -93.1 | -24.7 | -42.4 | -56.0 | -130.8 |
| Distortion | Multi-Stage | 2x | -151.3 | -110.3 | -58.1 | -76.2 | -107.0 | -151.4 |
| Distortion | Dynamic | 2x | -66.8 | -48.6 | -18.3 | -36.8 | -49.0 | -82.4 |
| Distortion | Spectral | 2x | -66.9 | -48.3 | -18.3 | -37.0 | -49.2 | -83.0 |
| Distortion | FFT Spectral | 1x | -26.4 | -26.4 | -26.4 | -26.4 | -26.4 | -26.4 |
| Distortion | Diode Clipper (WDF) | 4x | -87.6 | -76.1 | -27.8 | -27.8 | -27.8 | -87.6 |
| Distortion | Op-Amp Clipper (WDF) | 16x | -125.0 | -109.7 | -22.8 | -22.8 | -22.8 | -125.0 |
| Distortion | Transistor Fuzz | 16x | -77.3 | -67.8 | -20.6 | -20.6 | -20.6 | -77.3 |
| Driver | Clean | 2x | -78.9 | -64.4 | -33.2 | -52.1 | -60.5 | -92.1 |
| Driver | Warm | 2x | -78.7 | -64.4 | -33.1 | -55.5 | -65.3 | -91.3 |
| Driver | Tube | 2x | -54.9 | -46.6 | -19.6 | -40.7 | -52.0 | -72.2 |
| Driver | Solid State | 2x | -66.1 | -55.7 | -26.3 | -49.1 | -59.5 | -79.3 |
| Driver | Transformer | 2x | -96.6 | -72.0 | -36.0 | -58.6 | -65.5 | -108.9 |
| Driver | Push | 2x | -97.7 | -70.8 | -34.8 | -56.6 | -68.8 | -113.6 |
| Driver | Crunch | 4x | -97.6 | -83.4 | -34.9 | -54.6 | -61.4 | -120.2 |
| Driver | Heavy | 4x | -92.4 | -82.7 | -30.7 | -52.3 | -62.3 | -113.3 |
| Driver | Extreme | 4x | -83.8 | -76.2 | -32.3 | -52.8 | -63.0 | -104.9 |
| Driver | Triode (WDF) | 2x | -49.0 | -33.8 | -32.3 | -32.3 | -32.3 | -49.0 |
| Driver | Power Amp (Sag) | 4x | -91.0 | -66.4 | -46.0 | -46.0 | -46.0 | -91.0 |
| Exciter | Air | 2x | -91.0 | -62.1 | -46.6 | -61.9 | -67.6 | -108.4 |
| Exciter | Presence | 2x | -78.8 | -84.2 | -35.4 | -51.1 | -61.7 | -99.9 |
| Exciter | Body | 2x | -150.7 | -150.7 | -133.1 | -150.6 | -150.7 | -150.8 |
| Exciter | Detail | 2x | -64.3 | -59.0 | -31.0 | -46.3 | -56.4 | -83.5 |
| Exciter | Vocal Clarity | 2x | -85.7 | -89.9 | -40.2 | -55.9 | -66.7 | -101.0 |
| Exciter | Transient | 2x | -74.7 | -72.9 | -42.0 | -58.0 | -68.1 | -93.4 |
| Exciter | Low-End Harmonics | 2x | -151.0 | -151.2 | -137.3 | -150.2 | -150.4 | -151.0 |
| Exciter | Mastering | 2x | -71.4 | -62.1 | -35.9 | -51.5 | -61.8 | -89.5 |
| Saturator | Tube | 2x | -71.5 | -51.6 | -25.8 | -42.9 | -46.0 | -91.4 |
| Saturator | Tape | 2x | -101.3 | -70.0 | -36.6 | -54.0 | -67.3 | -102.6 |
| Saturator | Transformer | 1x | -151.1 | -106.8 | -151.2 | -151.1 | -151.0 | -151.0 |
| Saturator | Console | 2x | -122.5 | -82.2 | -46.9 | -63.7 | -71.6 | -141.4 |
| Saturator | Diode | 2x | -73.8 | -62.3 | -31.8 | -49.0 | -60.0 | -93.0 |
| Saturator | Transistor | 2x | -60.1 | -51.7 | -30.1 | -49.4 | -59.1 | -74.6 |
| Saturator | Soft | 2x | -125.6 | -82.9 | -40.7 | -57.7 | -73.9 | -149.3 |
| Saturator | Asymmetric | 2x | -129.0 | -75.6 | -38.6 | -55.8 | -66.2 | -145.1 |
| Saturator | Dynamic | 2x | -95.4 | -69.3 | -32.1 | -49.2 | -64.1 | -97.2 |
| Saturator | Frequency-Dependent | 2x | -125.6 | -82.9 | -40.7 | -57.7 | -73.9 | -148.9 |
| Saturator | Multi-Stage | 2x | -150.6 | -104.1 | -51.0 | -77.8 | -81.8 | -150.7 |
| Saturator | Harmonic | 2x | -62.5 | -54.5 | -25.1 | -41.0 | -50.2 | -77.0 |
| Saturator | Parallel | 2x | -70.5 | -63.4 | -36.8 | -53.7 | -64.2 | -88.7 |
| Saturator | Tape Hysteresis | 4x | -100.7 | -89.6 | -31.6 | -31.6 | -31.6 | -100.7 |
| Saturator | Transformer Hysteresis | 2x | -84.6 | -81.4 | -70.1 | -70.1 | -70.1 | -84.6 |

## 7. Intermodulazione SMPTE (saturator)

60 Hz + 7 kHz in rapporto 4:1 a -12 dBFS; somma delle bande laterali 7 kHz +- 1..4 x 60 Hz rispetto al livello a 7 kHz.

| Famiglia | IMD (dB) |
|---|---:|
| Tube | -6.5 |
| Tape | -15.0 |
| Transformer | -9.6 |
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
| Tape Hysteresis | -10.6 |
| Transformer Hysteresis | -4.4 |

## 8. Latenza

Latenza dichiarata all'host per un singolo modulo Distortion (Soft Clip); intera in campioni a 48 kHz.

| Filtro | 1x | 2x | 4x | 8x | 16x | 32x |
|---|---:|---:|---:|---:|---:|---:|
| High | 5 | 67 | 74 | 77 | 78 | 79 |
| Low Latency | 5 | 27 | 30 | 32 | 33 | 34 |
| Minimum Phase | 5 | 6 | 7 | 8 | 8 | 8 |
| Ultra | 5 | 167 | 174 | 177 | 178 | 179 |

Modalità **Zero Latency** (nessun ritardo compensato; Auto = 1x, fattori espliciti con filtri a fase minima): Auto 0, 1x 0, 2x 0, 4x 0, 8x 0, 16x 0, 32x 0 campioni.

## 9. CPU

`zdist_perf`: tempo CPU del thread di elaborazione / durata dell'audio (percentuale di un core in tempo reale). Macchina di sviluppo; il carico di altri processi non entra nel tempo del thread, ma frequenza e cache sì.

| Configuration | 44.1 kHz | 48 kHz | 96 kHz | 192 kHz |
|---|---|---|---|---|
| Engine only (no module) | 3.91 % | 3.52 % | 7.42 % | 11.33 % |
| Saturator (default, Auto OS) | 6.64 % | 7.81 % | 12.11 % | 18.75 % |
| Distortion only (Soft Clip, Auto OS) | 5.86 % | 5.86 % | 9.38 % | 17.19 % |
| Driver only (Tube, 2 stages) | 9.77 % | 9.77 % | 13.67 % | 26.56 % |
| Exciter only (Presence) | 8.20 % | 10.16 % | 12.89 % | 25.39 % |
| All four modules, 1 band | 17.97 % | 21.48 % | 24.61 % | 48.44 % |
| All four modules, 4 bands | 32.03 % (63 %) | 28.52 % (67 %) | 57.81 % (98 %) | 74.61 % (213 %) |
| All four modules, 8 bands (median of 3) | 38.67 % (129 %) | 47.27 % (143 %) | 60.16 % (188 %) | 117.19 % (378 %) |
| Diode Clipper (WDF), Auto OS | 13.28 % | 14.06 % | 17.19 % | 23.05 % |
| Op-Amp Clipper (WDF), Auto OS | 39.84 % | 44.92 % | 51.56 % | 59.77 % |
| Transistor Fuzz, Auto OS | 48.05 % | 51.56 % | 61.72 % | 71.88 % |
| Power Amp (Sag), Auto OS | 20.70 % | 23.44 % | 28.52 % | 33.98 % |
| Distortion at 32x | 38.28 % | 41.41 % | 44.14 % | 50.39 % |
| All modules + budget + conflict + EQs | 17.97 % | 21.48 % | 26.56 % | 50.78 % |

Con due o più bande ogni cella riporta il percorso critico, cioè il thread di elaborazione che aspetta i
worker, e tra parentesi la CPU di tutti i thread. Con una banda i worker non entrano. Un worker senza
lavoro attende in modo attivo per circa 20 µs, poi dorme sulla parola dei lavori: le parti seriali del
motore non tengono occupati i suoi core.

Misura presa con altri processi pesanti in esecuzione (circa 4 dei 12 processori logici occupati da
altre sessioni). Nelle stesse condizioni, quattro moduli su 8 bande a 48 kHz:
- un solo thread: 121 % di un core (v0.2.0: 112 % a macchina scarica);
- worker con attesa solo attiva, prima della correzione: percorso critico 80-104 %, 273-464 % in totale;
- worker attuali: percorso critico 44-48 %, circa 143 % in totale.

Modelli a circuito con oversampling Auto:
- clipper a diodi e finale a 4x;
- op-amp e fuzz a 16x: costano quanto costavano a 8x prima dei solutori veloci, con 35 e 12 dB di
  aliasing in meno.

Le misure dipendono dal carico della macchina: frequenza di clock e cache condivise con altri processi
cambiano i valori di alcuni punti percentuali.

## 10. Clean Chords (v0.4.0)

`scripts/measure_v04.py`: 8 accordi tenuti e sintetici (dente di sega, corde pizzicate, organo, piano) attraverso cinque
distorsioni. Prodotti dissonanti = energia lontana da ogni armonica delle note, relativa a quella sulle armoniche.

| Distorsione | Dissonanti: senza | Live | Studio | Generato: senza | Live | Studio | Loudness (Live, Studio) | Latenza in più |
|---|---|---|---|---|---|---|---|---|
| Hard Clip, 18 dB | -19.1 dB | -31.2 dB | -31.5 dB | -8.5 dB | -8.6 dB | -7.9 dB | +0.04, +0.18 LU | 0, 4096 campioni |
| Saturator Tube, 18 dB | -13.1 dB | -27.8 dB | -27.8 dB | -0.2 dB | 2.1 dB | 2.2 dB | +0.09, +0.31 LU | 0, 4096 campioni |
| Driver Crunch, 12 dB | -17.0 dB | -29.0 dB | -29.4 dB | -6.0 dB | -5.9 dB | -5.4 dB | +0.04, +0.17 LU | 0, 4096 campioni |
| Transistor Fuzz, 12 dB | -30.2 dB | -40.4 dB | -40.5 dB | -19.7 dB | -20.9 dB | -19.5 dB | +0.05, +0.25 LU | 0, 4096 campioni |
| Soft Clip, 18 dB, 3 bande | -28.6 dB | -40.3 dB | -40.5 dB | -16.1 dB | -16.6 dB | -15.4 dB | +0.04, +0.30 LU | 0, 4096 campioni |
| **Media** | **-21.6 dB** | **-33.7 dB** | **-33.9 dB** | | | | | |

Il caso singolo peggiore su 40 migliora comunque di 0.8 dB.

Prove locali su strumenti veri (campioni e registrazioni non ridistribuibili, quindi fuori dal repository): 16 accordi, distorsione a 12 dB di
drive. Senza −13.0 dB, con Clean Chords −24.0 dB, con la separazione perfetta −28.7 dB. Quota di segnale riconosciuta ("fiducia") su
chitarre registrate: 0.66-0.81 in Live, 0.77-0.89 in Studio; accompagnamento funk a colpi secchi 0.35 e 0.56.

Ai cambi di accordo in Live la distorsione resta quella di sempre per circa un decimo di secondo, poi il guadagno arriva.

## 11. ADAPT (v0.4.0)

`scripts/measure_v04.py`: 20 preset di fabbrica (2 per categoria) su 10 segnali sintetici per cui non sono nati: voce, chitarra, batteria,
basso e mix, a livello normale e 12 dB più piano.

| 20 preset × 10 segnali | senza ADAPT | con ADAPT |
|---|---|---|
| Distanza dalla quantità del preset, mediana | 4.0 dB | 0.1 dB |
| la stessa, nel 90 % dei casi sotto | 33.2 dB | 1.8 dB |
| entro 1 dB | 34 % | 88 % |
| Loudness uscita − ingresso, valore efficace | 2.1 LU | 0.1 LU |

In media 3 rese da tre secondi per preset. In 4 casi su 200 il preset non può arrivare alla sua quantità su quel segnale e viene lasciato com'è.

## Limiti

- Segnali sintetici stazionari: misurano il comportamento statico; le parti dinamiche (DHEE, TIE, budget) sono verificate dai test automatici (`Tests/Unit`).
- La latenza dei filtri di oversampling e' compensata, non nulla: vedere la tabella 8.
- Le armoniche sopra Nyquist sono escluse dalla THD per definizione; quelle che ricadono sotto Nyquist per aliasing compaiono come inarmonico.
