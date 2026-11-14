# 3. Compilare e caricare

[Indice della documentazione](../README.md) · [English](../en/03-build-and-flash.md) · **Italiano**

Due modi per mettere il firmware sulla scheda:

- **A. Caricare il firmware già compilato** dall'[ultima release](https://github.com/diegobruvhrpiugvjrigjtibjte/trailsense/releases/latest). Non serve nessun ambiente di sviluppo.
- **B. Compilare dai sorgenti** con PlatformIO. Serve se cambi pin o codice.

## A. Caricare il firmware già compilato

La release contiene `trailsense-firmware-1.0.0.zip` con quattro file e i loro
indirizzi:

| File | Indirizzo |
|---|---|
| `bootloader.bin` | `0x0` |
| `partitions.bin` | `0x8000` |
| `boot_app0.bin` | `0xe000` |
| `firmware.bin` | `0x10000` |

### Dal browser (Chrome o Edge)

1. Apri l'[ESP Web Flasher di Espressif](https://espressif.github.io/esptool-js/).
2. Collega la scheda con un cavo USB dati. Se non viene vista, tieni premuto
   **BOOT**, premi e rilascia **RESET**, poi rilascia **BOOT**.
3. Premi **Connect** e scegli la porta seriale.
4. Aggiungi i quattro file con gli indirizzi della tabella e premi **Program**.

### Con esptool (Python)

```bash
pip install esptool
esptool.py --chip esp32s3 --baud 921600 write_flash --flash_mode dio --flash_size 16MB \
  0x0 bootloader.bin 0x8000 partitions.bin 0xe000 boot_app0.bin 0x10000 firmware.bin
```

Su Windows la porta viene trovata da sola; aggiungi `--port COM5` (o il numero
giusto) se hai più dispositivi seriali.

## B. Compilare dai sorgenti

### Requisiti

- [PlatformIO Core](https://platformio.org/install/cli) (`pip install platformio`)
  o l'estensione PlatformIO per VS Code.
- Git, oppure lo ZIP dei sorgenti dalla pagina delle release.
- Solo per i test su PC: un compilatore C++17 (gcc, clang o MSVC).

La prima compilazione scarica la toolchain ESP32 e due librerie (LovyanGFX e
TinyGPSPlus), qualche centinaio di megabyte in tutto.

### Comandi

```bash
git clone https://github.com/diegobruvhrpiugvjrigjtibjte/trailsense.git
cd trailsense

pio run -e trailsense                 # compila il firmware
pio run -e trailsense -t upload       # compila e carica via USB
pio run -e trailsense -t uploadfs     # scrive l'immagine LittleFS (opzionale)
pio device monitor                    # apre la console USB
pio test -e native                    # test su PC, senza scheda
pio check -e trailsense --skip-packages   # analisi statica (cppcheck)
```

> `uploadfs` **cancella tutta la partizione LittleFS**, percorsi compresi.
> Esportali prima con la [console USB](08-console-usb-e-dati.md). È opzionale:
> il firmware crea `/tracks`, `/exp` e `/envlog` al primo avvio.

### Arduino IDE

`TrailSense.ino` esiste solo perché la cartella si apra nell'Arduino IDE; il
vero punto di ingresso è `src/main.cpp`. PlatformIO è fortemente consigliato
perché fissa versione della piattaforma, librerie e tabella delle partizioni.

### Versioni delle librerie

| Libreria | Versione | Perché |
|---|---|---|
| `lovyan03/LovyanGFX` | ^1.1.16 | Driver display: supporto ESP32-S3 maturo, DMA SPI, sprite, offset corretti del pannello 80×160 |
| `mikalhart/TinyGPSPlus` | **1.0.3** (fissata) | Parser NMEA collaudato con campi custom GGA/GSA. La 1.1.0 ha rinominato l'header e rompe la compilazione |

I driver **BME280 e MPU6050 sono scritti da zero** sui datasheet Bosch e
InvenSense: sondano entrambi gli indirizzi, distinguono BME280 da BMP280,
applicano filtri di plausibilità, contano gli errori per la diagnostica e
gestiscono una calibrazione non bloccante.

## Modalità flash e PSRAM

`platformio.ini` usa **flash DIO e nessuna PSRAM**
(`board_build.arduino.memory_type = dio_qspi`), non il QIO + OPI nominale del
N16R8. Sulla scheda di sviluppo l'accesso quad alla flash era inaffidabile
(LittleFS non si montava nemmeno dopo una cancellazione completa) e la flash
DIO insieme alla PSRAM ottale da 8 MB andava in crash all'avvio dentro l'SDK.
DIO senza PSRAM si avvia in modo affidabile e monta la memoria.

Ogni allocazione in PSRAM ha un ripiego in RAM interna
(`src/utils/MemoryUtils.cpp`), quindi il firmware gira sui 320 KB di SRAM
interna. La conseguenza visibile è che il buffer della navigazione di ritorno
contiene **512 punti** invece di 4 096, e il dispositivo lo dichiara. Se la tua
scheda regge QIO + OPI puoi provare `memory_type = qio_opi` e `flash_mode = qio`.

## Tabella delle partizioni

`partitions.csv`, 16 MB:

| Nome | Tipo | Dimensione | Uso |
|---|---|---|---|
| nvs | data | 20 KB | Impostazioni, credenziali Wi-Fi, bias IMU |
| otadata | data | 8 KB | Scelta dello slot OTA |
| app0 / app1 | app | 4 MB ciascuno | Due slot firmware |
| littlefs | data | circa 7,9 MB | Percorsi, esperimenti, log ambiente, script |
| coredump | data | 64 KB | Dump dei crash |

## Flag di compilazione

Impostati in `platformio.ini`, documentati in `src/Config.h`:

| Flag | Predefinito | Effetto |
|---|---|---|
| `TS_LOG_LEVEL` | 3 | 0 = spento … 4 = debug |
| `TS_ENABLE_BATTERY_MONITOR` | 1 | Legge il partitore batteria su GPIO 1 |
| `TS_ENABLE_WIFI` | 1 | Wi-Fi, NTP e hotspot |
| `TS_ENABLE_CONSOLE` | 1 | Console comandi USB CDC |
| `ARDUINO_USB_CDC_ON_BOOT` | 1 | `Serial` è la porta USB nativa |

## Controlli al primo avvio

1. Collega l'USB e lancia `pio device monitor`: il log di avvio elenca ogni
   periferica trovata e il suo indirizzo.
2. Sul dispositivo: **Diagnostica → Hardware**. Ogni riga deve dire OK.
3. **Diagnostica → Test → Scansione I²C**: due indirizzi (0x76 o 0x77, e 0x68 o 0x69).
4. **Diagnostica → Test → Test schermo**: barre di colore, poi una cornice
   bianca di 1 px con quattro angoli colorati.
   - Rosso e blu scambiati → `PANEL_RGB_ORDER_BGR`.
   - Bordo mancante o banda colorata → `PANEL_OFFSET_X` / `PANEL_OFFSET_Y`.
5. **Diagnostica → Test → Test pulsanti**: premili tutti e cinque.
6. **Calibrazione → Assi**: in piano, schermo in su, deve leggere circa
   **X=0, Y=0, Z=+1**. Se si muove la barra sbagliata, cambia
   **Calibrazione → Azioni → Orientamento modulo**.
7. GPS: all'aperto, cielo libero. Il primo fix a freddo può richiedere
   **da 30 secondi a 15 minuti**.

Avanti: [Guida utente](04-guida-utente.md).
