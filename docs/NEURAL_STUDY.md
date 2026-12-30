# ZYGOTE DISTORT — Studio: dove le reti neurali alzano davvero la qualità

26 dicembre 2026. Solo studio: nel plugin non è cambiato nulla, nessuna rete è stata addestrata e nessuna prova è stata
completata. I numeri vengono da calcoli su carta (`NEURAL_MATHEMATICS.md`) e dalla letteratura; le fonti, con l'indicazione di
cosa è stato letto e cosa no, sono in `research/research_notes/Reti neurali per la distorsione/`.

> **Aggiornamento del 30 dicembre 2026.** Le prime tre idee della tabella sono nella versione 0.4.0, **senza reti**: la prova
> chiesta da questo studio ("prima un algoritmo senza rete") è riuscita. Sugli accordi tenuti l'algoritmo toglie circa 11 dB di
> prodotti dissonanti su 16 possibili con la separazione perfetta (`DEVELOPMENT_LOG.md`). Una rete potrebbe aggiungere solo gli
> ultimi decibel e gli attacchi in modalità Live: nessun training è stato fatto, e parte solo su ordine del committente.

## 1. In breve

| Idea | Cosa dà all'utente | Serve una rete? | Giudizio |
|---|---|---|---|
| **Accordi puliti** (divisione in flussi) | Accordi e mix distorti senza fango; il suono pulito resta intatto | Forse: prima va provato un algoritmo senza rete | **Sì**, la più forte. Prima si ascolta il tetto |
| **LISTEN**, assistente d'ascolto | Registri 8 secondi, ricevi 3-4 proposte tarate sul tuo materiale, il plugin impara il tuo gusto | Quasi per niente | **Sì**, costa poco e serve a tutti |
| **ADAPT**, preset che si tarano da soli | Lo stesso preset dà la stessa quantità di distorsione su qualunque voce o strumento | No, basta una formula | **Sì, subito** |
| **Ampli e pedali impossibili dal vivo** | Circuiti completi, troppo pesanti da risolvere in tempo reale | Sì | **Sì, dopo**: il lavoro grosso è il circuito insegnante |
| **Lettore di file `.nam`** | Migliaia di ampli e pedali già catturati dagli utenti, con il budget ZHIA sopra | Reti già pronte, di altri | **Sì**, senza training |
| Separare gli strumenti di un mix in tempo reale | — | Sì | **No**: circa 1.5 dB di guadagno previsto |
| Rete al posto dei circuiti già risolti | Solo meno CPU | Sì | **No** come qualità; al massimo una modalità Eco |
| Rete contro l'aliasing a latenza zero | Meno aliasing in Zero Latency | Sì | **Non ora**: nessuna prova pubblicata che funzioni |

**Risposta alla domanda di fondo.** Una rete da sola non batte il DSP di questo plugin. Lo batte la coppia: il DSP calcola in
modo esatto, la rete decide ciò che una formula non può decidere, per esempio quali parziali appartengono allo stesso accordo.

**Il primo passo non è un training.** È un ascolto alla cieca dell'effetto ideale, ottenuto senza rete. Se il risultato perfetto
non ti convince, nessuna rete potrà farlo e non si spreca nulla.

## 2. Regola usata per scegliere

Un'idea passa solo se:

1. cambia qualcosa che si sente, o che si può fare solo così;
2. il DSP da solo non ci arriva;
3. il tetto teorico è abbastanza alto da reggere una rete imperfetta;
4. se la rete sbaglia, il suono non peggiora rispetto a oggi;
5. si può spegnere, e da spenta il plugin è identico al bit.

Ciò che il plugin ha già non va rifatto con una rete: riconoscimento della sorgente (90.8 %), mascheramento, budget armonico,
separazione esatta fra parte lineare e parte generata, circuiti risolti per campione, antialiasing.

## 3. Le idee promosse

### 3.1 Accordi puliti

**Problema.** Una curva di distorsione vede la somma delle note, non le singole note. Con quattro note di pari livello circa il
94 % dell'energia di terzo ordine è intermodulazione e solo il 6 % armoniche; in un mix con proporzioni comuni circa il 92 %. È il motivo per cui i power
chord suonano bene e gli accordi ricchi diventano fango. Dal pulito al distorto il voto degli ascoltatori scende da 7.40 a 6.06
per i power chord e da 6.96 a 3.89 per gli accordi minori (171 persone).

