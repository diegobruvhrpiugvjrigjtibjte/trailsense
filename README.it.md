<div align="center">

# TrailSense

**Uno strumento tascabile da escursionismo su ESP32-S3: percorsi GPS, ritorno guidato, pressione e ambiente, con un firmware che dice quando non sa.**

[![Release](https://img.shields.io/github/v/release/diegobruvhrpiugvjrigjtibjte/trailsense)](https://github.com/diegobruvhrpiugvjrigjtibjte/trailsense/releases/latest)
[![License: MIT](https://img.shields.io/badge/license-MIT-green)](LICENSE)

[Sito](https://trailsense.vaultsemplice.com) · [Simulatore del display](https://trailsense.vaultsemplice.com/simulator/) · [Documentazione](docs/README.md) · [English](README.md) · **Italiano**

<img src="docs/images/trail-map.webp" alt="Simulatore del display di TrailSense, schermata percorso" width="760">

</div>

## Cos'è

TrailSense è il firmware (con un'app per telefono e un simulatore del display)
di un piccolo dispositivo portatile fatto con **ESP32-S3 N16R8**, **display IPS
0,96" 80×160**, **GPS NEO-6M**, **BME280** e **MPU6050**. Registra dove
cammini, ti riporta indietro sulla stessa linea, misura come cambia la
pressione con la quota e registra l'ambiente.

## Funzioni

- **Registrazione dei percorsi** con mappa dal vivo, waypoint, pausa,
  salvataggio adattivo dei punti e recupero automatico dopo un blackout
- **Ritorno** lungo un percorso registrato, in avanti o al contrario, con
  obiettivo anticipato e allarme fuori traccia
- **Esperimento pressione/quota** con calibrazione GPS o QNH, deviazione
  standard, grafico e regressione lineare
- **Ambiente** con registrazione, **tachimetro**, pagina **GPS** completa
- **Calibrazione** di assi e bias dell'IMU, **diagnostica** completa e self-test
- **Wi-Fi** con NTP e **hotspot del dispositivo** con tastiera e velocità sul telefono
- Telecomando **Bluetooth LE**: l'app Android [TrailSense Remote](remote-app) fa da sesto pulsante
- **Script**: un piccolo linguaggio isolato per letture personalizzate senza ricompilare
- **Esportazione CSV** dalla console USB
- 13 app su uno schermo largo 80 pixel, rendering a dirty flag e doppio buffer DMA

## Limiti dichiarati

**Non è una bussola** (niente magnetometro: direzione solo mentre cammini),
**non ha mappe** (segue la tua linea) e **non è uno strumento di sicurezza
certificato**. Leggi [cosa non fa](docs/it/01-panoramica.md#cosa-non-fa-dichiarato-esplicitamente).

## Per iniziare

**Firmware già compilato** (senza ambiente di sviluppo): scarica
`trailsense-firmware-1.0.0.zip` dall'[ultima release](https://github.com/diegobruvhrpiugvjrigjtibjte/trailsense/releases/latest)
e segui [Compilare e caricare, opzione A](docs/it/03-compilare-e-caricare.md#a-caricare-il-firmware-già-compilato).

**Dai sorgenti:**

```bash
pip install platformio
git clone https://github.com/diegobruvhrpiugvjrigjtibjte/trailsense.git
cd trailsense
pio run -e trailsense -t upload     # compila e carica
pio test -e native                  # 84 test su PC, senza scheda
```

Prima il cablaggio? Vedi [Hardware e collegamenti](docs/it/02-hardware-e-collegamenti.md).

## Hardware

| Componente | Collegamento |
|---|---|
| Display ST7735S 80×160 | SPI: CS 10, MOSI 11, SCLK 12, DC 13, RST 14, BLK 21 |
| BME280 + MPU6050 | I²C: SDA 8, SCL 9, INT MPU 2 |
| GPS NEO-6M | UART1: RX ESP 47 ← TX GPS, TX ESP 48 → RX GPS |
| 5 pulsanti | SU 38, GIÙ 39, SINISTRA 40, DESTRA 41, OK 42, verso GND |
| Partitore batteria (opzionale) | GPIO 1 |

## Documentazione

12 pagine in inglese e italiano: [indice](docs/README.md).

| | |
|---|---|
| [Panoramica](docs/it/01-panoramica.md) | [Guida utente](docs/it/04-guida-utente.md) |
| [Hardware e collegamenti](docs/it/02-hardware-e-collegamenti.md) | [Wi-Fi e web](docs/it/05-wifi-e-web.md) |
| [Compilare e caricare](docs/it/03-compilare-e-caricare.md) | [Bluetooth e app Android](docs/it/06-bluetooth-e-app-android.md) |
| [Scripting](docs/it/07-scripting.md) | [Console USB e dati](docs/it/08-console-usb-e-dati.md) |
| [Architettura](docs/it/09-architettura.md) | [Test e verifica](docs/it/10-test-e-verifica.md) |
| [Simulatore del display](docs/it/11-simulatore-display.md) | [Problemi, FAQ e sicurezza](docs/it/12-problemi-faq.md) |

## Stato

| Verifica | Esito |
|---|---|
| Compilazione firmware (`pio run`) | Superata. RAM 34,2 %, flash 41,0 % dello slot OTA da 4 MB |
| Test su PC (`pio test -e native`) | 84 / 84 superati |
| Hardware reale | Avvio e memoria verificati sulla scheda di sviluppo; è un prototipo |

## Download

- [Ultima release](https://github.com/diegobruvhrpiugvjrigjtibjte/trailsense/releases/latest): firmware compilato, APK di TrailSense Remote, archivio dei sorgenti
- [Codice sorgente ZIP](https://github.com/diegobruvhrpiugvjrigjtibjte/trailsense/archive/refs/heads/main.zip)

## Licenza

[MIT](LICENSE). Librerie: LovyanGFX (FreeBSD/MIT), TinyGPSPlus (LGPL-2.1).
Contributi benvenuti, vedi [CONTRIBUTING.md](CONTRIBUTING.md).
