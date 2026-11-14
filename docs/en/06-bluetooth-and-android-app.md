# 6. Bluetooth LE and the Android app

[Documentation index](../README.md) · **English** · [Italiano](../it/06-bluetooth-e-app-android.md)

TrailSense exposes a Bluetooth LE GATT service that turns a phone into a
wireless sixth input device. Unlike the Wi-Fi hotspot it is **always on**: it
exists so that a build with no physical buttons is still usable.

The device advertises as **`TrailSense`** (`BLE_DEVICE_NAME` in `src/Config.h`).

## GATT service

| Item | UUID | Properties |
|---|---|---|
| Service | `c6f2b900-3b7e-4a1a-9c1e-8f6a2b6a0001` | |
| CONTROL | `c6f2b900-3b7e-4a1a-9c1e-8f6a2b6a0002` | write |
| TEXT | `c6f2b900-3b7e-4a1a-9c1e-8f6a2b6a0003` | write, notify |
| TRACKS | `c6f2b900-3b7e-4a1a-9c1e-8f6a2b6a0004` | read, write |
| SCRIPT | `c6f2b900-3b7e-4a1a-9c1e-8f6a2b6a0005` | write |

### CONTROL: buttons

Write **one byte per button press**. Upper case = short press, lower case =
long press.

| Byte | Meaning | Byte | Meaning |
|---|---|---|---|
| `U` / `u` | Up | `R` / `r` | Right |
| `D` / `d` | Down | `O` / `o` | OK |
| `L` / `l` | Left (long = Home) | `A` | Accept keyboard |
| | | `C` | Cancel keyboard |

Each byte becomes an `input::InputEvent` pushed into the same queue the
physical buttons feed, so every screen handles it without knowing it came over
the air.

### TEXT: keyboard mirror

The raw UTF-8 content of the on-screen keyboard, kept in sync both ways: the
phone writes as the user types, the device notifies when the buffer changes
from a physical edit or when a new keyboard opens.

### TRACKS: list and delete

- **Read** returns the cached list as tab-separated lines:
  `id <TAB> name <TAB> duration_s <TAB> distance_m`.
- **Write** `D` followed by a decimal id (for example `D12`) queues a delete.

Both go through `storage::TrackStorage`, the same calls the Tracks screen
makes, but never directly from the BLE callback: those run on Bluedroid's own
task, whose stack is too small for a directory walk.

### SCRIPT: upload

Chunked protocol, one command byte in front of every write:

| Command | Payload | Effect |
|---|---|---|
| `C` | a piece of the script | Append to the upload buffer |
| `E` | the last piece (may be empty) | Append, then **commit**: the buffer becomes the saved script |
| `R` | none | Discard the upload buffer |

A short script fits in one write: `E` + the whole text. Total limit 16 KB
(`SCRIPT_MAX_BYTES`), enforced while accumulating. Details in
[Scripting](07-scripting.md#uploading-a-script).

## TrailSense Remote (Android app)

Source in [`remote-app/`](../../remote-app). Kotlin, Jetpack Compose, dark
theme, Android 6.0+ (minSdk 23, targetSdk 35).

What it does:

- Scans for `TrailSense`, connects and keeps the link in a foreground service
  (`BleRemoteService`), so the connection survives the screen turning off.
- A remote with the five buttons; long presses send the lower-case codes.
- A text field mirrored to the device keyboard, with **Confirm** and **Cancel**.
- **Tracks**: list with duration and distance, refresh, delete with confirmation.
- **Script**: editor with two examples (demo and GPS), sent with the chunked
  protocol.

### Build the app

Requirements: Android Studio (or JDK 17 + Android SDK 35).

```bash
cd remote-app
# Windows: gradlew.bat assembleDebug
./gradlew assembleDebug
# APK: app/build/outputs/apk/debug/app-debug.apk
```

Create `remote-app/local.properties` with `sdk.dir=` pointing to your Android
SDK if Android Studio did not do it for you. Install the APK, grant the
Bluetooth permissions (on Android 12+ "Nearby devices"), power the TrailSense
and tap **Connect**.

### Without the app

Any generic BLE tool that can write to a characteristic works, for example
nRF Connect: connect to `TrailSense`, open the service above and write `O` to
CONTROL to press OK.

Next: [Scripting](07-scripting.md).