**Idea.** Dividere il segnale in 2 o 3 flussi con maschere che sommano a uno, distorcere ogni flusso da solo e sommare. Le note
che danno fastidio insieme finiscono in flussi diversi. Tre flussi bastano quasi sempre, perché ottave e quinte possono stare
insieme.

**Perché è robusta.** La parte lineare si calcola dall'ingresso intero, come oggi: un errore della rete tocca solo la
distorsione, mai il suono pulito. Un separatore di sorgenti non ha questa protezione.

**Due versioni.**

| | Studio | Dal vivo |
|---|---|---|
| Come divide | spettro, finestra di 85 ms o più | risonatori accordati sulle parziali |
| Latenza | circa 85-170 ms, dichiarata | nessuna |
| Attacco | diviso | tutto nel primo flusso, suona come oggi |
| Parziali separate (Mi maggiore aperto, calcolo) | 73 % a 85 ms | cresce dopo i primi 25-50 ms |

**Controllo.** Una manopola da 0 a 100 %. A 0 il motore è quello attuale, identico al bit. Serve anche per gusto: nel rock una
parte di intermodulazione piace, e una vecchia domanda di brevetto su una distorsione multibanda per chitarra la rimetteva di
proposito.

**Rete, se servirà.** Lavora sulle energie di circa 40-60 bande o parziali, non sull'audio: 20-90 mila pesi, un aggiornamento
ogni pochi millisecondi. La parente più vicina pubblicata, un riconoscitore di note causale, ha 86 mila pesi e 0.68 miliardi di
operazioni al secondo.

**Prima della rete:** lo stesso compito può farlo un algoritmo classico sul grafo delle parziali. La rete si addestra solo se lo
supera chiaramente.

**Novità.** Non ho trovato un prodotto o un articolo che assegni le parziali a distorsori paralleli per ridurre
l'intermodulazione. I più vicini:

- RipX separa un mix in note e ha un effetto di distorsione, ma è un editor offline;
- Ozone 11 può lavorare su uno stem alla volta e divide il segnale in transienti e sostenuto;
- un articolo DAFx usa 12 filtri a pettine fissi sulla chitarra: −11.6 dB di intermodulazione, ma altera la parte lineare;
- un brevetto statunitense attivo fino al 2036 (US10019980B1) distorce gruppi di modi. Le sue rivendicazioni sulla distorsione
  dipendono da un riverbero modale con gate, che qui non c'è. Prima di pubblicare conviene un controllo professionale.

**Rischi.** Non ho trovato un confronto alla cieca dello stesso accordo con e senza intermodulazione: l'effetto potrebbe piacere meno
del previsto. La CPU dei moduli cresce fino a tre volte (i thread delle bande già lo gestiscono). Sag e inviluppi devono ascoltare
la somma, non il singolo flusso.

### 3.2 LISTEN, l'assistente che prova davvero

**Come funziona.**

1. Premi LISTEN e suoni per 8 secondi. Il plugin sceglie i passaggi significativi.
2. Dici cosa vuoi: calore, grinta, densità, presenza, distruzione, oppure "come questo riferimento".
3. Il plugin valuta migliaia di combinazioni di algoritmo e drive con una formula sull'istogramma del tuo segnale, senza calcolare
   audio (`NEURAL_MATHEMATICS.md` 4.1).
4. Le migliori 20-30 vengono elaborate davvero dal motore, in sottofondo, su 1-2 secondi. Le finaliste su 8.
5. Ricevi 3-4 proposte diverse fra loro, a pari loudness, più la tua regolazione attuale.
6. Rispondi a qualche confronto. Il plugin ricorda il tuo gusto e la volta dopo parte da lì.

Il risultato sono parametri normali: modificabili, annullabili, senza costo di CPU mentre suoni.

