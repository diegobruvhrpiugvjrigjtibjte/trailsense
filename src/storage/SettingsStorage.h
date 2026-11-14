/**
 * @file SettingsStorage.h
 * @brief Persistent user settings, with write debouncing to spare the flash.
 *
 * ---------------------------------------------------------------------------
 *  FLASH WEAR
 * ---------------------------------------------------------------------------
 *  Settings change while the user holds DOWN on a brightness slider - dozens
 *  of times per second. Writing on every change would burn through the erase
 *  budget of a flash sector in an afternoon.
 *
 *  Instead: set() marks the block dirty, and the actual write happens only
 *  after SETTINGS_WRITE_DELAY_MS of quiet, and only if the bytes really
 *  differ from what is already stored. save() forces it immediately, and is
 *  called before a reboot or when a recording starts.
 */

#pragma once

#include <cstdint>

#include "Config.h"

namespace ts {
namespace storage {

/// Every user-adjustable value, in one POD so it can be CRC'd and written as
/// a single block. Field order is part of the on-disk format; append only.
struct Settings {
    uint16_t version = config::SETTINGS_VERSION;
    uint16_t size    = 0;   ///< sizeof(Settings), for forward compatibility.

    // --- Display ---
    uint8_t  brightness   = config::BACKLIGHT_DEFAULT_PCT;  ///< 5..100
    uint8_t  themeMode    = 0;   ///< display::ThemeMode
    uint8_t  rotation     = 0;   ///< 0..3
    uint8_t  reserved0    = 0;
    uint32_t dimAfterMs   = config::BACKLIGHT_DIM_AFTER_MS;
    uint32_t offAfterMs   = config::BACKLIGHT_OFF_AFTER_MS;

    // --- Time ---
    char    timezone[48] = {0};   ///< POSIX TZ string.
    uint8_t use24h       = 1;
    uint8_t dateFormat   = 0;     ///< timeutil::DateFormat
    uint8_t useImperial  = 0;     ///< Reserved: the UI is metric today.
    uint8_t reserved1    = 0;

    // --- Environment sensor ---
    /// Default corrects for self-heating from being enclosed in the case
    /// next to the ESP32-S3 and the display, not zero: see BME280Manager.h.
    /// Deliberately the low end of the documented 1-3 C range, since this
    /// unit's sensor sits in its own small compartment away from the other
    /// boards rather than sharing open air with them - still adjustable per
    /// device from Impostazioni if a specific unit runs hotter or cooler.
    float temperatureOffsetC = -1.0f;
    float pressureOffsetPa   = 0.0f;
    float seaLevelPa         = 0.0f;   ///< 0 means "not set".
    uint8_t seaLevelManual   = 0;      ///< 1 if the user typed it in.
    uint8_t reserved2[3]     = {0, 0, 0};

    // --- IMU ---
    uint8_t imuAxisPreset  = 0;   ///< sensors::AxisPreset
    uint8_t imuEnabled     = 1;
    uint8_t reserved3[2]   = {0, 0};

    // --- GPS ---
    uint8_t gpsUpdateRateHz = 1;
    uint8_t gpsMinSatellites = config::GPS_MIN_SATELLITES;
    uint8_t reserved4[2]    = {0, 0};
    float   gpsMaxHdop      = config::GPS_MAX_HDOP;

    // --- Recording ---
    float    trackMinDistanceM  = config::TRACK_MIN_DISTANCE_M;
    uint32_t trackMinIntervalMs = config::TRACK_MIN_INTERVAL_MS;

    // --- Navigation ---
    /// nav::MapOrientation. Defaults to Course-Up (1): the map auto-points the
    /// way the arrow does. NavigationScreen still falls back to North-Up with
    /// a visible warning whenever the heading is not reliable, so this default
    /// never draws a direction the firmware is not actually sure of.
    uint8_t mapOrientation = 1;
    uint8_t reserved5[3]   = {0, 0, 0};

    // --- WiFi ---
    uint8_t wifiEnabled           = 0;
    uint8_t wifiAutoConnect       = 1;
    uint8_t wifiOffWhileRecording = 1;
    uint8_t reserved6             = 0;

    // --- Logging ---
    uint8_t logLevel     = 3;   ///< log::Level
    uint8_t reserved7[3] = {0, 0, 0};

    // --- Navigation, continued (appended after the fact; see field-order note) ---
    /// m/s. Below this, GPS course-over-ground is not trusted as a heading
    /// reference (see SensorFusion.h). Lower it for a slower gait; raise it
    /// if the arrow locks on while the walker is still just shifting weight.
    float headingMinSpeedMs = config::HEADING_GPS_MIN_SPEED_MS;

    // --- Modules, continued (appended after the fact; see field-order note) ---
    /// Per-module on/off switches, checked once at boot (AppController::
    /// initSensors()) before a module is even probed. Turning one off is not
    /// the same as it failing to answer: SystemState::Capabilities reports it
    /// absent either way, so the rest of the firmware degrades exactly like
    /// it does for a module that genuinely is not wired.
    uint8_t envEnabled     = 1;   ///< BME280/BMP280 (temperature, humidity, pressure).
    uint8_t batteryEnabled = 1;   ///< Resistive-divider battery reading.
    uint8_t reserved8[2]   = {0, 0};

    // NOTE: a uint8_t autoRotate field briefly lived here (auto-rotate was
    // tried and then removed - see git history if that's ever wanted back).
    // Its slot is intentionally left reserved rather than reused, since this
    // struct is a fixed-layout on-disk format: a device that already wrote
    // that byte as 1 must not have some new, differently-meaning field read
    // that same stale byte after an update.
    uint8_t reserved9[4]  = {0, 0, 0, 0};

    uint32_t crc32 = 0;   ///< CRC of every byte before this field.
};

/// How long the settings must be untouched before they are written.
constexpr uint32_t SETTINGS_WRITE_DELAY_MS = 3000;

class SettingsStorage {
public:
    static SettingsStorage& instance();

    /**
     * @brief Load from the filesystem, or fall back to defaults.
     * @return false if the stored block was missing or failed its CRC, in
     *         which case defaults are in effect and will be written on the
     *         next save. The old file is never silently deleted.
     */
    bool begin();

    /// Mutable access. Every write must be followed by markDirty().
    Settings& mutableSettings() { return settings_; }
    const Settings& settings() const { return settings_; }

    /// Note that something changed and schedule a deferred write.
    void markDirty();

    /// Call once per second. Performs the deferred write when due.
    void tick();

    /// Write now, regardless of the debounce timer.
    bool save();

    /// Reset every field to its compiled-in default and save.
    bool resetToDefaults();

    bool isDirty() const { return dirty_; }
    uint32_t writeCount() const { return writeCount_; }
    uint32_t lastSaveMs() const { return lastSaveMs_; }

private:
    SettingsStorage() = default;

    void applyDefaults();
    static uint32_t computeCrc(const Settings& s);

    Settings settings_{};
    bool     dirty_       = false;
    bool     loaded_      = false;
    uint32_t dirtySinceMs_ = 0;
    uint32_t lastSaveMs_  = 0;
    uint32_t writeCount_  = 0;
};

}  // namespace storage
}  // namespace ts
