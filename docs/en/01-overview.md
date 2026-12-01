# 1. Overview

[Documentation index](../README.md) · **English** · [Italiano](../it/01-panoramica.md)

TrailSense is the firmware for a pocket hiking instrument built around an
**ESP32-S3 N16R8**, a 0.96" 80×160 IPS display, a GPS receiver, a BME280
environmental sensor and an MPU6050 inertial sensor. It records GPS tracks,
guides you back along a track you already walked, measures how air pressure
changes with altitude, and logs temperature, humidity and pressure.

It is written in C++17 on the Arduino framework with native FreeRTOS tasks, and
it is designed around one rule: **when a value is not reliable, the device says
so instead of showing a plausible number.**

## What it does

| Feature | Description | Guide |
|---|---|---|
| **Record track** | Adaptive GPS logging with a live map, waypoints, pause/resume and recovery after a power loss | [User guide](04-user-guide.md#recording-a-track) |
| **Return** | Follows a recorded track forwards or backwards, with an arrow and distance to the next target | [User guide](04-user-guide.md#walking-back) |
| **Pressure experiment** | Averaged measurement sessions, altitude calibration, pressure/altitude chart and linear regression | [User guide](04-user-guide.md#the-pressurealtitude-experiment) |
| **Environment** | Temperature, humidity and pressure with history, min/max/mean and logging | [User guide](04-user-guide.md#environment) |
| **Position** | Every GPS field across two pages | [User guide](04-user-guide.md#position-and-speed) |
| **Speed** | Speedometer with session statistics, also mirrored to a phone browser | [Wi-Fi and web](05-wifi-and-web.md) |
| **Sensors** | Live diagnostic view of all hardware | [User guide](04-user-guide.md#diagnostics) |
| **Calibration** | IMU axis check, gyro/accelerometer bias calibration, barometric reference | [User guide](04-user-guide.md#calibration) |
| **Diagnostics** | Hardware inventory, memory, task stacks, self-tests | [User guide](04-user-guide.md#diagnostics) |
| **Wi-Fi** | Scan, connect, save credentials, NTP time sync | [Wi-Fi and web](05-wifi-and-web.md) |
| **Phone hotspot** | The device becomes an access point serving a text keyboard and a speed page | [Wi-Fi and web](05-wifi-and-web.md#the-on-device-hotspot) |
| **Bluetooth LE** | A phone app as a wireless sixth input: buttons, text, track list, script upload | [Bluetooth and Android app](06-bluetooth-and-android-app.md) |
| **Scripting** | A tiny sandboxed language to draw custom read-outs without recompiling | [Scripting](07-scripting.md) |
| **Settings** | 20 parameters edited in place, written to flash with a delay | [User guide](04-user-guide.md#settings) |
| **Export** | Tracks and experiments as CSV over the USB console | [USB console and data](08-usb-console-and-data.md) |

## What it does NOT do, stated explicitly

These are not hidden limitations; they are direct consequences of the hardware.

1. **It is not a compass.** The MPU6050 has an accelerometer and a gyroscope but
   **no magnetometer**. Standing still, the device cannot know which way you
   are facing. Roll and pitch are always reliable; yaw is relative and drifts.
   Absolute direction comes from the GPS course over ground and is usable
   **only while you walk** (above about 1.2 m/s). When direction is not
   reliable the firmware says so and does not draw the arrow.
2. **It has no maps.** There are no roads or trails. "Return" follows a line
   that **you** walked. If you leave the track it takes you back to the
   nearest point of that track; it never invents shortcuts.
3. **Battery level needs an extra circuit.** Without the optional resistor
   divider described in [Hardware and wiring](02-hardware-and-wiring.md#battery-divider-optional)
   the level is **not shown** (`BAT --`). No invented percentage.
4. **It is not a certified safety instrument.** See
   [Troubleshooting, FAQ and safety](12-troubleshooting-faq.md#safety-notice).
5. **Wi-Fi credentials in NVS are not encrypted.** Anyone with physical access
   and a flash reader can recover them. NVS encryption requires flash
   encryption provisioning, an irreversible step outside the scope of a
   prototype.

## Project at a glance

```
Firmware version : 1.0.0
Target           : ESP32-S3 N16R8 (ESP32-S3-DevKitC-1 compatible)
Framework        : Arduino ESP32 (platform espressif32 @ 6.9.0) + native FreeRTOS
Display          : IPS 0.96" 80x160, ST7735S, SPI at 40 MHz with DMA
Sensors          : u-blox NEO-6M GPS, Bosch BME280 (or BMP280), InvenSense MPU6050
Sources          : 131 C++ files in src/
Host tests       : 84 cases in 5 suites, all passing
Companion app    : TrailSense Remote (Android, Kotlin + Jetpack Compose, BLE)
Simulator        : browser simulator of the 80x160 panel (Next.js)
```

## Repository layout

```
TrailSense.ino        Arduino IDE entry point (the real entry is src/main.cpp)
platformio.ini        Build environments: trailsense (board) and native (host tests)
partitions.csv        16 MB layout: two 4 MB OTA slots, coredump, LittleFS
src/                  Firmware sources (see Architecture)
test/                 Host unit tests (Unity), no hardware needed
data/                 LittleFS image content (intentionally almost empty)
scripts/              Example scripts for the Script screen
simulator/            Browser simulator of the display
remote-app/           Android companion app (BLE remote)
docs/                 This documentation, in English and Italian
```

## Where to go next

- Building one? Start with [Hardware and wiring](02-hardware-and-wiring.md).
- Already wired? Go to [Build and flash](03-build-and-flash.md).
- Just curious? Open the [display simulator](https://trailsense.vaultsemplice.com/simulator/).