**Perché è diverso.** Nella documentazione letta nessun assistente descrive insieme queste cose: provare le regolazioni con il
proprio motore sull'audio dell'utente, giudicare a parte ciò che la distorsione aggiunge, offrire più alternative, imparare dalle
risposte. Quello di Neutron 5 dà un solo punto di partenza e muove quattro controlli in modo uguale su tutte le bande. Una critica che
torna nei forum letti è che gli assistenti propongano sempre la stessa cosa.

**Cosa non richiede una rete:** loudness, mascheramento, asprezza, battimenti, ricerca, modello del gusto.

**Dove una rete piccola può servire:** correggere la formula per nastro, sag, fuzz e trasformatore, che hanno memoria. L'insegnante
è il nostro motore, quindi i dati sono illimitati e senza licenze.

**Da evitare:** usare come giudice una rete generica che collega audio e parole (CLAP). La sua correlazione con la ruvidità
percepita va da −0.07 a 0.23, contro 0.82 di una formula.

**Aspettativa onesta.** Negli studi sugli apparecchi acustici bastano 10-20 confronti su 3-4 assi, con un guadagno medio di 6.5 punti
su 100 rispetto alla regolazione automatica. Offrire più proposte conta di più: almeno una su due piace nel 67-74 % dei casi, contro
il 45-53 % di una proposta sola (studio su EQ e riverbero).

### 3.3 ADAPT, senza rete

Ogni preset di fabbrica contiene già la quantità di distorsione misurata quando è stato creato. Oggi il plugin riusa il drive, che
sul tuo materiale dà un altro risultato. Con ADAPT bastano pochi secondi di segnale e una formula per riportare quella quantità sul
tuo suono. È il rapporto fra beneficio e lavoro migliore di tutto lo studio.

Quanto cambi oggi un preset da un materiale all'altro non è ancora misurato. Un indizio dal kit di confronto: per arrivare allo stesso
livello di distorsione ZYGOTE ha richiesto drive da −7.5 a +14.5 dB su cinque materiali, con cinque algoritmi diversi.

La stessa formula può rendere **ZHIA predittivo**: il budget oggi misura per 200 ms e poi corregge; prevedendo la distorsione dallo
spettro d'ingresso, correggerebbe subito.

### 3.4 Ampli e pedali impossibili dal vivo

**Cosa dice la ricerca.** Imitare con una rete un circuito che già risolviamo fa risparmiare CPU ma non alza la qualità: le reti ben
documentate si fermano allo 0.3-1 % di errore. La qualità sale solo se l'insegnante è un circuito che dal vivo non può girare, per
esempio un amplificatore completo con trasformatore d'uscita e altoparlante che reagisce.

**Forma consigliata.** Unità ricorrenti lineari con antialiasing dentro la rete: 632 pesi, errore 0.40 %, 0.9 % di un processore M2 Pro
a 96 kHz, stabili per costruzione. In più un percorso lento separato per sag e bias, che da solo ha quasi dimezzato l'errore su un fuzz
con rilascio di 2.5 s.

**Il nostro vantaggio.** I simulatori possono dare ciò che manca a tutti: migliaia di posizioni delle manopole, manopole in movimento,
silenzio, bersagli esatti senza aliasing. Le reti non vincolate crepitano fino a −27 dBFS quando si muove una manopola sul silenzio.

**Costo vero.** Progettare e validare i circuiti completi. È un progetto a sé, da fare dopo le idee 3.1-3.3.

### 3.5 Lettore di file `.nam`

Il formato è aperto, il motore C++ è MIT e può stare in un plugin AGPL. L'utente potrebbe caricare catture di ampli e pedali e usarle
come un modulo qualsiasi. In teoria il gemello lineare si ricava dalla risposta della rete a un impulso piccolissimo, quindi budget,
monitor delle armoniche e protezione dei bassi funzionerebbero anche su una cattura (da provare). Servono il ricampionamento a 48 kHz e due librerie (Eigen,
nlohmann/json). Le licenze dei singoli file restano di chi li ha creati: noi non ne distribuiremmo.

## 4. Le idee bocciate, e perché

