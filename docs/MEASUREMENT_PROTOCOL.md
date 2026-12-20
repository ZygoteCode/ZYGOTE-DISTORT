# ZYGOTE DISTORT — Protocollo di misura e validazione

Documento tecnico (italiano). Descrive come vengono misurati e verificati DSP, plugin e preset.
I risultati sono in `MEASUREMENTS.md` (generato) e nei test automatici; il registro delle decisioni
e dei numeri storici è in `DEVELOPMENT_LOG.md`.

## 1. Principi

- Ogni numero pubblicato viene da un programma ripetibile (test Catch2, `scripts/measure.py`,
  `zdist_perf`, calibrazione dei preset): niente valori trascritti a mano.
- Le misure usano il motore reale (`ZhiaEngine`) attraverso lo stesso codice del plugin.
- Segnali deterministici (seed fissi), campionamento coerente, finestra rettangolare: le armoniche e
  i loro alias cadono su bin esatti e si separano senza leakage.

## 2. Segnali e analisi spettrale

| Uso | Segnale |
|---|---|
| Armoniche / THD | sinusoide su bin dispari vicino a 1 kHz, −12 dBFS |
| Aliasing | sinusoide su bin dispari vicino a 5 kHz, −6 dBFS (armoniche sopra Nyquist → alias sotto) |
| IMD (stile SMPTE) | 60 Hz + 7 kHz in rapporto 4:1, −12 dBFS; bande laterali 7 kHz ± j·60 Hz, j = 1…4 |
| Transienti, dinamica | impulsi, burst, inviluppi sintetici (nei test unitari) |
| Loudness | rumore e materiale sintetico, misura BS.1770-4 |

FFT a N = 65536 punti (harness) o 16384 (analizzatore nel plugin); scarto iniziale di 24000
campioni (assestamento, latenza) e analisi degli ultimi N campioni.

Definizioni:

- **THD** = 10·log10(Σ_{m≥2, mk<N/2} |X(mk)|² / |X(k)|²);
- **inarmonico** = energia dei bin sotto 20 kHz che non sono DC, fondamentale o armoniche,
  relativa alla fondamentale (alias + intermodulazione + rumore); con il tono a 5 kHz è dominato
  dall'aliasing. Il valore a banda piena (fino a Nyquist) è riportato a parte: tra 20 kHz e Nyquist
  compaiono prodotti della banda di transizione dei filtri half-band, indipendenti dal fattore di
  oversampling. Senza fondamentale in uscita (raddrizzatore a onda intera) i rapporti sono "n/a";
- **IMD** = energia delle bande laterali relativa al tono a 7 kHz;
- **null** = livello di (a − b) relativo ad a, per due percorsi che devono coincidere.

## 3. Verifiche DSP automatiche (`Tests/Unit`)

| File | Verifiche principali |
|---|---|
| OversamplerTests | reiezione immagini/alias, null a 20 kHz 2x-32x, latenza intera = centro dell'impulso, simmetria, invarianza al blocco |
| ShaperTests | F' = f e f' corretti per tutte le curve; percorso lineare a un campione esatto; curve simmetriche senza armoniche pari (< −200 dB); separazione pari/dispari esatta; Chebyshev entro 0.01 dB; stabilità a ingressi estremi; riduzione alias con ADAA |
| ModuleTests | null del gemello (< −60 dB; Driver < −50 dB); bypass esatto e ritardato; uscita solo dispari con pari < −100 dB; comportamento dipendente dalla frequenza (Transformer); Exciter (fondamentale invariata, livelli H2/H3); sag del Driver |
| EngineTests | nessun modulo = ritardo di un campione; latenza = misura per ogni topologia; output bit-identico per blocchi 1/32/512/casuali; zero allocazioni nel processo; NaN/Inf/1e30 → uscita finita; multibanda piatta (1-8 bande, LR4/LR8); M/S trasparente; monitor Harmonics e Harmonics = 0; budget; auto gain (entro 0.25 LU, misurato 0.001 LU); cambi strutturali |
| ParamTableTests | ID e nomi unici, default nei range, mappatura per ID, codifica ordine/corsie |
| ModuleTests (distinti) | ogni coppia di algoritmi di ogni motore differisce di più di −50 dB su materiale misto (418 confronti) |

