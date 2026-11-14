# 9. Architecture

[Documentation index](../README.md) · **English** · [Italiano](../it/09-architettura.md)

For people who need to change the firmware. Decisions are explained, not just
described: if something looks odd, the reason is here or in the comment at the
top of the corresponding file.

## Principles

- **Data flows one way.** Producers (sensors, GPS) publish immutable snapshots
  to `SystemState`; consumers (UI, navigation) take a copy. Nobody calls
  backwards.
- **No module knows about the UI.** `TrackRecorder` does not know the screens,
  `GPSManager` does not know the display. The only place where pieces meet is
  `AppController`.
- **Every failure is optional.** No failed initialisation stops the boot. A
  device with a dead barometer is still a working GPS logger, and says so.
- **Unreliable data is declared.** Direction without a magnetometer, an
  uncalibrated barometric altitude, a battery without a divider: never a
  plausible number instead of "I don't know".

## Layers

```
                    ┌─────────────────────────────┐
                    │      ui/  (screens)          │
                    │   ScreenManager, StatusBar   │
                    └──────────────┬──────────────┘
                                   │ reads copies
                    ┌──────────────▼──────────────┐
                    │  core/SystemState (mutex)    │
                    │  core/EventBus (queue+alert) │
                    └──────────────▲──────────────┘
                                   │ publishes
    ┌──────────┬──────────┬────────┴────┬───────────┬──────────┐
    │ sensors/ │   gps/   │ navigation/ │  storage/ │  wifi/   │
    └────┬─────┴────┬─────┴──────┬──────┴─────┬─────┴────┬─────┘
    ┌────▼──────────▼────────────▼────────────▼──────────▼─────┐
    │ board/ (I2CBus, BoardConfig)  display/  input/  utils/    │
    └───────────────────────────────────────────────────────────┘
        side modules: web/ (hotspot), ble/ (GATT), script/ (engine), console/
```

`core/AppController` builds everything, creates the tasks and wires the pieces.
It is the only file that includes half the project, on purpose: coupling is
concentrated in one place instead of spread around.

## Source tree

```
src/
  main.cpp          entry point, only setup()/loop()
  Config.h          rates, thresholds, timeouts, sizes, feature flags
  board/            BoardConfig.h (ALL GPIOs), I2CBus, BoardDiagnostics
  core/             SystemState, EventBus, AppController
  display/          LGFX_Config, DisplayManager, Theme, Fonts, Icons, Widgets
  input/            InputEvent, ButtonManager
  sensors/          BME280Manager, MPU6050Manager, SensorFusion, Barometry, BatteryManager
  gps/              GPSFix, GPSManager
  navigation/       NavigationMath, TrackProjection, TrackSimplifier, TrackRecorder, TrackNavigator
  storage/          CRC, TrackFormat, StorageManager, TrackStorage, SettingsStorage, ExperimentStorage
  wifi/             WiFiManager, TimeSyncManager
  web/              LocalWebServer (hotspot, keyboard and speed pages)
  ble/              BleInputServer (GATT service)
  script/           Lexer, AST, Parser, Interpreter, Value
  console/          CommandConsole (USB export)
  ui/               Screen, ScreenManager, StatusBar and the screens
  utils/            Logger, TimeUtils, MathUtils, MemoryUtils
```

## FreeRTOS tasks

Pinning is deliberate: core 0 already hosts the Wi-Fi stack, so
latency-sensitive tasks live on core 1.

| Task | Period | Prio | Core | Stack | Does |
|---|---|---|---|---|---|
| **IMU** | 10 ms (100 Hz) | 6 | 1 | 4 096 | Reads MPU6050, steps the Mahony filter |
| **GPS** | 20 ms | 5 | 1 | 4 608 | Drains the UART FIFO, validates the fix |
| **Input** | 10 ms (100 Hz) | 4 | 1 | 3 072 | Samples the 5 buttons, emits events |
| **Nav** | 200 ms (5 Hz) | 3 | 1 | 6 144 | Recorder + navigator + display heading |
| **Env** | 500 ms (2 Hz) | 2 | 1 | 3 072 | Reads the BME280 |
| **UI** | 33–100 ms | 2 | 1 | 12 288 | Input, events, rendering |
| **Storage** | 1 s | 2 | 0 | 6 144 | Delayed settings write, safety flush |
| **WiFi** | 100 ms | 1 | 0 | 5 120 | Radio state machine, NTP |
| **Monitor** | 1 s | 1 | 0 | 3 584 | Memory, stacks, alarms |
| **Console** | 50 ms | 1 | 0 | 5 120 | USB CDC console |

Every loop uses `vTaskDelayUntil`, not `vTaskDelay`, so one slow iteration does
not shift the cadence of the next ones. `delay()` appears nowhere in normal
operation.

The IMU has the highest priority because it is the only task that loses
information when it skips a cycle: the gyroscope is integrated, and a missed
sample is permanent drift. GPS follows because its FIFO is finite. The UI is
deliberately low: a lost frame is invisible, a lost fix is not.

