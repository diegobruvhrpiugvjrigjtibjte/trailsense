/**
 * @file Config.h
 * @brief Tunable behaviour of the firmware: rates, thresholds, timeouts, sizes.
 *
 * BoardConfig.h answers "which pin?"; this file answers "how fast / how big /
 * how strict?". Nothing here is a magic number scattered in the sources.
 */

#pragma once
#ifndef TRAILSENSE_CONFIG_H
#define TRAILSENSE_CONFIG_H

#include <cstddef>
#include <cstdint>

// -----------------------------------------------------------------------------
// Compile-time feature flags (overridable from platformio.ini build_flags)
// -----------------------------------------------------------------------------

/// Log verbosity compiled into the binary: 0=off 1=ERROR 2=WARN 3=INFO
/// 4=DEBUG 5=VERBOSE. Anything above this is removed by the preprocessor.
#ifndef TS_LOG_LEVEL
#define TS_LOG_LEVEL 3
#endif

/// 1 only if a real battery voltage divider exists (see BoardConfig.h).
/// When 0 the UI shows "BAT --" and never fabricates a percentage.
#ifndef TS_ENABLE_BATTERY_MONITOR
#define TS_ENABLE_BATTERY_MONITOR 0
#endif

/// Compile the WiFi / NTP subsystem.
#ifndef TS_ENABLE_WIFI
#define TS_ENABLE_WIFI 1
#endif

/// Compile the USB CDC command console used to export data.
#ifndef TS_ENABLE_CONSOLE
#define TS_ENABLE_CONSOLE 1
#endif

