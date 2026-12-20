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
