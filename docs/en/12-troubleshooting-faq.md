# 12. Troubleshooting, FAQ and safety

[Documentation index](../README.md) · **English** · [Italiano](../it/12-problemi-faq.md)

## Troubleshooting

| Symptom | Likely cause and fix |
|---|---|
| Black screen at boot | Display wiring. Module "SCL" → GPIO 12 and "SDA" → GPIO 11: they are SPI, not I²C |
| Image shifted, coloured band on an edge | `PANEL_OFFSET_X` / `PANEL_OFFSET_Y` in `BoardConfig.h` |
| Red and blue swapped | `PANEL_RGB_ORDER_BGR` in `BoardConfig.h` |
| Sensors not found | 3.3 V supply, SDA/SCL not swapped, common GND |
| GPS always searching | Antenna to the sky, outdoors; GPS TX must go to GPIO 47 |
| Humidity always "n/a" | You have a BMP280, not a BME280: it has no humidity sensor |
| No arrow during Return | Normal when standing still. Walk a few metres |
| Map does not rotate | Normal: north-up is the default and most reliable mode |
| A button does not respond | Diagnostics → Test → Button test |
| Track with `!` in the list | Recovered after a sudden power loss; data up to that moment is there |
| `fatal error: TinyGPS++.h: No such file` | TinyGPSPlus 1.1.0 renamed its header. Keep it pinned to `@1.0.3` in `platformio.ini` |
| Boot loop or "Corrupted dir pair" on LittleFS | Use the DIO flash / no-PSRAM settings shipped in `platformio.ini` |
| Board not detected for flashing | Use a data cable; hold BOOT, press RESET, release BOOT |
| Phone cannot reach `192.168.4.1` | Turn mobile data off while joined to `TrailSense`, or allow "stay connected without internet" |
| App does not find the device | Grant "Nearby devices"/location permission and turn Bluetooth on |

## FAQ

**Can I use it as a compass?**
No. There is no magnetometer. Direction comes from GPS movement only.

**Does it have maps?**
No. It records and follows your own tracks.

**How long does the battery last?**
It depends on your power source, display brightness and Wi-Fi use. The
firmware does not estimate it. Turning Wi-Fi off during recordings (default)
saves about 80 mA.

**Can I use a different ESP32?**
The code targets the ESP32-S3. Other S3 boards work if you adapt
`BoardConfig.h` and respect the [forbidden GPIOs](02-hardware-and-wiring.md#gpios-you-must-not-use-on-this-module).

**Can I use a different display?**
Yes with work: `src/display/LGFX_Config.h` configures LovyanGFX, but the whole
UI is laid out for 80×160.

**How do I get my tracks to the computer?**
USB console: `export track <id>` produces CSV. See [USB console and data](08-usb-console-and-data.md).

**Can I add my own screen without recompiling?**
For small read-outs, yes: [Scripting](07-scripting.md). For anything else,
write a C++ screen.

**Is it safe to keep my Wi-Fi password on it?**
It is stored unencrypted in flash. Use a network you do not mind exposing to
someone with physical access to the device.

## Safety notice

> **This device is an experimental prototype and does not replace a map, a
> compass, a certified GPS or normal safety precautions.**

In the mountains always carry a map and a compass, tell someone where you are
going and do not rely on a single electronic instrument. The device can run out
of power, lose the fix under rocks or in dense forest, or fail. In particular:

- **Standing still it does not know which way you face.**
- **It does not know trails.** It only knows where you already walked.

The software is provided under the MIT licence, without warranty of any kind.

[Back to the documentation index](../README.md)