namespace ts {
namespace config {

// -----------------------------------------------------------------------------
// Identity
// -----------------------------------------------------------------------------
constexpr const char* FIRMWARE_NAME    = "TrailSense";
constexpr const char* FIRMWARE_VERSION = "1.0.0";
constexpr uint16_t    SETTINGS_VERSION = 1;

// -----------------------------------------------------------------------------
// Task stack sizes (bytes) and priorities.
//
// Priorities: higher number == higher priority. Anything that talks to a
// timing-sensitive peripheral sits above the UI so a slow repaint can never
// starve the GPS UART or drop IMU samples.
//
// Stacks are sized from measured high-water marks with ~40% headroom; the
// SystemMonitor task logs a warning if any task drops below
// TASK_STACK_WARN_BYTES of free stack.
// -----------------------------------------------------------------------------
constexpr uint32_t STACK_INPUT      = 3072;
constexpr uint32_t STACK_IMU        = 4096;
constexpr uint32_t STACK_GPS        = 4608;
constexpr uint32_t STACK_ENV        = 3072;
constexpr uint32_t STACK_NAV        = 6144;
constexpr uint32_t STACK_STORAGE    = 6144;
constexpr uint32_t STACK_UI         = 12288;  ///< LovyanGFX + screen logic
constexpr uint32_t STACK_WIFI       = 5120;
constexpr uint32_t STACK_MONITOR    = 3584;
constexpr uint32_t STACK_CONSOLE    = 5120;
constexpr uint32_t STACK_WEB        = 6144;   ///< WebServer + AP, idle when inactive

constexpr uint32_t PRIO_IMU      = 6;
constexpr uint32_t PRIO_GPS      = 5;
constexpr uint32_t PRIO_INPUT    = 4;
constexpr uint32_t PRIO_NAV      = 3;
constexpr uint32_t PRIO_ENV      = 2;
constexpr uint32_t PRIO_STORAGE  = 2;
constexpr uint32_t PRIO_UI       = 2;
constexpr uint32_t PRIO_WIFI     = 1;
constexpr uint32_t PRIO_MONITOR  = 1;
constexpr uint32_t PRIO_CONSOLE  = 1;
constexpr uint32_t PRIO_WEB      = 1;

/// Core pinning. Core 0 also hosts the WiFi/BT stack, so the latency-critical
/// sensor tasks live on core 1 together with the UI.
constexpr int CORE_SENSORS = 1;
constexpr int CORE_UI      = 1;
constexpr int CORE_SYSTEM  = 0;

/// Warn when a task has less than this much stack left.
constexpr uint32_t TASK_STACK_WARN_BYTES = 512;

// -----------------------------------------------------------------------------
// Loop periods (milliseconds)
// -----------------------------------------------------------------------------
constexpr uint32_t PERIOD_INPUT_MS   = 10;    ///< 100 Hz button scan
constexpr uint32_t PERIOD_IMU_MS     = 10;    ///< 100 Hz IMU + fusion
/// 0.5 Hz: temperature/humidity/pressure do not move fast enough to justify
/// more, and a slower I2C cadence means fewer bus transactions competing with
/// the IMU for the same bus and fewer current-draw pulses over a long hike.
constexpr uint32_t PERIOD_ENV_MS     = 2000;
constexpr uint32_t PERIOD_NAV_MS     = 200;   ///< 5 Hz navigation solution
constexpr uint32_t PERIOD_MONITOR_MS = 1000;  ///< 1 Hz diagnostics
constexpr uint32_t PERIOD_GPS_MS     = 20;    ///< UART drain cadence
constexpr uint32_t PERIOD_CONSOLE_MS = 50;
/// Idle-poll rate of the web task, active or not - see web/LocalWebServer.h.
constexpr uint32_t PERIOD_WEB_MS     = 20;

/// UI frame pacing. The UI task wakes at UI_TICK_MS but only repaints when a
/// screen reports itself dirty, so a static screen costs almost nothing.
constexpr uint32_t UI_TICK_MS          = 33;   ///< ~30 Hz ceiling
constexpr uint32_t UI_IDLE_TICK_MS     = 100;  ///< 10 Hz when nothing moves
constexpr uint32_t UI_ANIMATION_MS     = 160;  ///< screen transition duration

// -----------------------------------------------------------------------------
// Queue depths
// -----------------------------------------------------------------------------
constexpr size_t QUEUE_INPUT_EVENTS   = 16;
constexpr size_t QUEUE_STORAGE_JOBS   = 12;
constexpr size_t QUEUE_SYSTEM_EVENTS  = 16;

// -----------------------------------------------------------------------------
// I2C
// -----------------------------------------------------------------------------
constexpr uint32_t I2C_MUTEX_TIMEOUT_MS = 200;
constexpr uint8_t  I2C_MAX_RETRIES      = 3;
/// Consecutive failures before a sensor is declared FAULT and taken offline.
constexpr uint8_t  SENSOR_FAULT_THRESHOLD = 8;

// -----------------------------------------------------------------------------
// BME280
// -----------------------------------------------------------------------------
constexpr uint8_t BME280_ADDR_PRIMARY   = 0x76;
constexpr uint8_t BME280_ADDR_SECONDARY = 0x77;
constexpr uint8_t BME280_CHIPID_BME280  = 0x60;  ///< true BME280 (has humidity)
constexpr uint8_t BME280_CHIPID_BMP280  = 0x58;  ///< BMP280: no humidity
constexpr uint8_t BME280_CHIPID_BMP280_S1 = 0x56;
constexpr uint8_t BME280_CHIPID_BMP280_S2 = 0x57;

/// Plausibility gates. Readings outside these are discarded as sensor errors.
constexpr float TEMP_MIN_VALID_C  = -45.0f;
constexpr float TEMP_MAX_VALID_C  =  85.0f;
constexpr float HUM_MIN_VALID_PCT =   0.0f;
constexpr float HUM_MAX_VALID_PCT = 100.0f;
constexpr float PRESS_MIN_VALID_PA = 30000.0f;   ///< ~9000 m altitude
constexpr float PRESS_MAX_VALID_PA = 110000.0f;

/// Exponential smoothing factor for environment readings (0..1, higher = faster).
constexpr float ENV_FILTER_ALPHA_TEMP  = 0.20f;
constexpr float ENV_FILTER_ALPHA_HUM   = 0.20f;
constexpr float ENV_FILTER_ALPHA_PRESS = 0.15f;

/// Samples averaged into one experiment measurement, and the pacing between
/// them. 20 x 250 ms = 5 s of integration per measurement point.
constexpr uint16_t EXPERIMENT_SAMPLE_COUNT     = 20;
constexpr uint32_t EXPERIMENT_SAMPLE_PERIOD_MS = 250;
/// A measurement whose pressure standard deviation exceeds this is flagged
/// as unstable (wind gust, door slam, hand over the sensor).
constexpr float EXPERIMENT_MAX_STDDEV_PA = 25.0f;

// -----------------------------------------------------------------------------
// Battery (resistive divider on PIN_BATTERY_ADC) - see BoardConfig.h, WIRING.md
// -----------------------------------------------------------------------------
/// Deliberately slow: a battery's rest voltage moves over minutes, not
/// seconds, so there is nothing to gain from reading it often - only ADC
/// noise and one more thing competing for CPU time on a long hike.
constexpr uint32_t PERIOD_BATTERY_MS = 15000;   ///< every 15 s
/// Raw ADC samples averaged into one reading, taken back-to-back. The ESP32
/// ADC is noisy enough on its own that a single sample is not trustworthy.
constexpr uint8_t BATTERY_OVERSAMPLE_COUNT = 32;
/// Exponential smoothing across successive PERIOD_BATTERY_MS readings, on
/// top of the oversampling above - the displayed number should drift, not
/// jump, even if one 15 s sample was a little noisy.
constexpr float BATTERY_FILTER_ALPHA = 0.30f;
/// Plausibility gate: outside this the divider is almost certainly not
/// wired (floating pin, wrong resistor, or no battery), so the reading is
/// discarded as a sensor error rather than shown as a wrong percentage.
constexpr float BATTERY_MIN_VALID_V = 2.5f;
constexpr float BATTERY_MAX_VALID_V = 4.4f;

// -----------------------------------------------------------------------------
// MPU6050
// -----------------------------------------------------------------------------
constexpr uint8_t MPU_ADDR_PRIMARY   = 0x68;  ///< AD0 low
constexpr uint8_t MPU_ADDR_SECONDARY = 0x69;  ///< AD0 high
constexpr uint8_t MPU_WHOAMI_EXPECTED = 0x68;

/// Gyro full scale +/-500 deg/s, accel full scale +/-4 g: enough dynamic range
/// for a handheld device without wasting resolution.
constexpr uint8_t MPU_GYRO_FS_SEL  = 1;  ///< 0=250 1=500 2=1000 3=2000 dps
constexpr uint8_t MPU_ACCEL_FS_SEL = 1;  ///< 0=2g  1=4g   2=8g    3=16g
constexpr uint8_t MPU_DLPF_CFG     = 3;  ///< 44 Hz accel / 42 Hz gyro bandwidth
constexpr uint8_t MPU_SAMPLE_DIV   = 9;  ///< 1 kHz / (1+9) = 100 Hz

/// Gyro bias calibration: number of samples and the motion gate that aborts it.
constexpr uint16_t MPU_CALIB_SAMPLES         = 600;   ///< 6 s at 100 Hz
constexpr float    MPU_CALIB_MAX_GYRO_DPS    = 2.0f;  ///< reject if rotating
constexpr float    MPU_CALIB_MAX_ACC_DEV_G   = 0.06f; ///< reject if shaken

// -----------------------------------------------------------------------------
// Sensor fusion
// -----------------------------------------------------------------------------
/// Mahony filter gains. Kp dominates the accelerometer pull on roll/pitch,
/// Ki slowly removes residual gyro bias that survived calibration.
constexpr float FUSION_MAHONY_KP = 1.6f;
constexpr float FUSION_MAHONY_KI = 0.004f;

/// Below this speed the GPS course-over-ground is meaningless noise and is
/// never used to discipline yaw. ~1.2 m/s is a slow but deliberate walk.
/// This is only the factory default: it is copied into Settings::headingMinSpeedMs
/// at first boot and can be lowered from the Impostazioni screen for a slower
/// gait, since the right value depends on the person and the terrain.
constexpr float HEADING_GPS_MIN_SPEED_MS = 1.2f;
/// Fraction of the GPS/gyro yaw error corrected per navigation tick. Small so
/// the map never snaps; full convergence takes a few seconds of walking.
constexpr float HEADING_GPS_CORRECT_GAIN = 0.06f;
/// Heading is declared unreliable this long after the last GPS discipline.
constexpr uint32_t HEADING_VALID_TIMEOUT_MS = 25000;
/// Consecutive qualifying GPS fixes required before yaw is first locked.
constexpr uint8_t HEADING_GPS_LOCK_SAMPLES = 3;
/// Graphical rotation limiter: dead zone and maximum slew of the map/arrow.
constexpr float HEADING_DISPLAY_DEADZONE_DEG = 2.0f;
constexpr float HEADING_DISPLAY_MAX_RATE_DPS = 120.0f;
constexpr float HEADING_DISPLAY_SMOOTH_ALPHA = 0.25f;

// -----------------------------------------------------------------------------
// GPS validity gates
// -----------------------------------------------------------------------------
constexpr uint8_t  GPS_MIN_SATELLITES     = 4;
constexpr float    GPS_MAX_HDOP           = 5.0f;
constexpr uint32_t GPS_FIX_MAX_AGE_MS     = 5000;   ///< older than this = stale
constexpr uint32_t GPS_NO_DATA_TIMEOUT_MS = 10000;  ///< no NMEA at all = fault
/// A jump implying more than this ground speed between consecutive fixes is
/// rejected as a GPS glitch (250 km/h; well above hiking, below teleporting).
constexpr float GPS_MAX_PLAUSIBLE_SPEED_MS = 70.0f;
/// Serial receive buffer for the NMEA stream.
constexpr size_t GPS_UART_RX_BUFFER = 2048;

/// Doppler-derived speed from a receiver like the NEO-6M is genuinely noisy
/// at walking pace - a stationary unit can report 0.1-0.5 m/s of nothing.
/// Below this, GPSManager reports exactly 0 rather than that noise, so every
/// screen that shows fix.speedMs (not just the ones that smooth it
/// themselves) reads "stopped" as stopped instead of a wandering decimal.
constexpr float GPS_SPEED_DEADZONE_MS = 0.4f;
/// Exponential smoothing on fix.speedMs itself, applied once at the source so
/// every consumer benefits, not only screens that added their own filter.
constexpr float GPS_SPEED_FILTER_ALPHA = 0.35f;

// -----------------------------------------------------------------------------
// Track recording
// -----------------------------------------------------------------------------
/// Adaptive point-logging rules. A point is stored when ANY of these fire.
constexpr uint32_t TRACK_MIN_INTERVAL_MS   = 1000;  ///< never faster than 1 Hz
constexpr uint32_t TRACK_MAX_INTERVAL_MS   = 30000; ///< heartbeat while stopped
constexpr float    TRACK_MIN_DISTANCE_M    = 3.0f;  ///< walking resolution
constexpr float    TRACK_COURSE_CHANGE_DEG = 25.0f; ///< corner detection
/// Ignore smaller GPS altitude oscillations when accumulating ascent/descent.
/// Altitude does not trigger track-point recording: movement rules do.
constexpr float    TRACK_ELEVATION_NOISE_M = 4.0f;
/// Below this speed the device is considered stationary and only the heartbeat
/// point is written; this is what stops GPS noise from spraying a point cloud.
constexpr float    TRACK_STATIONARY_SPEED_MS = 0.5f;

/// Points buffered in RAM before a flush to flash. Bounds both flash wear and
/// how much data an unexpected power loss can cost (worst case 10 points).
constexpr uint16_t TRACK_FLUSH_EVERY_POINTS = 10;
constexpr uint32_t TRACK_FLUSH_INTERVAL_MS  = 15000;

constexpr uint16_t TRACK_MAX_POINTS_IN_RAM  = 4096;  ///< PSRAM view buffer
constexpr uint8_t  TRACK_MAX_TRACKS         = 64;
constexpr uint8_t  TRACK_NAME_MAX_LEN       = 24;

/// Refuse to start a recording with less than this much free filesystem space.
constexpr uint32_t STORAGE_MIN_FREE_BYTES = 128 * 1024;

// -----------------------------------------------------------------------------
// Navigation / track-back
// -----------------------------------------------------------------------------
/// A waypoint counts as reached inside this radius; it must then be left by
/// more than the hysteresis before the target can revert (anti-flapping).
constexpr float NAV_WAYPOINT_REACHED_M    = 12.0f;
constexpr float NAV_WAYPOINT_HYSTERESIS_M = 6.0f;
/// Look-ahead: aim at a point this far along the track rather than the nearest
/// one, so the arrow leads the user instead of pointing at their feet.
constexpr float NAV_LOOKAHEAD_M           = 25.0f;
/// Cross-track distance that triggers the "off track" warning.
constexpr float NAV_OFF_TRACK_WARN_M      = 30.0f;
constexpr float NAV_OFF_TRACK_CLEAR_M     = 20.0f;   ///< hysteresis back to OK
/// Arrival radius on the final destination.
constexpr float NAV_ARRIVED_M             = 10.0f;
/// Search window (in points) around the last match when re-locating the user
/// on the track. Bounds the per-tick cost on long tracks.
constexpr int   NAV_SEARCH_WINDOW_POINTS  = 120;
/// Speed used for ETA when the user is slower than this (avoids ETA = infinity).
constexpr float NAV_MIN_ETA_SPEED_MS      = 0.4f;
/// Exponential smoothing on the user's projected position before it drives
/// nearest-segment matching, cross-track distance and the arrow bearing.
/// Unlike advanceTarget()'s hysteresis (which stops the *target* jumping
/// backwards), nothing previously damped raw GPS jitter in the position
/// itself, so the nearest-segment search - which has no memory of its own -
/// could flicker between adjacent segments tick to tick even while standing
/// still, and the same noise could keep the final arrival check just short
/// of NAV_ARRIVED_M. Same filter family as GPS_SPEED_FILTER_ALPHA.
constexpr float NAV_POSITION_FILTER_ALPHA = 0.4f;

// -----------------------------------------------------------------------------
// Track simplification (Douglas-Peucker) used for on-screen drawing only.
// The stored file always keeps every recorded point.
// -----------------------------------------------------------------------------
constexpr float  TRACK_SIMPLIFY_EPSILON_M = 2.0f;
constexpr size_t TRACK_DRAW_MAX_POINTS    = 512;

// -----------------------------------------------------------------------------
// Environment logging sessions
// -----------------------------------------------------------------------------
constexpr uint16_t ENV_LOG_MAX_SAMPLES_RAM = 720;
constexpr uint16_t ENV_TREND_HISTORY       = 80;  ///< pixels-wide mini graph

// -----------------------------------------------------------------------------
// Display / UI
// -----------------------------------------------------------------------------
constexpr uint8_t  BACKLIGHT_DEFAULT_PCT = 70;
constexpr uint8_t  BACKLIGHT_DIM_PCT     = 15;
constexpr uint8_t  BACKLIGHT_NIGHT_PCT   = 8;
constexpr uint32_t BACKLIGHT_DIM_AFTER_MS = 45000;
constexpr uint32_t BACKLIGHT_OFF_AFTER_MS = 180000;

constexpr uint8_t  STATUSBAR_HEIGHT = 13;

// -----------------------------------------------------------------------------
// Buttons
// -----------------------------------------------------------------------------
constexpr uint32_t BTN_DEBOUNCE_MS       = 25;
constexpr uint32_t BTN_LONG_PRESS_MS     = 700;
constexpr uint32_t BTN_REPEAT_DELAY_MS   = 500;   ///< before auto-repeat starts
constexpr uint32_t BTN_REPEAT_PERIOD_MS  = 120;   ///< auto-repeat cadence
constexpr uint32_t BTN_REPEAT_FAST_AFTER_MS = 2500;
constexpr uint32_t BTN_REPEAT_FAST_PERIOD_MS = 45;

// -----------------------------------------------------------------------------
// WiFi / time
// -----------------------------------------------------------------------------
constexpr uint32_t WIFI_SCAN_TIMEOUT_MS    = 12000;
constexpr uint32_t WIFI_CONNECT_TIMEOUT_MS = 20000;
constexpr uint8_t  WIFI_MAX_SAVED_NETWORKS = 8;
constexpr uint8_t  WIFI_MAX_SCAN_RESULTS   = 20;
constexpr const char* NTP_SERVER_1 = "pool.ntp.org";
constexpr const char* NTP_SERVER_2 = "time.nist.gov";
constexpr uint32_t NTP_TIMEOUT_MS  = 15000;
/// Default POSIX TZ string: Central European Time with EU daylight saving.
constexpr const char* DEFAULT_TZ_POSIX = "CET-1CEST,M3.5.0/2,M10.5.0/3";

// -----------------------------------------------------------------------------
// Local web server (see web/LocalWebServer.h)
// -----------------------------------------------------------------------------
/// Fixed on purpose, not user-configurable: this is a private hotspot for the
/// owner's own phone, not a secret worth protecting or rotating. Same
/// reasoning already stated for WiFi credentials in WiFiManager.h. WPA2
/// requires at least 8 characters.
constexpr const char* WEB_AP_SSID     = "TrailSense";
constexpr const char* WEB_AP_PASSWORD = "trailsense1";
/// ESP32 soft-AP's default gateway address; shown to the user so they know
/// where to point a browser once connected to WEB_AP_SSID.
constexpr const char* WEB_AP_URL      = "192.168.4.1";

// -----------------------------------------------------------------------------
// Bluetooth LE input (see ble/BleInputServer.h)
// -----------------------------------------------------------------------------
/// Name the phone app scans for. Unlike WEB_AP_SSID this radio is always on
/// from boot - there are no physical buttons on this build to press to turn
/// it on, so it has to already be running.
constexpr const char* BLE_DEVICE_NAME = "TrailSense";

// -----------------------------------------------------------------------------
// Filesystem layout
// -----------------------------------------------------------------------------
constexpr const char* FS_PARTITION_LABEL = "littlefs";
constexpr const char* PATH_TRACKS        = "/tracks";
constexpr const char* PATH_EXPERIMENTS   = "/exp";
constexpr const char* PATH_ENVLOGS       = "/envlog";
constexpr const char* PATH_SETTINGS      = "/settings.bin";
constexpr const char* PATH_SCRIPT        = "/script.txt";
/// Total-size ceiling for a script uploaded over BLE, across every 'C'/'E'
/// chunk of one upload combined - see BleInputServer's SCRIPT
/// characteristic and SCRIPTING.md "Loading a script over BLE". Not a
/// single-write limit: the chunked protocol means a script can arrive as
/// many writes, so this is the actual ceiling on script length, chosen
/// generously (16 KB is a very long script for what this language and an
/// 80x160 screen can do) while still bounding worst-case heap growth from
/// a runaway or malicious upload.
constexpr size_t SCRIPT_MAX_BYTES        = 16384;
constexpr const char* NVS_NAMESPACE_WIFI = "ts_wifi";
constexpr const char* NVS_NAMESPACE_CAL  = "ts_cal";
constexpr const char* NVS_NAMESPACE_SYS  = "ts_sys";

}  // namespace config
}  // namespace ts

#endif  // TRAILSENSE_CONFIG_H
