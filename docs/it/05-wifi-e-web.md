# 5. Wi-Fi e web

[Indice della documentazione](../README.md) · [English](../en/05-wifi-and-web.md) · **Italiano**

L'ESP32-S3 ha una sola radio Wi-Fi. TrailSense la usa in due modi, mai insieme:

| Modo | Quando | A cosa serve |
|---|---|---|
| **Stazione** | La accendi dall'app Wi-Fi | Collegarsi alla rete di casa, sincronizzare l'ora con NTP |
| **Hotspot (soft-AP)** | Pressione lunga nella schermata Tastiera o Velocità | Il telefono si collega **direttamente al dispositivo**, ovunque, anche senza campo |

## Modo stazione e NTP

Passo per passo nella [Guida utente](04-guida-utente.md#wi-fi-e-ora).
Codice: `src/wifi/WiFiManager.*` (macchina a stati della radio) e
`src/wifi/TimeSyncManager.*` (NTP, priorità NTP > GPS > manuale).

- Credenziali salvate in NVS, **non cifrate**.
- Il Wi-Fi si spegne durante una registrazione (circa 80 mA) e torna dopo.
- Fuso orario POSIX TZ (predefinito `CET-1CEST,M3.5.0/2,M10.5.0/3`).

## L'hotspot del dispositivo

Su un sentiero di solito non c'è una rete, quindi il dispositivo può diventare
access point e servire due piccole pagine web. **Non parte mai da solo**, solo
con una pressione lunga, e la schermata che l'ha avviato lo spegne quando esci.

| Parametro | Valore (`src/Config.h`) |
|---|---|
| Nome rete (SSID) | `TrailSense` |
| Password | `trailsense1` |
| Indirizzo | `http://192.168.4.1` |

> La password è una stringa fissa nel firmware: evita che l'access point sia
> aperto, niente di più. Chi legge il firmware la legge. Cambia
> `WEB_AP_PASSWORD` prima di compilare il tuo dispositivo.

Qualsiasi indirizzo digiti riceve la pagina attiva.

### Pagina tastiera

Apri un campo di testo sul dispositivo (nome percorso, password Wi-Fi, nome
esperimento) e fai una **pressione lunga** per avviare l'hotspot. Sul telefono
collegati a `TrailSense` e apri `192.168.4.1`: trovi una casella di testo
sincronizzata col dispositivo. **Accetta** e **Annulla** chiudono la tastiera
sul dispositivo.

### Pagina velocità

Nella schermata **Velocità** una **pressione lunga** avvia l'hotspot in modalità
velocità: la pagina mostra km/h e direzione, aggiornati più volte al secondo.
Utile col telefono sul manubrio della bici.

### API HTTP

**Modalità tastiera**

| Metodo | Percorso | Corpo / risposta |
|---|---|---|
| GET | `/api/state` | `{"title":"Nome","text":"testo","max":24,"masked":false}` |
| POST | `/api/text` | Corpo: il testo completo (plain). Risposta `ok` |
| POST | `/api/accept` | Conferma la tastiera. Risposta `ok` |
| POST | `/api/cancel` | Annulla la tastiera. Risposta `ok` |

**Modalità velocità**

| Metodo | Percorso | Risposta |
|---|---|---|
| GET | `/api/speed` | `{"fix":true,"kmh":4.3,"course":true,"deg":127}` |

`course` è `false` quando la direzione non è affidabile.

### Come è fatto

`src/web/LocalWebServer.*`: un solo server con un `WebMode` (`None`,
`Keyboard`, `Speed`), perché il chip non può avere due access point insieme.
All'attivazione spegne prima il modo stazione; alla disattivazione restituisce
la radio e riaccende la stazione solo se le Impostazioni lo prevedono. Il task
web gira sul core 0 e l'interfaccia sul core 1: ogni campo condiviso è protetto
da un breve mutex.

Esempio con `curl` da un portatile collegato all'hotspot:

```bash
curl http://192.168.4.1/api/speed
curl -X POST --data "Monte Velino" http://192.168.4.1/api/text
curl -X POST http://192.168.4.1/api/accept
```

Avanti: [Bluetooth e app Android](06-bluetooth-e-app-android.md).
