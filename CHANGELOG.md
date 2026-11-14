# Changelog

Format: [Keep a Changelog](https://keepachangelog.com/en/1.1.0/), [Semantic Versioning](https://semver.org/).
Italian version: [CHANGELOG.it.md](CHANGELOG.it.md).

## [1.0.0] - 2026-11-15

First public release.

### Firmware
- ESP32-S3 N16R8 target, DIO flash without PSRAM for reliable boot and LittleFS,
  internal-RAM fallback for every PSRAM allocation
- 16 MB partition table: two 4 MB OTA slots, 64 KB coredump, about 7.9 MB LittleFS
- Ten FreeRTOS tasks with explicit pinning and `vTaskDelayUntil`
- From-scratch BME280/BMP280 and MPU6050 drivers with plausibility gates and
  non-blocking calibration; Mahony 6DoF fusion with GPS-disciplined heading
- GPS fix validation, adaptive track recording, crash recovery of interrupted tracks
- Return navigation with windowed nearest-segment search, 25 m look-ahead and
  off-track hysteresis
- Pressure/altitude experiments with regression, environment logging, speedometer
- Wi-Fi station with NTP; on-device hotspot with keyboard and speed web pages
- Bluetooth LE GATT service (CONTROL, TEXT, TRACKS, SCRIPT)
- Sandboxed script language with step budget and nesting limits
- USB CDC console with CSV export
- 13-app home grid, dirty-flag rendering, DMA double buffering

### Tooling
- 84 host unit tests in 5 suites
- TinyGPSPlus pinned to 1.0.3 (1.1.0 renamed its header)
- Browser display simulator, TrailSense Remote Android app
- Documentation in English and Italian
