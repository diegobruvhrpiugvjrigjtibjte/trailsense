/**
 * @file SensorSnapshot.h
 * @brief Plain-data structures exchanged between the sensor tasks and the rest
 *        of the firmware.
 *
 * Every struct here is a value type with no pointers and no ownership: a
 * producer fills one on its own stack and publishes a copy under a mutex, and
 * consumers take a copy to work on. That is what keeps the UI free of torn
 * reads without holding a lock while it renders.
 */

#pragma once

#include <cstdint>

namespace ts {
namespace sensors {

/// Lifecycle of a sensor, as reported on the Diagnostics screen.
enum class SensorStatus : uint8_t {
    Absent = 0,   ///< Not found at any known address at boot.
    Ok,           ///< Responding and delivering plausible values.
    Degraded,     ///< Responding, but some readings are being rejected.
    Fault,        ///< Too many consecutive errors; taken offline.
    Calibrating,  ///< Busy with a calibration routine.
};

const char* sensorStatusName(SensorStatus status);

/// Which chip the environment driver actually found.
enum class EnvChip : uint8_t {
    None = 0,
    BME280,   ///< Temperature + humidity + pressure.
    BMP280,   ///< Temperature + pressure only: NO humidity sensor.
};

// -----------------------------------------------------------------------------
// Environment (BME280 / BMP280)
// -----------------------------------------------------------------------------

struct EnvironmentData {
    float temperatureC   = 0.0f;  ///< Filtered, with the user offset applied.
    float temperatureRawC = 0.0f; ///< Straight from the chip, offset excluded.
    float humidityPct    = 0.0f;  ///< 0 and hasHumidity=false on a BMP280.
    float pressurePa     = 0.0f;  ///< Filtered absolute pressure.
    float pressureRawPa  = 0.0f;

    /// Barometric altitude, valid only once a sea-level reference exists.
    float altitudeBaroM  = 0.0f;
    float seaLevelPa     = 0.0f;
    bool  baroCalibrated = false;

    bool         valid        = false;  ///< Last read produced usable values.
    bool         hasHumidity  = false;
    EnvChip      chip         = EnvChip::None;
    uint8_t      i2cAddress   = 0;
    SensorStatus status       = SensorStatus::Absent;
    uint32_t     timestampMs  = 0;      ///< millis() of the last good reading.
    uint32_t     errorCount   = 0;
};

// -----------------------------------------------------------------------------
// IMU (MPU6050) - raw sample in the DEVICE frame, after axis remapping
// -----------------------------------------------------------------------------

struct ImuSample {
    float ax = 0.0f;  ///< Acceleration, g. +X right, +Y up-screen, +Z out of face.
    float ay = 0.0f;
    float az = 0.0f;
    float gx = 0.0f;  ///< Angular rate, deg/s, right-handed about the same axes.
    float gy = 0.0f;
    float gz = 0.0f;
    float temperatureC = 0.0f;  ///< Die temperature. Not an air thermometer.

    bool         valid       = false;
    bool         calibrated  = false;
    uint8_t      i2cAddress  = 0;
    SensorStatus status      = SensorStatus::Absent;
    uint32_t     timestampMs = 0;
    uint32_t     errorCount  = 0;
};

// -----------------------------------------------------------------------------
// Fused attitude
// -----------------------------------------------------------------------------

/// How much the heading can be trusted right now.
enum class HeadingQuality : uint8_t {
    Unavailable = 0,  ///< No IMU, or never disciplined by GPS.
    Stale,            ///< Was good, but the user has been still too long.
    Coarse,           ///< Disciplined once; still converging.
    Good,             ///< Recently and repeatedly disciplined while moving.
};

const char* headingQualityName(HeadingQuality quality);

struct AttitudeData {
    float rollDeg  = 0.0f;   ///< -180..180, from accelerometer + gyro.
    float pitchDeg = 0.0f;   ///< -90..90, from accelerometer + gyro.

    /**
     * Relative yaw integrated from the gyro. Meaningless as an absolute
     * bearing: there is no magnetometer on this board.
     */
    float yawRelativeDeg = 0.0f;

    /**
     * Best estimate of true heading, 0..360. Only meaningful when
     * `quality` is Coarse or Good; it is produced by aligning the gyro yaw to
     * the GPS course while the user is actually moving.
     */
    float headingDeg = 0.0f;

    HeadingQuality quality = HeadingQuality::Unavailable;
    /// 0..255 confidence, used for the stored track point and the UI badge.
    uint8_t qualityScore = 0;

    /// Age of the last GPS discipline, milliseconds. UINT32_MAX if never.
    uint32_t headingAgeMs = UINT32_MAX;

    /// True when the accelerometer sees motion beyond the noise floor.
    bool moving = false;
    /// Magnitude of the total acceleration, g. ~1.0 when at rest.
    float accelMagnitudeG = 1.0f;

    bool     valid       = false;
    uint32_t timestampMs = 0;
};

// -----------------------------------------------------------------------------
// Battery (resistive divider on PIN_BATTERY_ADC) - see BatteryManager.h
// -----------------------------------------------------------------------------

struct BatteryData {
    float voltage = 0.0f;   ///< At the battery terminals, divider ratio applied.

    /// 0..100, or -1 when there is nothing trustworthy to show yet (just
    /// booted, monitoring disabled, or the divider looks unwired). Never a
    /// guessed number: -1 means the UI shows "--", not a plausible-looking
    /// percentage that happens to be invented.
    int8_t percent = -1;

    bool         valid       = false;
    SensorStatus status      = SensorStatus::Absent;
    uint32_t     timestampMs = 0;
    uint32_t     errorCount  = 0;
};

}  // namespace sensors
}  // namespace ts
