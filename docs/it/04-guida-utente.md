# 4. Guida utente

[Indice della documentazione](../README.md) · [English](../en/04-user-guide.md) · **Italiano**

> **Prima la sicurezza.** TrailSense è un prototipo sperimentale. Non sostituisce
> mappa, bussola, un GPS certificato o le normali precauzioni in montagna. Leggi
> [l'avvertenza di sicurezza](12-problemi-faq.md#avvertenza-di-sicurezza) prima di usarlo.

Indice: [Pulsanti](#i-cinque-pulsanti) · [Barra di stato](#la-barra-di-stato) ·
[Home](#home) · [Registrare](#registrare-un-percorso) · [Tornare indietro](#tornare-indietro) ·
[Esperimento pressione](#lesperimento-pressionequota) · [Ambiente](#ambiente) ·
[Posizione e velocità](#posizione-e-velocità) · [Wi-Fi e ora](#wi-fi-e-ora) ·
[Calibrazione](#calibrazione) · [Diagnostica](#diagnostica) · [Impostazioni](#impostazioni) ·
[Script](#script)

## I cinque pulsanti

| Pulsante | Pressione breve | Pressione lunga |
|---|---|---|
| **SU** | Su / aumenta *(si ripete se tenuto)* | — |
| **GIÙ** | Giù / diminuisce *(si ripete se tenuto)* | — |
| **SINISTRA** | Indietro / annulla | **Torna alla Home** |
| **DESTRA** | Pagina successiva / azioni | — |
| **OK** | Conferma / seleziona | Azione contestuale della schermata |

SU e GIÙ si ripetono se tenuti premuti e accelerano dopo circa 2,5 secondi.
SINISTRA, DESTRA e OK non si ripetono: tenerli premuti è un comando diverso.

### Combinazioni

| Combinazione | Effetto |
|---|---|
| SU + GIÙ | Cicla la luminosità (100 → 70 → 35 → 10 %) |
| SINISTRA + DESTRA tenuti 3 s | Salva tutto e riavvia |

Mentre tieni premuti due pulsanti insieme i loro comandi singoli **non**
scattano: una combinazione voluta non fa altro per sbaglio.

Gli stessi cinque comandi sono disponibili senza fili dall'[app Android](06-bluetooth-e-app-android.md).

## La barra di stato

Sempre in alto, 13 pixel:

```
[GPS 7] [REC] 14:35  [wifi] [bat]
```

- **Icona GPS + numero**: satelliti agganciati. Verde = fix buono, ambra =
  debole, rosso = nessun fix.
- **Pallino rosso lampeggiante**: registrazione in corso. Due barrette = pausa.
- **Ora**: sorgente NTP > GPS > manuale. `--:--` se non è mai stata impostata.
- **Icona Wi-Fi**: solo con la radio accesa. Un **triangolo di avviso** la
  sostituisce durante un allarme.
- **Batteria**: mostrata solo con il partitore opzionale; altrimenti contorno
  vuoto e `BAT --` in Diagnostica.
- **La riga sotto la barra** diventa ambra o rossa durante un allarme.

## Home

La Home è una griglia di 13 app. Muoviti con le frecce, apri con **OK**.

| App | A cosa serve |
|---|---|
| Pressione | Esperimenti pressione/quota |
| Ambiente | Temperatura, umidità, pressione, registrazione |
| Posizione | Tutti i campi GPS |
| Sensori | Valori in tempo reale di ogni sensore |
| Registra | Avvia la registrazione di un percorso |
| Percorsi | Percorsi salvati: dettagli, azioni, eliminazione |
| Ritorno | Segui indietro un percorso salvato |
| Velocità | Tachimetro e statistiche di sessione |
| Wi-Fi | Stato, reti, azioni |
| Impostazioni | Tutti i parametri |
| Calibrazione | Assi IMU, bias, barometro |
| Diagnostica | Hardware, memoria, task, test |
| Script | Esegue lo script utente (vedi [Scripting](07-scripting.md)) |

## Registrare un percorso

1. Home → **Registra** → **OK**.
2. Digita un nome sulla tastiera (viene proposta data e ora) → **OK lungo** per
   confermare. Puoi scriverlo anche dal telefono: vedi
   [Wi-Fi e web](05-wifi-e-web.md#pagina-tastiera) o l'[app Android](06-bluetooth-e-app-android.md).
3. Il dispositivo passa in **ATTESA FIX**. Il file viene creato solo quando
   arriva un fix valido: se rinunci prima, non resta niente sul disco.
4. Da qui:

| Comando | Effetto |
|---|---|
| **OK** | Pausa / riprendi |
| **OK lungo** | Ferma e salva (chiede conferma) |
| **DESTRA** | Segna un waypoint nella posizione attuale |
| **SU / GIÙ** | Alterna vista mappa e statistiche |
| **SINISTRA lungo** | Torna alla Home, **la registrazione continua** |

La mappa dal vivo è sempre **con il Nord in alto** e si adatta alla zona
percorsa. La barra di scala in basso a destra dice quanto è grande.

### Quando viene salvato un punto

Non "una volta al secondo". Un punto viene scritto quando **almeno una** di
queste è vera:

- è passato l'intervallo minimo **e** hai percorso la distanza minima
  (predefiniti 1 s e 3 m, modificabili in Impostazioni);
- la direzione è cambiata di oltre 25°: la curva viene salvata subito perché il
  disegno non la tagli;
- sono passati 30 s senza nient'altro (battito, così anche una sosta lunga
  lascia traccia).

La quota non decide mai quando salvare. Sotto 0,5 m/s scatta **solo** il
battito: è questa regola che evita che una sosta pranzo diventi una nuvola di
duemila punti sovrapposti.

### Se il dispositivo si spegne durante la registrazione

I punti stanno in RAM e vengono scritti su flash ogni 10 punti o ogni 15
secondi. Nel caso peggiore perdi circa dieci secondi di cammino. Al riavvio il
firmware trova il file interrotto, lo tronca a un numero intero di punti,
ricalcola statistiche e checksum e lo marca **"recuperato"** (nella lista ha un
`!` davanti). **Non viene mai cancellato niente.**

## Tornare indietro

1. Home → **Percorsi** → scegli la traccia → **OK**.
2. **DESTRA** per le azioni → **Segui al contrario** → **OK**.

| Comando | Effetto |
|---|---|
| **SU / GIÙ** | Alterna mappa e dati |
| **DESTRA** | Nord in alto ↔ direzione in alto |
| **OK lungo** | Termina la navigazione |

Sulla mappa la parte già percorsa è grigia, quella da fare è azzurra. Il
cerchio bianco sei tu; l'anello diventa rosso se esci dalla traccia.

### La direzione, leggi questo

Il dispositivo può mostrarti una **freccia** solo se sa in che direzione sei
girato, e lo sa **solo mentre cammini**.

- **Mentre cammini** (oltre circa 1,2 m/s): freccia piena. Girati finché punta
  in alto e stai andando bene.
- **Da fermo**: **niente freccia**. Vedi una rosa dei venti vuota, la direzione
  cardinale del prossimo obiettivo (per esempio "NE 47") e la scritta
  *"cammina qualche m"*.

Non è un difetto: è l'unica risposta onesta. Senza magnetometro una freccia da
fermo punterebbe sicura in una direzione a caso, e in un bosco al crepuscolo è
peggio di nessuna freccia. **Cosa fare:** cammina dieci metri in qualsiasi
direzione e la freccia compare.

La mappa "direzione in alto" è disponibile solo con direzione affidabile e
torna da sola a Nord in alto scrivendo **N-UP!** in ambra se la perde.

### Se esci dalla traccia

Oltre 30 m di scarto laterale compare **"RIENTRA SUL PERCORSO"** con la
distanza dal punto più vicino. Il dispositivo ti guida **verso quel punto della
traccia già percorsa**, mai verso una scorciatoia: non conosce il terreno in
mezzo. L'avviso sparisce entro 20 m (l'isteresi evita il lampeggio).

## L'esperimento pressione/quota

Misura direttamente come la pressione cala con la quota, usando solo il
barometro e il GPS del dispositivo.

### Preparare

Home → **Pressione** → **+ Nuovo esperimento** → dai un nome (per esempio
"Piani del palazzo", "Monte Velino").

### Calibrare la quota

Un barometro **non può** conoscere la quota assoluta senza un riferimento. Due
modi, entrambi con **OK lungo**:

- **Da GPS (modo A).** Alla prima misura con fix valido il dispositivo usa quota
  GPS e pressione misurata per calcolare la pressione al livello del mare e la
  tiene per tutta la sessione: `p0 = p / (1 − h/44330)^5.255`. Immediato, eredita
  l'errore verticale del GPS (tipicamente 5–15 m).
- **QNH manuale (modo B).** Inserisci la pressione al livello del mare di un
  aeroporto o di una stazione meteo. Più preciso se recente, ed è **l'unica
  opzione al chiuso**.

Il riferimento è salvato *con la sessione*: **le differenze fra i punti restano
valide anche se il valore assoluto non lo fosse.**

### Prendere una misura

**+ Nuova misura** → **OK**. Una finestra di 5 secondi raccoglie ogni lettura.
Alla fine vedi media e **deviazione standard**: una mano sul sensore, una
raffica o una porta che sbatte producono parecchi pascal di scarto e la misura
viene marcata **INSTABILE**. Decidi tu se tenerla.

Ogni misura salva: numero, timestamp UTC, lat/lon, quota GPS, quota
barometrica, HDOP, satelliti, pressione in Pa e hPa, media, deviazione,
temperatura, umidità, QNH usato e una nota.

### Analizzare

**DESTRA** cicla tre viste:

- **Misure**: l'elenco. **OK lungo** su una misura la elimina (con conferma).
- **Grafico**: quota in ascissa, pressione in ordinata. Con almeno due quote
  diverse sovrappone la **retta di regressione** e il coefficiente *r*.
- **Analisi**: minimi, massimi, medie, dislivello, salto di pressione, pendenza
  in **hPa/m** e correlazione.

Vicino al livello del mare la pendenza attesa è circa **−0,12 hPa/m**: ogni
8,3 m di salita la pressione cala di circa 1 hPa. Un *r* sopra 0,99 indica un
buon esperimento.

## Ambiente

Home → **Ambiente**.

- **SU / GIÙ**: cambia la grandezza in evidenza
- **DESTRA**: intervallo di registrazione (1 s, 5 s, 30 s, 1 min, 5 min)
- **OK**: avvia / ferma la registrazione
- **OK lungo**: azzera minimi, massimi e medie

Il grafico in basso copre circa sei minuti.

> **Sulla temperatura.** Il BME280 sta a pochi centimetri dall'ESP32-S3 e dal
> display retroilluminato, quindi legge tipicamente **1–3 °C in più**
> dell'aria. Correggilo in *Impostazioni → Offset temp*. Il valore non corretto
> resta visibile in *Sensori → Ambiente* come "Temp raw".

## Posizione e velocità

**Posizione** mostra tutti i campi GPS su due pagine: latitudine, longitudine,
quota, satelliti, HDOP, qualità del fix, direzione, velocità e ora.

**Velocità** è un tachimetro con statistiche di sessione (massima, media,
distanza, tempo). Con una pressione lunga avvia l'hotspot e la stessa lettura
compare sul telefono: vedi [Wi-Fi e web](05-wifi-e-web.md#pagina-velocità).

## Wi-Fi e ora

Home → **Wi-Fi**. **DESTRA** cicla Stato, Reti e Azioni.

1. **Azioni → Accendi Wi-Fi**
2. **Azioni → Cerca reti**
3. **Reti** → scegli la tua → **OK** → digita la password (mascherata) → **OK lungo**

La password viene salvata in NVS e riusata. **Non è cifrata.** L'ora si
sincronizza alla prima connessione, o con **Azioni → Sincronizza ora**. Ordine
di affidabilità: **NTP > GPS > manuale**. Il Wi-Fi **si spegne da solo**
durante una registrazione (circa 80 mA risparmiati); modificabile in
*Impostazioni → Off in reg.*

## Calibrazione

Home → **Calibrazione**. **DESTRA** cicla Assi, Azioni e Barometro.

- **Assi** mostra accelerazioni e velocità angolari come barre e un orizzonte
  artificiale. In piano con lo schermo in su deve leggere circa
  **X=0, Y=0, Z=+1**. Se si muove la barra sbagliata, vai in
  **Azioni → Orientamento modulo** e cicla gli otto montaggi.
- **Azioni → Calibra giroscopio**: appoggialo e non toccarlo. La procedura
  **rifiuta** di mediare un giroscopio in movimento e riparte se lo disturbi.
  **Calibra gyro + accel** aggiunge l'offset dell'accelerometro e richiede il
  dispositivo in piano, schermo in su.
- **Barometro → OK** calibra la quota barometrica sulla quota GPS attuale.

## Diagnostica

Home → **Diagnostica**, quattro pagine:

1. **Hardware**: cosa è stato trovato all'avvio e a quale indirizzo
2. **Memoria**: SRAM, PSRAM, flash, filesystem, frammentazione
3. **Task**: stack libero dei dieci task, contatori di errore
4. **Test**: scansione I²C, test schermo, test pulsanti, verifica memoria, dump
   del log su USB, **formattazione** (con conferma, distruttiva)

Se un modulo manca il dispositivo **continua a funzionare** e lo dice qui.

## Impostazioni

Tutti i parametri in una lista, divisi per sezione. **SU / GIÙ** per muoversi,
**OK** per modificare, **SU / GIÙ** per cambiare il valore, **OK** per
confermare. La riga in modifica è ambra.

Le modifiche vengono scritte **tre secondi dopo che smetti di premere**: tenere
premuto il cursore della luminosità produce una scrittura sola.

Il fuso orario è una stringa **POSIX TZ**, che cambia l'ora legale da sola.
Predefinito per l'Italia:

```
CET-1CEST,M3.5.0/2,M10.5.0/3
```

## Script

Home → **Script** esegue lo script salvato sul dispositivo (o una demo
integrata). **OK** lo ricarica. Come scriverne e caricarne uno:
[Scripting](07-scripting.md).

Avanti: [Wi-Fi e web](05-wifi-e-web.md).
