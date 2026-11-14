# 4. User guide

[Documentation index](../README.md) · **English** · [Italiano](../it/04-guida-utente.md)

> **Safety first.** TrailSense is an experimental prototype. It does not replace
> a map, a compass, a certified GPS or normal mountain precautions. Read
> [the safety notice](12-troubleshooting-faq.md#safety-notice) before relying on it.

Contents: [Buttons](#the-five-buttons) · [Status bar](#the-status-bar) ·
[Home](#home) · [Recording a track](#recording-a-track) · [Walking back](#walking-back) ·
[Pressure experiment](#the-pressurealtitude-experiment) · [Environment](#environment) ·
[Position and speed](#position-and-speed) · [Wi-Fi and time](#wi-fi-and-time) ·
[Calibration](#calibration) · [Diagnostics](#diagnostics) · [Settings](#settings) ·
[Script](#script)

## The five buttons

| Button | Short press | Long press |
|---|---|---|
| **UP** | Move up / increase *(repeats while held)* | — |
| **DOWN** | Move down / decrease *(repeats while held)* | — |
| **LEFT** | Back / cancel | **Go to Home** |
| **RIGHT** | Next page / actions | — |
| **OK** | Confirm / select | Contextual action of the screen |

UP and DOWN repeat while held and accelerate after about 2.5 seconds. LEFT,
RIGHT and OK do not repeat: holding them is a different command.

### Combinations

| Combination | Effect |
|---|---|
| UP + DOWN | Cycle brightness (100 → 70 → 35 → 10 %) |
| LEFT + RIGHT held for 3 s | Save everything and reboot |

While two buttons are held together their single commands do **not** fire, so
a deliberate combination never triggers something else by accident.

The same five inputs are available wirelessly from the
[Android app](06-bluetooth-and-android-app.md).

## The status bar

Always on top, 13 pixels high:

```
[GPS 7] [REC] 14:35  [wifi] [bat]
```

- **GPS icon + number**: satellites in use. Green = good fix, amber = weak fix,
  red = no fix.
- **Blinking red dot**: recording. Two bars = paused.
- **Time**: source NTP > GPS > manual. `--:--` if it was never set.
- **Wi-Fi icon**: only when the radio is on. A **warning triangle** replaces it
  while an alarm is active.
- **Battery**: shown only when the optional divider is wired; otherwise an empty
  outline and `BAT --` in Diagnostics.
- **The line under the bar** turns amber or red during an alarm.

## Home

The home screen is a grid of 13 apps. Move with the arrows, open with **OK**.

| App | What it is for |
|---|---|
| Pressure | Pressure/altitude experiments |
| Environment | Temperature, humidity, pressure, logging |
| Position | All GPS fields |
| Sensors | Live values of every sensor |
| Record | Start a track recording |
| Tracks | Saved tracks: details, actions, delete |
| Return | Follow a saved track back |
| Speed | Speedometer and session statistics |
| Wi-Fi | Status, networks, actions |
| Settings | All parameters |
| Calibration | IMU axes, biases, barometer |
| Diagnostics | Hardware, memory, tasks, tests |
| Script | Runs the user script (see [Scripting](07-scripting.md)) |

## Recording a track

1. Home → **Record** → **OK**.
2. Type a name on the on-screen keyboard (the current date/time is proposed) →
   **long OK** to confirm. You can also type it from your phone: see
   [Wi-Fi and web](05-wifi-and-web.md#keyboard-page) or the
   [Android app](06-bluetooth-and-android-app.md).
3. The device enters **WAITING FOR FIX**. The file is created only when a valid
   fix arrives: if you give up before, nothing is left on disk.
4. From here:

| Command | Effect |
|---|---|
| **OK** | Pause / resume |
| **Long OK** | Stop and save (asks for confirmation) |
| **RIGHT** | Mark a waypoint at the current position |
| **UP / DOWN** | Switch between map view and statistics view |
| **Long LEFT** | Back to Home, **recording continues** |

The live map is always **north-up** and rescales itself to the area walked. The
scale bar at the bottom right tells you how big it is.

### When a point is saved

Not "once per second". A point is written when **at least one** of these is true:

- the minimum interval has passed **and** you moved at least the minimum
  distance (defaults 1 s and 3 m, editable in Settings);
- direction changed by more than 25°: a bend is stored immediately so the
  drawing does not cut it;
- 30 s passed with nothing else (heartbeat, so even a long stop leaves a trace).

Altitude never decides when to store a point: a perfectly flat route is
recorded normally using distance, time and changes of direction. Below
0.5 m/s **only** the heartbeat fires; this is what stops a lunch break from
becoming a cloud of two thousand overlapping points.

### If the device switches off while recording

Points are buffered in RAM and written to flash every 10 points or every 15
seconds. In the worst case you lose the buffered points, about ten seconds of
walking. At the next boot the firmware finds the interrupted file, truncates it
to a whole number of points, recomputes statistics and checksums and marks it
**recovered** (shown with a `!` in the list). **Nothing is ever deleted.**

## Walking back

1. Home → **Tracks** → choose the track → **OK**.
2. **RIGHT** to the actions → **Follow in reverse** → **OK**.

| Command | Effect |
|---|---|
| **UP / DOWN** | Switch map and data |
| **RIGHT** | North-up ↔ heading-up |
| **Long OK** | End navigation |

On the map the part already walked is grey, the part still ahead is light blue.
The white circle is you; its ring turns red when you leave the track.

### About direction, please read

The device can show an **arrow** only if it knows which way you face, and it
knows that **only while you walk**.

- **Walking** (above about 1.2 m/s): solid arrow. Turn until it points up and
  you are going the right way.
- **Standing still**: **no arrow**. You see an empty compass rose, the cardinal
  direction of the next target (for example "NE 47") and the hint *"walk a few m"*.

This is not a defect, it is the only honest answer. There is no magnetometer;
an arrow drawn while standing still would point confidently in a random
direction, which in a forest at dusk is worse than no arrow. **What to do:**
walk ten metres in any direction and the arrow appears.

Heading-up map mode is available only with a reliable direction and falls back
to north-up by itself, showing **N-UP!** in amber, when it loses it.

### Leaving the track

Beyond 30 m of lateral error the screen shows **"BACK ON TRACK"** and the
distance to the nearest point. The device guides you **to that point of the
track you already walked**, never to a shortcut: it does not know the ground in
between. The warning clears when you are back within 20 m (the hysteresis stops
it from flickering at the threshold).

## The pressure/altitude experiment

Measures directly how air pressure drops with altitude, using only the
barometer and the GPS of the device.

### Prepare

Home → **Pressure** → **+ New experiment** → give it a name (for example
"Building floors", "Monte Velino").

### Calibrate altitude

A barometer **cannot** know absolute altitude without a reference. Two ways,
both available with **long OK**:

- **From GPS (mode A).** At the first measurement with a valid fix the device
  uses the GPS altitude and the measured pressure to compute the equivalent
  sea-level pressure, and keeps it for the whole session:
  `p0 = p / (1 − h/44330)^5.255`. Immediate, inherits the GPS vertical error
  (typically 5–15 m).
- **Manual QNH (mode B).** Enter the sea-level pressure from an airport or
  weather station. More accurate if the value is recent, and **the only option
  indoors**, where GPS does not reach.

The reference is saved *with the session*, so every measurement is reduced with
the same number: **differences between points stay valid even if the absolute
value is not.**

### Take a measurement

**+ New measurement** → **OK**. A 5-second integration window collects every
published reading. At the end you see the mean and the **standard deviation**;
a hand over the sensor, a gust or a slamming door produce several pascals of
spread and the measurement is marked **UNSTABLE**. You decide whether to keep it.

Each measurement stores: sequence number, UTC timestamp, lat/lon, GPS altitude,
barometric altitude, HDOP, satellites, pressure in Pa and hPa, mean, deviation,
temperature, humidity, QNH used and a note.

### Analyse

**RIGHT** cycles three views:

- **Measurements**: the list. **Long OK** on one deletes it (with confirmation).
- **Chart**: altitude on the x axis, pressure on the y axis. Auto-scaled; with
  at least two different altitudes it overlays the **regression line** and the
  correlation coefficient *r*.
- **Analysis**: minimum, maximum, mean, height difference, pressure drop, slope
  in **hPa/m** and correlation.

Near sea level the expected slope is about **−0.12 hPa/m**: pressure drops by
about 1 hPa every 8.3 m of climb. An *r* above 0.99 means a good experiment.

## Environment

Home → **Environment**.

- **UP / DOWN**: change the highlighted quantity (temperature, humidity, pressure)
- **RIGHT**: logging interval (1 s, 5 s, 30 s, 1 min, 5 min)
- **OK**: start / stop the logging session
- **Long OK**: reset minimum, maximum and mean

The chart at the bottom covers about six minutes.

> **About temperature.** The BME280 sits a few centimetres from the ESP32-S3 and
> the backlit display, so it typically reads **1–3 °C above** the air. Correct it
> in *Settings → Temp offset*. The uncorrected value stays visible in
> *Sensors → Environment* as "Temp raw", so the offset is never hidden.

## Position and speed

**Position** shows every GPS field over two pages: latitude, longitude,
altitude, satellites, HDOP, fix quality, course, speed and time.

**Speed** is a speedometer with session statistics (maximum, average,
distance, time). A long press starts the phone hotspot so the same reading can
be shown on a phone screen: see [Wi-Fi and web](05-wifi-and-web.md#speed-page).

## Wi-Fi and time

Home → **Wi-Fi**. **RIGHT** cycles Status, Networks and Actions.

1. **Actions → Turn Wi-Fi on**
2. **Actions → Scan networks**
3. **Networks** → choose yours → **OK** → type the password (masked) → **long OK**

The password is stored in NVS and reused. **It is not encrypted.** Time syncs by
itself at the first connection, or with **Actions → Sync time**. Clock
reliability order: **NTP > GPS > manual**, always visible in *Wi-Fi → Status*
and in *Diagnostics*. Wi-Fi **turns itself off** when a recording starts (about
80 mA saved) and comes back when you stop; change it in *Settings → Off while rec.*

## Calibration

Home → **Calibration**. **RIGHT** cycles Axes, Actions and Barometer.

- **Axes** shows the three accelerations and three angular rates as live bars,
  plus an artificial horizon. Flat and screen up it must read about
  **X=0, Y=0, Z=+1**. If tilting moves the wrong bar, go to
  **Actions → Module orientation** and cycle the eight possible mountings.
- **Actions → Calibrate gyroscope**: lay the device down and do not touch it.
  The procedure **refuses** to average a moving gyroscope and restarts if
  disturbed, so a calibration that completes is a valid one. Biases are stored
  in NVS. **Calibrate gyro + accel** also stores the accelerometer offset and
  requires the device flat, screen up.
- **Barometer → OK** calibrates barometric altitude on the current GPS altitude.

## Diagnostics

Home → **Diagnostics**, four pages:

1. **Hardware**: what was found at boot and at which address
2. **Memory**: SRAM, PSRAM, flash, filesystem, fragmentation
3. **Tasks**: free stack of each of the ten tasks, error counters
4. **Test**: I²C scan, screen test, button test, memory check, log dump to USB,
   **format** (with confirmation, destructive)

If a module is missing the device **keeps working** without it and says so here.
A dead BME280 does not stop you from recording a track.

## Settings

All parameters in one list, grouped by section. **UP / DOWN** to move, **OK** to
edit, **UP / DOWN** to change the value, **OK** to confirm. The row being edited
is amber, so it is always clear what the buttons will do.

Changes are written to flash **three seconds after you stop pressing**, not on
every press: holding the brightness slider produces one write, not sixty.

The time zone uses a **POSIX TZ** string, which is what switches daylight
saving time automatically. Default for Italy:

```
CET-1CEST,M3.5.0/2,M10.5.0/3
```

## Script

Home → **Script** runs the user script stored on the device (or a built-in demo
if none is loaded). **OK** reloads it from flash. How to write and upload one:
[Scripting](07-scripting.md).

Next: [Wi-Fi and web](05-wifi-and-web.md).