## Concurrency

- **SystemState**: one mutex, held only for a struct copy (microseconds),
  never while drawing or touching a peripheral, and no path takes a second lock
  while holding it, so deadlock is structurally impossible. A `publish()` that
  cannot get the lock within 50 ms **drops** the value (a fresher one is
  coming); a `read()` that fails returns a default struct with `valid = false`.
- **I²C bus**: BME280 (2 Hz) and MPU6050 (100 Hz) share two wires but are read
  by two tasks. `hw::I2CBus` holds a mutex for the whole transaction, with an
  RAII `I2CBus::Lock` for multi-call sequences.
- **Filesystem**: RAII `StorageManager::Lock` around every access, 3 s timeout,
  clean failure and an error counter instead of blocking.

## Memory

The 80×160 RGB565 framebuffer is 25 600 bytes and lives in internal SRAM
because SPI DMA cannot read from PSRAM and full-screen fills through the PSRAM
cache are measurably slower. PSRAM, when available, holds the navigator point
buffer (4 096 × 8 B) and cumulative distances (4 096 × 4 B). Without PSRAM (the
current build, see [Build and flash](03-build-and-flash.md#flash-mode-and-psram))
the navigator capacity drops to 512 points and the device declares the reduced
mode.

Measured with the current build:

```
RAM   : 112 044 B of 327 680 (34.2 %)
Flash : 1 720 369 B of the 4 MB OTA slot (41.0 %)
```

## Sensor fusion

Inputs: 3-axis accelerometer, 3-axis gyroscope, GPS course over ground. **No
magnetometer.** Roll and pitch are observable (gravity is an absolute vertical
reference); yaw is not, and the gyroscope drifts a few degrees per minute.

1. A **Mahony** filter (quaternion + integral of the accelerometer error) keeps
   the attitude. Kp dominates gravity correction, Ki removes residual gyro bias.
2. Accelerometer correction is applied **only when |a| is within 0.25 g of 1 g**:
   under linear acceleration the measured vector is not gravity.
3. Absolute heading advances by **deltas of the quaternion yaw**, not by
   integrating raw `gz`; tilting the device like a phone does not rotate the map.
4. The **GPS course** disciplines heading only when the fix and course are
   valid, speed ≥ 1.2 m/s, the fix is fresh and HDOP is within limits; three
   consecutive qualified fixes are needed before the first lock.
5. The course is **smoothed** (α = 0.35) before use.
6. After the lock, **6 % of the error** is corrected per update: the map
   converges in a few seconds of walking without jumping.
7. When you stop, the last heading is **frozen**.
8. After 25 s without discipline the heading becomes **Stale** and the UI says so.

The drawn angle goes through `smoothAngleTowards`: 2° dead zone, 120 °/s rate
limit, α = 0.25 interpolation. The 359° → 0° wrap is handled by
`angleDifference` (returns +1, not −359), covered by tests.

## Return navigation

1. The track is loaded into a flat array **in walking order**; reverse is done
   by reversing the array once at load time.
2. Each update searches the nearest segment in a **±120 point window** around
   the previous match, which also keeps the solution from jumping to the wrong
   branch of a self-crossing track.
3. The target is a point **25 m ahead** (look-ahead), so the arrow guides
   instead of pointing at your feet.
4. The target index is **monotonic** unless you regress beyond threshold +
   hysteresis.
5. Off track: alarm at 30 m, cleared at 20 m.
6. An invalid fix **freezes the solution** instead of being used.

## User interface

- **Dirty-flag rendering**: the UI task wakes up to 30 times a second but
  redraws only when a screen declares itself dirty; screens compare field by
  field and quantise to the displayed resolution.
- **Double buffering**: screens draw into an off-screen canvas; `present()`
  pushes it in one DMA transfer. Screen transitions push the same canvas with a
  horizontal offset (`presentShifted`).
- **80-pixel layout**: designed for this panel. Tiny font 6×8 fits 12
  characters in the 74 usable pixels; `widgets::fitText()` truncates with a
  final dot so you can see a name continues.

## Extending the firmware

**Add a screen**: add the value to `ui::ScreenId` and its name to
`screenName()`; derive from `ui::Screen` implementing `id()`, `title()`,
`draw()`; instantiate it statically in `AppController.cpp` and register it in
`initScreens()`; add a row to `kEntries` in `HomeScreen.cpp` to show it on Home.

**Add a sensor**: write the manager in `src/sensors/` with `begin()`, `read()`
and a state; add its data struct to `SensorSnapshot.h`; add publish/read to
`SystemState` and a flag to `SystemState::Capabilities`; read it from the right
task in `AppController`.

**Add a setting**: append the field **at the end** of `storage::Settings` (field
order is part of the on-disk format); bump `config::SETTINGS_VERSION`; add the
entry, label, value text and `adjust()` logic in `SettingsScreen`.

Next: [Testing and verification](10-testing-and-verification.md).
