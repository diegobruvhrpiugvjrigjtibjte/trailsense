# 5. Wi-Fi and web

[Documentation index](../README.md) · **English** · [Italiano](../it/05-wifi-e-web.md)

The ESP32-S3 has one Wi-Fi radio. TrailSense uses it in two different ways,
never at the same time:

| Mode | When | What it is for |
|---|---|---|
| **Station** | You turn it on in the Wi-Fi app | Join your home network, sync the clock with NTP |
| **Hotspot (soft-AP)** | Long press on the Keyboard or Speed screen | A phone connects **directly to the device**, anywhere, even with no signal |

## Station mode and NTP

See the step-by-step in the [User guide](04-user-guide.md#wi-fi-and-time).
Implementation: `src/wifi/WiFiManager.*` (radio state machine) and
`src/wifi/TimeSyncManager.*` (NTP, time source priority NTP > GPS > manual).

- Credentials are stored in NVS, **not encrypted** (see [Overview](01-overview.md#what-it-does-not-do-stated-explicitly)).
- Wi-Fi turns off during a recording to save about 80 mA and is restored after
  (`Settings → Off while rec.`).
- The time zone is a POSIX TZ string (default `CET-1CEST,M3.5.0/2,M10.5.0/3`).

## The on-device hotspot

On a trail there is usually no network to join, so the device can become its
own access point and serve two small web pages. It is **never started
implicitly**, only by a long press, and the screen that started it shuts it
down when you leave it.

| Setting | Value (`src/Config.h`) |
|---|---|
| Network name (SSID) | `TrailSense` |
| Password | `trailsense1` |
| Address | `http://192.168.4.1` |

> The password is a fixed string compiled into the firmware. It stops the access
> point from being wide open, nothing more: anyone who can read the firmware can
> read it. Change `WEB_AP_PASSWORD` before building your own device.

Any address you type is answered with the active page, so after joining the
network you can open any URL in the phone browser.

### Keyboard page

Open any text field on the device (track name, Wi-Fi password, experiment
name), then **long press** to start the hotspot. On the phone, join
`TrailSense` and open `192.168.4.1`: you get a normal text box mirrored to the
device. Typing on the phone updates the device; **Accept** and **Cancel**
close the keyboard on the device.

### Speed page

On the **Speed** screen, a **long press** starts the hotspot in speed mode. The
page shows the current speed in km/h and the course, updated several times per
second: useful on a bike handlebar mount with the phone.

### HTTP API

Both pages are plain HTML served from flash and talk to a tiny JSON API. You
can use it from your own tools.

**Keyboard mode**

| Method | Path | Body / response |
|---|---|---|
| GET | `/api/state` | `{"title":"Name","text":"current text","max":24,"masked":false}` |
| POST | `/api/text` | Body: the full new text (plain). Response `ok` |
| POST | `/api/accept` | Confirms the keyboard on the device. Response `ok` |
| POST | `/api/cancel` | Cancels the keyboard on the device. Response `ok` |

**Speed mode**

| Method | Path | Response |
|---|---|---|
| GET | `/api/speed` | `{"fix":true,"kmh":4.3,"course":true,"deg":127}` |

`course` is `false` (and `deg` meaningless) whenever the direction is not
reliable, for the same reasons explained in
[the user guide](04-user-guide.md#about-direction-please-read).

### How it is built

`src/web/LocalWebServer.*`. One shared server with a `WebMode`
(`None`, `Keyboard`, `Speed`): the chip cannot run two access points at once.
Activating it stands the station connection down first; deactivating it hands
the radio back and re-enables the station only if Settings say so. The web
task runs on core 0 while the UI runs on core 1; every shared field is
protected by a short mutex, and a lock that cannot be taken is treated as
"try again next tick".

Example with `curl` from a laptop joined to the hotspot:

```bash
curl http://192.168.4.1/api/speed
curl -X POST --data "Monte Velino" http://192.168.4.1/api/text
curl -X POST http://192.168.4.1/api/accept
```

Next: [Bluetooth and Android app](06-bluetooth-and-android-app.md).