| Idea | Motivo |
|---|---|
| Separare gli strumenti di un mix in tempo reale | Le reti da 23 ms arrivano a 4.5-5.2 dB: secondo il calcolo toglierebbero circa 1.5 dB di intermodulazione. Offline circa 5 dB |
| Sostituire curve e circuiti attuali con reti | Oggi sono esatti; una rete aggiungerebbe errore |
| Antialiasing neurale a latenza zero | Nessun lavoro trovato. Campo aperto, ma ADAA e filtri a fase minima fanno già gran parte del lavoro |
| Acuti inventati da una rete nell'Exciter | Compito di SPECTRAIR e REPAIR, sarebbe un doppione |
| Riconoscimento della sorgente più grande | Il limite non è lì: 90.8 % con 21 numeri |
| Comandi a parole ("più caldo") | Il giudizio delle reti testo-audio sulla distorsione è inaffidabile |

## 5. Errori trovati sulla carta, prima di qualunque training

È la parte che nelle altre sessioni è arrivata troppo tardi.

| Errore che avremmo fatto | Come si evita |
|---|---|
| Premiare la rete che distorce meno: con maschere uguali tutto scende, armoniche comprese | Si misura il rapporto fra intermodulazione e armoniche, a pari distorsione totale |
| Guardare solo coppie di parziali | I prodotti di tre parziali sono i più forti negli accordi: entrano nel costo |
| Considerare innocui i prodotti a pochi hertz da una parziale | Sono battimenti lenti, probabilmente i più sgradevoli: peso alto |
| Finestra troppo corta per i bassi, come in REPAIR | Terza sul Mi basso: servono 95-190 ms. Sotto 10 ms nessuna rete separa un accordo |
| Flussi che si scambiano da un istante all'altro | Costo sui cambi, la rete riceve la propria decisione precedente |
| Note separate da registrazioni sommate a tavolino | Addestrare solo su note sintetiche porta a 0.74 dB, su registrazioni vere a 5.75: servono dati veri |
| Insegnante pulito, allieva che produce aliasing | Attivazione con antiderivata a 2x, esame con sinusoidi |
| Mezza precisione su stati lenti | In FP16 a 48 kHz il decadimento più lungo è 43 ms: si resta in FP32 |
| Giudicare solo con numeri, come in VOICE | L'errore usato di solito per gli ampli ha correlazione di appena −0.31 con l'ascolto: decide l'orecchio |
| Stesso chitarrista o stessa canzone in studio ed esame | Divisione per autore; con 8 autori si vedono solo differenze grandi |
| 44.1 e 48 kHz trattati allo stesso modo | Bande definite in hertz e prova a entrambe le frequenze |
| Motore C++ diverso da Python | Confronto con pesi casuali prima di addestrare |

## 6. Cancelli prima del training

Ogni cancello si supera prima di aprire il successivo. Le soglie sono proposte mie.

| | Cosa | Passa se |
|---|---|---|
| **0. Ascolto del tetto** | Stesso accordo: com'è oggi, ogni corda distorta da sola, filtri a pettine, crossover attuale. A pari loudness, alla cieca | Preferisci chiaramente la versione ideale |
| **1. Senza rete** | Algoritmo sul grafo delle parziali | Se arriva vicino all'ideale, si usa quello e ci si ferma qui |
| **2. Dati e giudice** | Allineamento, autori, banda vera; il giudice deve bocciare silenzio, copia, copia abbassata, maschera costante | Nessun difetto aperto |
| **3. Catena completa** | La rete impara a memoria un solo gruppo di esempi; derivate controllate; Python e C++ uguali | Tutto torna |
| **4. Pilota** | 2 dimensioni × 3 quantità di dati × 4 ripetizioni, ognuna con programma completo ad almeno il 5 % della durata finale | Vince in oltre il 75 % dei casi su autori mai visti |
| **5. Previsione** | Curva pessimista, che deve indovinare una prova più lunga | Il pessimismo batte comunque il DSP |
| **6. Le tue orecchie** | Ascolto del pilota | Sì tuo |
| **7. Il tuo ordine** | Ti dico minuti esatti, risultato atteso e cosa può andare storto | Lo decidi tu |

Un pilota boccia bene ma promette male: con l'1 % della durata l'ordine finale si indovina poco (correlazione 0.38-0.48), con il 5 % meglio
(0.67-0.74). Sono dati su reti per immagini; per l'audio non ne ho trovati.

