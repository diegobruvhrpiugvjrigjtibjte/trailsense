/**
 * @file SystemState.h
 * @brief The single place where producer tasks publish and consumers read.
 *
 * ---------------------------------------------------------------------------
 *  WHY A CENTRAL STORE
 * ---------------------------------------------------------------------------
 *  Nine tasks produce or consume data. Letting the UI reach into the GPS
 *  manager while the GPS task is halfway through updating it would give torn
 *  reads: a latitude from one fix paired with a longitude from the next.
 *
 *  So every producer publishes a complete value type under a mutex, and every
 *  consumer takes a copy. The mutex is held only for the duration of a struct
 *  copy - a few microseconds - never while rendering or while touching a
 *  peripheral. That bounds priority inversion to something negligible and
 *  makes deadlock structurally impossible: no code path takes a second lock
 *  while holding this one.
 *
 *  Consumers work on their copy for as long as they like. The copy is a
 *  consistent instant, which is exactly what a screen needs.
 */

#pragma once

#include <cstdint>

#include "gps/GPSFix.h"
#include "navigation/NavigationTypes.h"
#include "sensors/SensorSnapshot.h"
#include "utils/MemoryUtils.h"
#include "wifi/WiFiTypes.h"

namespace ts {
namespace core {

/// Per-task health, sampled by the system monitor.
struct TaskHealth {
    char     name[12]      = {0};
    uint32_t stackFreeBytes = 0;
    uint32_t stackSizeBytes = 0;
    bool     alive          = false;
};

constexpr uint8_t MAX_TRACKED_TASKS = 11;

/// Everything the diagnostics screen shows about the running system.
struct SystemHealth {
    mem::MemoryStats memory{};

    uint32_t uptimeSeconds = 0;
    uint32_t cpuFreqMhz    = 0;
    float    fps           = 0.0f;
    uint32_t framePresentMicros = 0;

    TaskHealth tasks[MAX_TRACKED_TASKS]{};
    uint8_t    taskCount = 0;

    uint32_t i2cErrors      = 0;
    uint32_t storageErrors  = 0;
    uint32_t inputDropped   = 0;
    uint8_t  storageUsedPct = 0;
    uint64_t storageFreeBytes = 0;

    /// Internal die temperature. The ESP32-S3 sensor is uncalibrated and reads
    /// well above ambient; it is shown as a relative health indicator only,
    /// never as an air temperature.
    float    chipTemperatureC = 0.0f;
    bool     chipTemperatureValid = false;
};

/**
 * @brief Thread-safe store of the latest snapshot from every producer.
 *
 * All getters return by value. All setters copy in. Both take the mutex.
 */
class SystemState {
public:
    static SystemState& instance();

    bool begin();

    // --- Environment --------------------------------------------------------
    void                     publishEnvironment(const sensors::EnvironmentData& data);
    sensors::EnvironmentData environment() const;

    // --- IMU ----------------------------------------------------------------
    void               publishImu(const sensors::ImuSample& sample);
    sensors::ImuSample imu() const;

    void                  publishAttitude(const sensors::AttitudeData& attitude);
    sensors::AttitudeData attitude() const;

    // --- GPS ----------------------------------------------------------------
    void        publishGps(const gps::GPSFix& fix);
    gps::GPSFix gpsFix() const;

    void          publishGpsStats(const gps::GPSStats& stats);
    gps::GPSStats gpsStats() const;

    // --- Recording ----------------------------------------------------------
    void                 publishRecording(const nav::RecordingStatus& status);
    nav::RecordingStatus recording() const;

    // --- Navigation ---------------------------------------------------------
    void                  publishNavigation(const nav::NavigationStatus& status);
    nav::NavigationStatus navigation() const;

    // --- WiFi ---------------------------------------------------------------
    void            publishWiFi(const net::WiFiStatus& status);
    net::WiFiStatus wifi() const;

    // --- Battery --------------------------------------------------------------
    void                  publishBattery(const sensors::BatteryData& data);
    sensors::BatteryData battery() const;

    // --- System health ------------------------------------------------------
    void         publishHealth(const SystemHealth& health);
    SystemHealth health() const;

    // --- Degraded-mode flags ------------------------------------------------
    // Set once at boot from BoardDiagnostics and never changed afterwards, so
    // these need no locking and can be read from anywhere including an ISR.
    struct Capabilities {
        bool display  = false;
        bool storage  = false;
        bool psram    = false;
        bool envSensor = false;
        bool imu      = false;
        bool gps      = false;
        bool wifi     = false;
        bool battery  = false;   ///< Always false without a measuring circuit.
    };

    void               setCapabilities(const Capabilities& caps);
    const Capabilities& capabilities() const { return capabilities_; }

    /**
     * @brief Mutable access, for the boot sequence only.
     *
     * AppController fills these in step by step as each subsystem reports.
     * Exists so that code does not have to const_cast its way in, which would
     * hide the fact that this is a deliberate single-threaded boot-time write.
     */
    Capabilities& mutableCapabilities() { return capabilities_; }

private:
    SystemState() = default;

    bool lock() const;
    void unlock() const;

    void* mutex_ = nullptr;   ///< SemaphoreHandle_t, kept opaque here.

    sensors::EnvironmentData environment_{};
    sensors::ImuSample       imu_{};
    sensors::AttitudeData    attitude_{};
    gps::GPSFix              gpsFix_{};
    gps::GPSStats            gpsStats_{};
    nav::RecordingStatus     recording_{};
    nav::NavigationStatus    navigation_{};
    net::WiFiStatus          wifi_{};
    sensors::BatteryData     battery_{};
    SystemHealth             health_{};

    Capabilities capabilities_{};
};

}  // namespace core
}  // namespace ts
