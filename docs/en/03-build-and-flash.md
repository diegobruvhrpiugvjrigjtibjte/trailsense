# 3. Build and flash

[Documentation index](../README.md) · **English** · [Italiano](../it/03-compilare-e-caricare.md)

There are two ways to get the firmware onto the board:

- **A. Flash the prebuilt firmware** from the [latest release](https://github.com/diegobruvhrpiugvjrigjtibjte/trailsense/releases/latest). No toolchain needed.
- **B. Build from source** with PlatformIO. Needed if you change pins or code.

## A. Flash the prebuilt firmware

The release contains `trailsense-firmware-1.0.0.zip` with four files and their
flash offsets:

| File | Offset |
|---|---|
| `bootloader.bin` | `0x0` |
| `partitions.bin` | `0x8000` |
| `boot_app0.bin` | `0xe000` |
| `firmware.bin` | `0x10000` |

### With the browser (Chrome or Edge)

1. Open the [ESP Web Flasher by Espressif](https://espressif.github.io/esptool-js/).
2. Connect the board with a USB data cable. If it is not detected, hold
   **BOOT**, press and release **RESET**, then release **BOOT**.
3. Click **Connect**, choose the serial port.
4. Add the four files with the offsets in the table above and click **Program**.

### With esptool (Python)

```bash
pip install esptool
esptool.py --chip esp32s3 --baud 921600 write_flash --flash_mode dio --flash_size 16MB \
  0x0 bootloader.bin 0x8000 partitions.bin 0xe000 boot_app0.bin 0x10000 firmware.bin
```

On Windows the port is detected automatically; add `--port COM5` (or the right
number) if you have more than one serial device.

## B. Build from source

### Requirements

- [PlatformIO Core](https://platformio.org/install/cli) (`pip install platformio`)
  or the PlatformIO extension for VS Code.
- Git, or the source ZIP from the release page.
- For host tests only: a C++17 compiler on your computer (gcc, clang or MSVC).

The first build downloads the ESP32 toolchain and two libraries
(LovyanGFX and TinyGPSPlus), a few hundred megabytes in total.

### Commands

```bash
git clone https://github.com/diegobruvhrpiugvjrigjtibjte/trailsense.git
cd trailsense

pio run -e trailsense                 # build the firmware
pio run -e trailsense -t upload       # build and flash over USB
pio run -e trailsense -t uploadfs     # write the LittleFS image (optional)
pio device monitor                    # open the USB console
pio test -e native                    # host unit tests, no board needed
pio check -e trailsense --skip-packages   # static analysis (cppcheck)
```

> `uploadfs` **erases the whole LittleFS partition**, including saved tracks.
> Export them first with the [USB console](08-usb-console-and-data.md).
> It is optional: the firmware creates `/tracks`, `/exp` and `/envlog` on first boot.

### Arduino IDE

`TrailSense.ino` exists only so the folder opens in the Arduino IDE; the real
entry point is `src/main.cpp`. PlatformIO is strongly recommended because it
pins the platform version, the libraries and the partition table.

### Library versions

| Library | Version | Why |
|---|---|---|
| `lovyan03/LovyanGFX` | ^1.1.16 | Display driver: mature ESP32-S3 support, SPI DMA, sprites, correct handling of the 80×160 panel offsets |
| `mikalhart/TinyGPSPlus` | **1.0.3** (pinned) | Proven NMEA parser with custom GGA/GSA fields. Version 1.1.0 renamed its header and breaks the build |

The **BME280 and MPU6050 drivers are written from scratch** against the Bosch
and InvenSense datasheets: they probe both addresses, tell BME280 from BMP280,
apply plausibility gates, count errors for diagnostics and run a non-blocking
calibration state machine.

## Flash mode and PSRAM

`platformio.ini` uses **DIO flash and no PSRAM**
(`board_build.arduino.memory_type = dio_qspi`), not the QIO + OPI the N16R8 is
rated for. On the development board quad-mode flash access was unreliable
(LittleFS mount failures right after a full erase), and DIO flash combined with
the 8 MB octal PSRAM crashed at boot inside the SDK. DIO without PSRAM boots
reliably and mounts storage.

Every PSRAM allocation has an internal-RAM fallback (`src/utils/MemoryUtils.cpp`),
so the firmware runs on the 320 KB internal SRAM. The visible consequence is
that the return-navigation buffer holds **512 points** instead of 4 096; the
device declares the reduced mode. If your board handles QIO + OPI correctly you
can try `memory_type = qio_opi` and `flash_mode = qio`.

## Partition table

`partitions.csv`, 16 MB:

| Name | Type | Size | Use |
|---|---|---|---|
| nvs | data | 20 KB | Settings, Wi-Fi credentials, IMU biases |
| otadata | data | 8 KB | OTA slot selection |
| app0 / app1 | app | 4 MB each | Two firmware slots |
| littlefs | data | about 7.9 MB | Tracks, experiments, environment logs, script |
| coredump | data | 64 KB | Crash dumps |

## Build flags

Set in `platformio.ini`, documented in `src/Config.h`:

| Flag | Default | Effect |
|---|---|---|
| `TS_LOG_LEVEL` | 3 | 0 = off … 4 = debug |
| `TS_ENABLE_BATTERY_MONITOR` | 1 | Read the optional battery divider on GPIO 1 |
| `TS_ENABLE_WIFI` | 1 | Wi-Fi station, NTP and hotspot |
| `TS_ENABLE_CONSOLE` | 1 | USB CDC command console |
| `ARDUINO_USB_CDC_ON_BOOT` | 1 | `Serial` is the native USB port |

## First boot checklist

1. Connect USB and run `pio device monitor`. The boot log lists every device
   found and its address.
2. On the device: **Diagnostics → Hardware**. Every line must say OK.
3. **Diagnostics → Test → I²C scan**: two addresses must appear
   (0x76 or 0x77, and 0x68 or 0x69).
4. **Diagnostics → Test → Screen test**: full colour bars, then a 1 px white
   frame with four coloured corners.
   - Red and blue swapped → change `PANEL_RGB_ORDER_BGR`.
   - A missing edge or a coloured band → adjust `PANEL_OFFSET_X` / `PANEL_OFFSET_Y`.
5. **Diagnostics → Test → Button test**: press all five, each must turn "OK".
6. **Calibration → Axes**: lay the device flat, screen up. The accelerometer
   should read about **X=0, Y=0, Z=+1**. If tilting moves the wrong bar, change
   **Calibration → Actions → Module orientation** until it is right.
7. GPS: go outside with a clear sky. The first cold fix can take
   **30 seconds to 15 minutes**; the status bar shows satellites as they lock.

Next: [User guide](04-user-guide.md).
