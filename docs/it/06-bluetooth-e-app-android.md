# 6. Bluetooth LE e app Android

[Indice della documentazione](../README.md) · [English](../en/06-bluetooth-and-android-app.md) · **Italiano**

TrailSense espone un servizio GATT Bluetooth LE che trasforma il telefono in un
sesto dispositivo di ingresso senza fili. A differenza dell'hotspot è **sempre
acceso**: esiste perché anche una versione senza pulsanti fisici resti usabile.

Il dispositivo si annuncia come **`TrailSense`** (`BLE_DEVICE_NAME` in `src/Config.h`).

## Servizio GATT

| Elemento | UUID | Proprietà |
|---|---|---|
| Servizio | `c6f2b900-3b7e-4a1a-9c1e-8f6a2b6a0001` | |
| CONTROL | `c6f2b900-3b7e-4a1a-9c1e-8f6a2b6a0002` | write |
| TEXT | `c6f2b900-3b7e-4a1a-9c1e-8f6a2b6a0003` | write, notify |
| TRACKS | `c6f2b900-3b7e-4a1a-9c1e-8f6a2b6a0004` | read, write |
| SCRIPT | `c6f2b900-3b7e-4a1a-9c1e-8f6a2b6a0005` | write |

### CONTROL: pulsanti

Scrivi **un byte per pressione**. Maiuscola = pressione breve, minuscola = lunga.

| Byte | Significato | Byte | Significato |
|---|---|---|---|
| `U` / `u` | Su | `R` / `r` | Destra |
| `D` / `d` | Giù | `O` / `o` | OK |
| `L` / `l` | Sinistra (lunga = Home) | `A` | Accetta tastiera |
| | | `C` | Annulla tastiera |

Ogni byte diventa un `input::InputEvent` nella stessa coda dei pulsanti fisici.

### TEXT: tastiera sincronizzata

Il contenuto UTF-8 della tastiera, sincronizzato nei due sensi: il telefono
scrive mentre digiti, il dispositivo notifica quando il testo cambia o si apre
una nuova tastiera.

### TRACKS: elenco ed eliminazione

- **Read** restituisce l'elenco come righe separate da tabulazioni:
  `id <TAB> nome <TAB> durata_s <TAB> distanza_m`.
- **Write** `D` seguito dall'id (per esempio `D12`) mette in coda
  un'eliminazione.

Entrambe passano da `storage::TrackStorage`, mai direttamente dalla callback
BLE: quelle girano sul task di Bluedroid, con uno stack troppo piccolo per
scorrere il filesystem.

### SCRIPT: caricamento

Protocollo a blocchi, un byte di comando davanti a ogni scrittura:

| Comando | Contenuto | Effetto |
|---|---|---|
| `C` | un pezzo dello script | Accoda al buffer |
| `E` | l'ultimo pezzo (anche vuoto) | Accoda e **salva** |
| `R` | niente | Scarta il buffer |

Uno script corto sta in una scrittura: `E` + tutto il testo. Limite totale
16 KB. Dettagli in [Scripting](07-scripting.md#caricare-uno-script).

## TrailSense Remote (app Android)

Sorgenti in [`remote-app/`](../../remote-app). Kotlin, Jetpack Compose, tema
scuro, Android 6.0+ (minSdk 23, targetSdk 35). Un APK pronto è nella
[release](https://github.com/diegobruvhrpiugvjrigjtibjte/trailsense/releases/latest).

Cosa fa:

- Cerca `TrailSense`, si collega e mantiene la connessione in un servizio in
  primo piano (`BleRemoteService`), anche a schermo spento.
- Telecomando con i cinque pulsanti; le pressioni lunghe inviano i codici minuscoli.
- Un campo di testo sincronizzato con la tastiera del dispositivo, con
  **Conferma** e **Annulla**.
- **Percorsi**: elenco con durata e distanza, aggiorna, elimina con conferma.
- **Script**: editor con due esempi (demo e GPS), inviato a blocchi.

### Compilare l'app

Serve Android Studio (o JDK 17 + Android SDK 35).

```bash
cd remote-app
# Windows: gradlew.bat assembleDebug
./gradlew assembleDebug
# APK: app/build/outputs/apk/debug/app-debug.apk
```

Se Android Studio non l'ha fatto, crea `remote-app/local.properties` con
`sdk.dir=` che punta al tuo Android SDK. Installa l'APK, concedi i permessi
Bluetooth ("Dispositivi nelle vicinanze" da Android 12), accendi TrailSense e
premi **Connetti**.

### Senza l'app

Va bene qualsiasi app BLE generica che sappia scrivere su una caratteristica,
per esempio nRF Connect: collegati a `TrailSense`, apri il servizio e scrivi
`O` su CONTROL per premere OK.

Avanti: [Scripting](07-scripting.md).
