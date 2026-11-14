# 2. Hardware and wiring

[Documentation index](../README.md) · **English** · [Italiano](../it/02-hardware-e-collegamenti.md)

Every pin is defined in one file: [`src/board/BoardConfig.h`](../../src/board/BoardConfig.h).
If you rewire the device, change **only** that file: no GPIO number appears
anywhere else in the firmware.

## Bill of materials

| Qty | Part | Notes |
|---|---|---|
| 1 | ESP32-S3-DevKitC-1 with **N16R8** module | 16 MB flash, 8 MB octal PSRAM. See the PSRAM note in [Build and flash](03-build-and-flash.md#flash-mode-and-psram) |
| 1 | 0.96" IPS display, 80×160, **ST7735S**, SPI | The common 8-pin module (GND, VCC, SCL, SDA, RES, DC, CS, BLK) |
| 1 | GY-NEO6MV2 GPS module (u-blox NEO-6M) | With its ceramic patch antenna |
| 1 | GY-BME280 breakout | A BMP280 also works, without humidity |
| 1 | GY-521 breakout (MPU6050) | Accelerometer + gyroscope, no magnetometer |
| 5 | Momentary push buttons | Wired to GND, no resistors |
| 2 | 100 kΩ 1 % resistors | Optional, battery divider |
| 1 | 100 nF capacitor | Optional, battery divider |
| | USB-C cable, wires, perfboard or enclosure | |

## GPIOs you must NOT use on this module

This is what breaks most first attempts.

| GPIO | Why it is off-limits |
|---|---|
| 26–32 | SPI flash (SPICS1, SPIHD, SPIWP, SPICS0, SPICLK, SPIQ, SPID) |
| **33–37** | **Octal PSRAM.** Free on N16R2/N8R2, **taken on the R8**. The most common mistake |
| 22–25 | Do not exist on the ESP32-S3 package |
| 0 | Boot strapping (BOOT button) |
| 3 | Strapping (JTAG source select), avoid resistor dividers |
| 45 | Strapping (VDD_SPI) |
| 46 | Strapping (ROM message printing), input only in practice |
| 19, 20 | Native USB D-/D+, reserved for the CDC console |
| 43, 44 | UART0 TX/RX, left free as a rescue console |
| 39–42 | JTAG. Usable (this design uses them for buttons) but you lose hardware debugging |

## Wiring tables

### I²C bus, shared by BME280 and MPU6050

| Signal | ESP32-S3 GPIO | Notes |
|---|---|---|
| SDA | **8** | 400 kHz |
| SCL | **9** | |
| VCC | 3V3 | **Not 5 V.** AZDelivery/GY modules accept 3.3 V |
| GND | GND | |

Both breakouts already carry 4.7 kΩ pull-ups. In parallel that gives about
2.35 kΩ, still perfectly legal at 3.3 V and 400 kHz. **Do not add more pull-ups.**

### BME280 (GY-BME280)

| Module pin | Goes to |
|---|---|
| VIN / VCC | 3V3 |
| GND | GND |
| SCL | GPIO **9** |
| SDA | GPIO **8** |

The firmware probes both **0x76** and **0x77** and reads the chip ID. If it
finds 0x58/0x56/0x57 it knows it is a **BMP280** (no humidity sensor) and says
so: humidity is shown as "n/a", never as 0 %.

### MPU6050 (GY-521)

| Module pin | Goes to |
|---|---|
| VCC | 3V3 |
| GND | GND |
| SCL | GPIO **9** |
| SDA | GPIO **8** |
| **INT** | GPIO **2** |
| AD0 | Not connected (address 0x68) or 3V3 (address 0x69) |
| XCL, XDA | Not connected |

INT is optional but recommended. The firmware configures it as open-drain,
active low; if you leave it unconnected set `MPU_INT_CONNECTED = false` in
`BoardConfig.h` and the IMU task falls back to fixed-rate polling.

### Display, IPS 0.96" 80×160 (ST7735S)

> **The "SCL" and "SDA" labels on this module are NOT an I²C bus.**
> They are the SPI clock and data lines.

| Module pin | Goes to | Real meaning |
|---|---|---|
| GND | GND | |
| VCC | 3V3 | |
| **SCL** | GPIO **12** | SPI **SCLK** |
| **SDA** | GPIO **11** | SPI **MOSI** |
| RES | GPIO **14** | Hardware reset |
| DC | GPIO **13** | Data/Command |
| CS | GPIO **10** | Chip select |
| BLK | GPIO **21** | Backlight, LEDC PWM |

GPIO 10–13 are the **IO_MUX pins of SPI2 (FSPI)**, so LovyanGFX can drive the
bus at 40 MHz with DMA. Routing the same signals through the GPIO matrix would
limit the usable clock considerably. The panel is write-only: MISO is not
connected.

### GPS, GY-NEO6MV2 (u-blox NEO-6M)

Cross-connected: the ESP32 RX listens to the GPS TX.

| Module pin | Goes to |
|---|---|
| VCC | 3V3 or 5 V (the module has its own regulator, check your board) |
| GND | GND |
| **TX** | GPIO **47** (ESP32 RX) |
| **RX** | GPIO **48** (ESP32 TX) |

9600 baud on UART1. Point the ceramic antenna at the sky and keep it away from
the display and from switching regulators: they are the two noise sources that
degrade the fix the most. On some DevKitC-1 clones GPIO 48 also drives the
on-board RGB LED; if yours has one it will blink with the GPS traffic. That is
cosmetic and does not affect the data.

### Buttons, five, to ground

One leg to the GPIO, the other to **GND**. No external resistors or capacitors:
internal pull-ups are enabled and debouncing is done in software.

| Button | GPIO | Function |
|---|---|---|
| UP | **38** | Move up / increase (auto-repeat) |
| DOWN | **39** | Move down / decrease (auto-repeat) |
| LEFT | **40** | Back / cancel; **long press = Home** |
| RIGHT | **41** | Next page / actions |
| OK | **42** | Confirm / select; **long press = contextual action** |

GPIO 39–42 are also the JTAG pins, so using them for buttons gives up hardware
debugging. Nothing in this project needs a JTAG debugger. GPIO 38 has no ADC,
which is fine for a digital button.

With these assignments **no usable GPIO is left free** on this board. To add
something later you must move one of the functions above.

### Battery divider (optional)

The firmware is built with `TS_ENABLE_BATTERY_MONITOR=1` and can read a
resistor divider on GPIO 1. **Without the divider nothing bad happens**:
readings fall outside the plausibility limits (`BATTERY_MIN_VALID_V` /
`BATTERY_MAX_VALID_V` in `Config.h`) and the status stays `BAT --`.

```
BAT+ ──[ 100 kΩ 1% ]──┬── GPIO 1  (ADC1_CH0)
                      │
                     ═╪═ 100 nF
                      │
GND ──[ 100 kΩ 1% ]───┴── GND
```

GPIO 1 is on **ADC1**, which keeps working while Wi-Fi is on (ADC2 does not).
If you use 5 % resistors instead of 1 %, measure them and set
`BATTERY_DIVIDER_RATIO` in `BoardConfig.h` to the real ratio. To disable the
feature, build with `-DTS_ENABLE_BATTERY_MONITOR=0` or switch the reading off
in **Settings → Sensors → Battery**.

## Pin map at a glance

| GPIO | Function | | GPIO | Function |
|---|---|---|---|---|
| 1 | Battery ADC (optional) | | 21 | Display backlight |
| 2 | MPU6050 INT | | 38 | Button UP |
| 8 | I²C SDA | | 39 | Button DOWN |
| 9 | I²C SCL | | 40 | Button LEFT |
| 10 | Display CS | | 41 | Button RIGHT |
| 11 | Display MOSI ("SDA") | | 42 | Button OK |
| 12 | Display SCLK ("SCL") | | 47 | GPS TX → ESP RX |
| 13 | Display DC | | 48 | GPS RX ← ESP TX |
| 14 | Display RST | | 19/20 | USB console |

Next: [Build and flash](03-build-and-flash.md).