## 7. Training veloce sulla RTX 2060

La velocità viene soprattutto dalla matematica, non dai trucchi:

1. **Niente audio nel ciclo.** Il costo dell'intermodulazione si calcola sugli spettri in forma chiusa. Il distorsore vero serve solo
   nella rifinitura e nell'esame.
2. **Niente etichette.** Il costo si applica a qualunque registrazione, anche senza note separate.
3. **Dati creati sulla scheda**, comprese le variazioni di livello, accordatura e rumore.
4. **Più prove insieme.** 8-16 varianti fuse in un solo processo: da 3.6 a 6.3 volte più lavoro al secondo su una scheda della stessa
   generazione, con più memoria della nostra.
5. **Precisione FP32.** Su una 2060 mobile sotto Windows la mezza precisione ha rallentato una rete piccola di 1.4 volte.
6. **Reti ricorrenti: un solo kernel compilato** per il ciclo nel tempo, su migliaia di segmenti brevi.
7. **Ricetta semplice:** AdamW, discesa lineare del passo fino a zero, media dei pesi. SOAP solo come prova per i circuiti.

Durate: non ne prometto, perché il tempo per passo va misurato a scheda libera. Propongo dei tetti: 30 minuti per il pilota, 90 per il
training definitivo. Se i conti dicono di più, te lo dico prima.

## 8. Dati

| Insieme | Uso | Licenza | Nota |
|---|---|---|---|
| GuitarSet | Esame e rifinitura: 6 canali per corda, circa 3 ore | CC BY 4.0 | 8.2 GB, da approvare. Solo chitarra acustica, 6 chitarristi |
| Simulatori interni | Circuiti e correzione della formula | Nostri | Illimitati |
| Guitar-TECHS | Chitarra elettrica, prove | CC BY 4.0 | 4.1 GB, senza corde separate |
| Stem già sul PC (MUSDB18) | Prove sui mix | Solo uso accademico | Solo locali, mai nel repository |

Proposta: i pesi pubblicati nel plugin nascono solo da dati con licenza libera e dai nostri simulatori. Vale anche per il passato: il
riconoscimento della sorgente della 0.3.0 è stato addestrato sulle anteprime MUSDB18, che sono per uso accademico. Se vuoi una
situazione pulita, si può riaddestrare su dati liberi: è un modello minuscolo e non serve la scheda grafica.

## 9. Nel plugin

- Interruttore spento di fabbrica; da spento uscita identica al bit alla 0.3.0.
- Calcolo scritto in casa in C++ con AVX2, pesi dentro il plugin, nessuna libreria esterna per le reti nostre. Con i motori generici
  provati in letteratura il tempo reale non era garantito.
- La rete lavora a passi piccoli distribuiti nel tempo; se è in ritardo vale l'ultima decisione, senza interrompere l'audio.
- La latenza della versione Studio è dichiarata all'host. La versione dal vivo non ne aggiunge.
- I preset vecchi non cambiano.

## 10. Ordine consigliato

1. **Ascolto del tetto per Accordi puliti**, quando il PC è libero: costa poco e decide la sorte dell'idea più forte. Per giudicare su
   chitarra vera serve GuitarSet (8.2 GB, da approvare).
2. **ADAPT e ZHIA predittivo**: nessuna rete, beneficio per tutti.
3. **LISTEN**: usa la formula del punto 2.
4. **Accordi puliti**: prima l'algoritmo, poi, se serve, la rete.
5. **Lettore `.nam`**.
6. **Ampli completi** come progetto separato.

## 11. Cosa non è verificato

- Quanto l'intermodulazione tolta si senta davvero: il calcolo misura energia, non udibilità.
- Se l'effetto ideale piaccia: non ho trovato studi, lo decide il cancello 0.
- La novità: 13 ricerche in rete e nei brevetti di Google; archivi europeo, giapponese e cinese non consultati.
- Tempi di training sulla 2060 e costi di CPU delle reti proposte: nessuna misura.
- Tre prove numeriche preparate per questo studio sono state interrotte, perché il PC serviva a un training. Non hanno prodotto risultati
  e nessun numero di questo documento viene da lì.
