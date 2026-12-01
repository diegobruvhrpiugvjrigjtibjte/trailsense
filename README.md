<div align="center">

# TrailSense

**A pocket hiking instrument on ESP32-S3: GPS tracks, guided return, pressure and environment, with a firmware that says when it does not know.**

[![Release](https://img.shields.io/github/v/release/diegobruvhrpiugvjrigjtibjte/trailsense)](https://github.com/diegobruvhrpiugvjrigjtibjte/trailsense/releases/latest)
[![License: MIT](https://img.shields.io/badge/license-MIT-green)](LICENSE)
[![Platform](https://img.shields.io/badge/ESP32--S3-PlatformIO-orange)](docs/en/03-build-and-flash.md)

[Website](https://trailsense.vaultsemplice.com) · [Display simulator](https://trailsense.vaultsemplice.com/simulator/) · [Documentation](docs/README.md) · **English** · [Italiano](README.it.md)

<img src="docs/images/trail-map.webp" alt="TrailSense display simulator, track screen" width="760">

</div>

## What it is

TrailSense is the firmware (plus a phone app and a display simulator) for a
small handheld device built from an **ESP32-S3 N16R8**, a **0.96" 80×160 IPS
display**, a **NEO-6M GPS**, a **BME280** and an **MPU6050**. It records where
you walk, brings you back along the same line, measures how pressure changes
with altitude and logs the environment.

## Features

- **Track recording** with a live north-up map, waypoints, pause, adaptive point
  logging and automatic recovery after a power loss
- **Return navigation** along a recorded track, forwards or reversed, with a
  look-ahead target and off-track alarm
- **Pressure/altitude experiment** with GPS or QNH calibration, standard
  deviation, chart and linear regression
- **Environment** monitor with logging, **speedometer**, full **GPS** page
- **Calibration** of IMU axes and biases, full **diagnostics** and self-tests
- **Wi-Fi** with NTP, and an **on-device hotspot** serving a phone keyboard and a speed page
- **Bluetooth LE** remote: the [TrailSense Remote](remote-app) Android app works as a sixth button
- **Scripting**: a tiny sandboxed language to draw custom read-outs without recompiling
- **CSV export** over the USB console
- 13 apps on an 80-pixel-wide screen, dirty-flag rendering and DMA double buffering

## Honest limits

It is **not a compass** (no magnetometer: direction only while walking), it has
**no maps** (it follows your own line), and it is **not a certified safety
device**. Read [what it does not do](docs/en/01-overview.md#what-it-does-not-do-stated-explicitly).

## Quick start

**Flash the prebuilt firmware** (no toolchain): download
`trailsense-firmware-1.0.0.zip` from the
[latest release](https://github.com/diegobruvhrpiugvjrigjtibjte/trailsense/releases/latest)
and follow [Build and flash, option A](docs/en/03-build-and-flash.md#a-flash-the-prebuilt-firmware).

**Build from source:**

```bash
pip install platformio
git clone https://github.com/diegobruvhrpiugvjrigjtibjte/trailsense.git
cd trailsense
pio run -e trailsense -t upload     # build and flash
pio test -e native                  # 84 host tests, no board needed
```

Wiring first? See [Hardware and wiring](docs/en/02-hardware-and-wiring.md).

## Hardware

| Part | Connection |
|---|---|
| ST7735S 80×160 display | SPI: CS 10, MOSI 11, SCLK 12, DC 13, RST 14, BLK 21 |
| BME280 + MPU6050 | I²C: SDA 8, SCL 9, MPU INT 2 |
| NEO-6M GPS | UART1: ESP RX 47 ← GPS TX, ESP TX 48 → GPS RX |
| 5 buttons | UP 38, DOWN 39, LEFT 40, RIGHT 41, OK 42, to GND |
| Battery divider (optional) | GPIO 1 |

## Documentation

12 pages in English and Italian: [documentation index](docs/README.md).

| | |
|---|---|
| [Overview](docs/en/01-overview.md) | [User guide](docs/en/04-user-guide.md) |
| [Hardware and wiring](docs/en/02-hardware-and-wiring.md) | [Wi-Fi and web](docs/en/05-wifi-and-web.md) |
| [Build and flash](docs/en/03-build-and-flash.md) | [Bluetooth and Android app](docs/en/06-bluetooth-and-android-app.md) |
| [Scripting](docs/en/07-scripting.md) | [USB console and data](docs/en/08-usb-console-and-data.md) |
| [Architecture](docs/en/09-architecture.md) | [Testing and verification](docs/en/10-testing-and-verification.md) |
| [Display simulator](docs/en/11-display-simulator.md) | [Troubleshooting, FAQ and safety](docs/en/12-troubleshooting-faq.md) |

## Status

| Check | Result |
|---|---|
| Firmware build (`pio run`) | Passes. RAM 34.2 %, flash 41.0 % of the 4 MB OTA slot |
| Host tests (`pio test -e native`) | 84 / 84 passing |
| Real hardware | Boot and storage verified on the development board; this is a prototype |

## Repository layout

```
src/          firmware (131 files)        test/        host unit tests
docs/         documentation EN + IT       scripts/     example scripts
simulator/    browser display simulator   remote-app/  Android BLE remote
data/         LittleFS image content      platformio.ini, partitions.csv
```

## Downloads

- [Latest release](https://github.com/diegobruvhrpiugvjrigjtibjte/trailsense/releases/latest): prebuilt firmware, TrailSense Remote APK, source archive
- [Source code ZIP](https://github.com/diegobruvhrpiugvjrigjtibjte/trailsense/archive/refs/heads/main.zip)

## License

[MIT](LICENSE). Libraries: LovyanGFX (FreeBSD/MIT), TinyGPSPlus (LGPL-2.1).
Contributions welcome, see [CONTRIBUTING.md](CONTRIBUTING.md).
