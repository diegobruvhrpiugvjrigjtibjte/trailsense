# 10. Testing and verification

[Documentation index](../README.md) · **English** · [Italiano](../it/10-test-e-verifica.md)

## Current status

| Check | Command | Result |
|---|---|---|
| Firmware build | `pio run -e trailsense` | **Passes**: RAM 34.2 %, flash 41.0 % of the OTA slot |
| Host unit tests | `pio test -e native` | **Passes**: 84 of 84 cases in 5 suites |
| Static analysis | `pio check -e trailsense --skip-packages` | cppcheck, 0 high and 0 medium findings at release 1.0.0 |
| Real hardware | manual | Boot and LittleFS verified on the development board (repeated clean reboots, see the notes in `platformio.ini`); run the bench checks below on your own unit |

## Host tests

Only hardware-independent modules are compiled for the `native` environment
(pure C++17, no `Arduino.h`, no FreeRTOS). That is what makes the maths testable
on a PC.

| Suite | What it covers |
|---|---|
| `test_barometric_math` | Pressure ↔ altitude, sea-level reduction, regression |
| `test_crc` | CRC-32 against known vectors, incremental update |
| `test_navigation_math` | Distances, bearings, angle wrap, projections, look-ahead, simplification |
| `test_script` | Lexer, parser and interpreter: precedence, variables, strings, `if`/`while`, host calls, every error class, step budget, nesting depth |
| `test_track_format` | Struct offsets, round trips, negative coordinates, angle encoding, saturation, non-finite values, header CRC, truncated-file recovery |

Run them:

```bash
pio test -e native
```

You need a C++17 compiler on the host. On Windows, MinGW-w64 (for example
WinLibs) on the PATH works.

## Bench checks on real hardware

Before trusting the device outdoors, verify on the bench:

1. Every line in **Diagnostics → Hardware** is OK.
2. I²C scan shows the BME280 and the MPU6050.
3. Screen test: colours and offsets correct.
4. Button test: all five.
5. IMU axes and orientation (Calibration → Axes).
6. GPS fix outdoors, satellites rising in the status bar.
7. Record a short track, switch the power off mid-way, switch on again: the
   track must appear with `!` (recovered).
8. Export a track over USB and open the CSV.
9. Start the hotspot and open `192.168.4.1` from a phone.
10. Connect TrailSense Remote and press each button.

Next: [Display simulator](11-display-simulator.md).
