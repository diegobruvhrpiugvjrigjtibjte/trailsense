# 8. USB console and data

[Documentation index](../README.md) · **English** · [Italiano](../it/08-console-usb-e-dati.md)

## Opening the console

1. Connect the device with a USB data cable.
2. Open any serial terminal: `pio device monitor`, PuTTY, `screen`, the Arduino
   serial monitor. The baud rate does not matter: it is native USB CDC.
3. Type `help`.

## Commands

| Command | Effect |
|---|---|
| `help` | List of commands |
| `list tracks` | Tracks with id, name, points, distance |
| `track info <id>` | Every detail of a track |
| `verify track <id>` | CRC integrity check |
| `export track <id>` | **Export as CSV** |
| `delete track <id>` | Delete a track |
| `list experiments` | List of pressure experiments |
| `export experiment <id>` | Export an experiment as CSV |
| `system info` | Hardware, memory, firmware |
| `diag` | Full diagnostics |
| `status` | Current state in a few lines |
| `log` | Last log lines |
| `reboot` | Restart |

**Saving a CSV:** start your terminal's capture-to-file, then run
`export track <id>`. The output pastes straight into a spreadsheet. Export is
refused while a recording is running: reading a big file for a few seconds
would stall the point writer.

## Files on the device

| Path | Content |
|---|---|
| `/tracks/<id>.tsk` | Recorded tracks, binary |
| `/exp/` | Pressure experiments |
| `/envlog/` | Environment logging sessions |
| `/script.txt` | User script |
| NVS | Settings, Wi-Fi credentials, IMU biases |

## Track file format

```
/tracks/<id>.tsk
┌──────────────────────────────────┐
│ TrackHeader            96 bytes  │
├──────────────────────────────────┤
│ TrackPointRecord   ×N  44 bytes  │
└──────────────────────────────────┘
```

One hour of walking at about 1 Hz is roughly 3 600 points = 158 KB; the same in
JSON would exceed 1 MB. That is why the format is binary.

The structs are laid out by hand so natural alignment adds **zero** padding,
verified by `static_assert` on every toolchain. The layout is byte-identical on
the ESP32 and on a PC without `__attribute__((packed))`. Both are
little-endian, so a `.tsk` copied to a PC is directly readable.

### Fields and scales

All values are fixed-point integers, with scales finer than the sensor noise:

| Field | Type | Scale | Resolution |
|---|---|---|---|
| latitude, longitude | int32 | ×1e7 | ~1.1 cm |
| pressure | uint32 | ×100 | 0.01 Pa |
| cumulative distance | uint32 | ×10 | 1 dm |
| GPS / barometric altitude | int16 | ×1 | 1 m |
| speed | uint16 | ×100 | 1 cm/s |
| course, heading | uint16 | ×10 | 0.1° |
| temperature | int16 | ×100 | 0.01 °C |
| humidity | uint16 | ×100 | 0.01 % |
| roll, pitch | int16 | ×100 | 0.01° |
| HDOP | uint8 | ×10 | 0.1 (saturates at 25.5) |

Conversions **saturate instead of wrapping**: a spurious 40 000 m altitude
becomes 32 767, not −25 536.

### Integrity and recovery

- `headerCrc32` covers the header up to itself; `payloadCrc32` covers every record.
- A recording in progress has state **Incomplete** and payload CRC 0.
- The payload CRC is accumulated while writing, so closing a file never re-reads it.
- At boot, `recoverIncompleteTracks()` truncates every Incomplete file to whole
  records, recomputes statistics and CRCs and marks it **Recovered**. A file
  interrupted before its first point is removed; everything else is kept.

## Flash wear

| Mechanism | Where |
|---|---|
| 3 s delayed write | `SettingsStorage`: holding a slider produces **one** write |
| Byte compare before writing | `SettingsStorage::save()` |
| Atomic write via temp file + rename | `SettingsStorage`: a power loss keeps the old settings |
| 10-point / 15 s buffer | `TrackRecorder` |
| Refuses to start below 128 KB free | `TrackStorage::createTrack()` |
| 64 KB reserve never allocated | `StorageManager`: LittleFS needs free blocks to garbage-collect |

Next: [Architecture](09-architecture.md).