## 4. Verifiche del plugin (`Tests/Integration`)

| File | Verifiche |
|---|---|
| PluginTests | layout mono/stereo, rifiuto di layout non corrispondenti; ogni parametro della tabella è un parametro host con nome e default corretti; round-trip dello stato con routing; elaborazione finita a 44.1/48/96 kHz con latenza riportata = latenza del motore; indipendenza dalla dimensione del blocco a livello di processore; bypass = ingresso ritardato della latenza; mono; aggiornamento della latenza dopo un cambio strutturale |
| PresetTests | salvataggio/caricamento preset utente con routing (cartella temporanea); ogni preset di fabbrica si carica, ha i metadati, produce uscita finita con livello plausibile |
| Vst3HostTests | il bundle `.vst3` compilato viene caricato con il codice di hosting VST3 di JUCE: identità (nome, produttore, categoria), elaborazione a 44.1/48/96/192 kHz, latenza, parametro di bypass, salvataggio/ripristino dello stato |

## 5. Preset (QC)

1. `Presets/Authoring/factory_presets.py --check`: nomi unici (anche come file e risorse), scelte
   valide, ogni preset abilita almeno un motore, ordine = permutazione dei quattro moduli, almeno
   250 preset.
2. Calibrazione con `--render`: per ogni preset si rende il materiale sintetico di riferimento della
   sua categoria (voce, batteria, basso, chitarra, synth, piano, mix, master; 6 s, 48 kHz) con
   `zdist_render`, si misura la loudness integrata BS.1770-4 di ingresso e uscita e si corregge
   l'output gain fino a |Δ| ≤ 0.25 LU (massimo 4 iterazioni). Se dopo l'allineamento il picco
   supera +0.5 dBFS si attiva il soft ceiling a −0.3 dB e si ricalibra. I valori misurati sono
   scritti nel campo `calibration` di ogni file.
3. Test del plugin (punto 4) su tutti i preset incorporati.

Limite dichiarato: il materiale è sintetico; su registrazioni reali la differenza di loudness può
essere di qualche LU. AUTO GAIN compensa sul segnale reale.

## 6. CPU

`zdist_perf` misura il tempo CPU del thread (GetThreadTimes) per elaborare 3 s di rumore stereo a
blocchi da 512 campioni, per configurazioni rappresentative a 44.1/48/96/192 kHz, e lo divide per la
durata dell'audio (% di un core in tempo reale). Il tempo del thread esclude il carico di altri
processi; frequenza di clock e cache condivise possono comunque variare.

## 7. GUI

`zdist_ui_snapshot` rende l'editor fuori schermo dopo aver elaborato materiale sintetico (con
l'analizzatore armonico in esecuzione) e salva un PNG per pagina: serve per la revisione visiva
senza host. I dati mostrati vengono dai meter e dai tap del processore, non da simulazioni.

## 8. Non ancora eseguito

- pluginval: richiede il download dello strumento (da autorizzare); il test di hosting VST3 reale
  copre caricamento, elaborazione e stato, non l'intera batteria di pluginval.
- Test in DAW (automazione, sessioni salvate, offline bounce) e test d'ascolto: manuali, da fare.

## 9. Riproduzione

```powershell
.\scripts\build.ps1                                   # build Release + tutti i test (ctest)
python scripts\measure.py --render build\release\Tools\zdist_render.exe --perf build\release\Tools\zdist_perf.exe
python Presets\Authoring\factory_presets.py --render build\release\Tools\zdist_render.exe
build\release\Tools\zdist_ui_snapshot.exe ui.png 1200 820 saturator
```
