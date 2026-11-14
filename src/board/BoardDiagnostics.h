/**
 * @file BoardDiagnostics.h
 * @brief Boot-time hardware inventory and on-demand self-tests.
 *
 * Collected once during startup, before the tasks are created, and then shown
 * unchanged on the Diagnostics screen and over the USB console. Its purpose is
 * to answer, without a debugger, the question every bring-up starts with:
 * which parts of this board actually work?
 */

#pragma once

#include <cstddef>
#include <cstdint>

namespace ts {
namespace board {

constexpr uint8_t MAX_I2C_DEVICES = 8;

struct BootReport {
    // --- Silicon ---
    char     chipModel[16]   = {0};
    uint8_t  chipRevision    = 0;
    uint8_t  chipCores       = 0;
    uint32_t cpuFreqMhz      = 0;
    uint64_t efuseMac        = 0;
    char     sdkVersion[24]  = {0};

    // --- Memory ---
    uint32_t flashSizeBytes    = 0;
    uint32_t flashSpeedHz      = 0;
    uint32_t internalRamBytes  = 0;
    uint32_t freeHeapAtBoot    = 0;
    uint32_t psramSizeBytes    = 0;
    bool     psramPresent      = false;
    /// True when the module is an N16R8 but PSRAM did not come up, which
    /// almost always means board_build.arduino.memory_type is wrong.
    bool     psramExpectedButMissing = false;

    // --- Reset ---
    uint8_t resetReason       = 0;
    char    resetReasonName[24] = {0};
    bool    resetWasAbnormal  = false;   ///< Panic, watchdog or brownout.

    // --- Filesystem ---
    bool     fsMounted   = false;
    uint64_t fsTotalBytes = 0;
    uint64_t fsUsedBytes  = 0;

    // --- Firmware ---
    uint32_t sketchSizeBytes     = 0;
    uint32_t freeSketchSpaceBytes = 0;
    char     firmwareVersion[16] = {0};
    char     buildTimestamp[24]  = {0};

    // --- Peripherals ---
    uint8_t i2cAddresses[MAX_I2C_DEVICES] = {0};
    uint8_t i2cDeviceCount = 0;

    bool displayOk = false;
    bool envOk     = false;
    bool imuOk     = false;
    bool gpsOk     = false;
    bool buttonsOk = false;

    uint8_t envAddress = 0;
    uint8_t imuAddress = 0;
    char    envChipName[10] = {0};
};

class BoardDiagnostics {
public:
    /// The report, filled in progressively during boot.
    static BootReport& report();

    /// Read everything the SoC can tell us about itself. Call first.
    static void collectSiliconInfo();

    /// Scan the I2C bus and record the addresses found.
    static uint8_t scanI2C();

    /// Record the filesystem state after StorageManager::begin().
    static void collectFilesystemInfo();

    /// Print a full summary to the log. Called once at the end of boot.
    static void logSummary();

    /// Human-readable name for an esp_reset_reason_t value.
    static const char* resetReasonName(int reason);

    /**
     * @brief Read the SoC's internal temperature sensor.
     *
     * The ESP32-S3 sensor is uncalibrated and sits on the die, so it reads
     * far above ambient. Useful as a relative health signal, useless as a
     * thermometer - which is why the BME280 exists and why this value is
     * labelled "chip" everywhere it appears.
     *
     * @return false if the sensor is unavailable on this build.
     */
    static bool readChipTemperature(float& outCelsius);
};

}  // namespace board
}  // namespace ts
