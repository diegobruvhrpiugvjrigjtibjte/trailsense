#include "board/BoardDiagnostics.h"

#include <Arduino.h>
#include <esp_chip_info.h>
#include <esp_heap_caps.h>
#include <esp_system.h>

#include <cstdio>
#include <cstring>

#include "Config.h"
#include "board/BoardConfig.h"
#include "board/I2CBus.h"
#include "storage/StorageManager.h"
#include "utils/Logger.h"
#include "utils/MemoryUtils.h"

// The ESP32-S3 temperature sensor lives behind an ESP-IDF driver that is
// present in the Arduino core but not exposed through the Arduino API.
#if defined(CONFIG_IDF_TARGET_ESP32S3)
#include <driver/temp_sensor.h>
#define TS_HAS_TEMP_SENSOR 1
#else
#define TS_HAS_TEMP_SENSOR 0
#endif

namespace ts {
namespace board {
namespace {

constexpr const char* kTag = "BOARD";

BootReport g_report;
bool       g_tempSensorStarted = false;

}  // namespace

BootReport& BoardDiagnostics::report() {
    return g_report;
}

const char* BoardDiagnostics::resetReasonName(int reason) {
    switch (reason) {
        case ESP_RST_POWERON:  return "Accensione";
        case ESP_RST_EXT:      return "Reset esterno";
        case ESP_RST_SW:       return "Reset software";
        case ESP_RST_PANIC:    return "PANIC/eccezione";
        case ESP_RST_INT_WDT:  return "Watchdog interrupt";
        case ESP_RST_TASK_WDT: return "Watchdog task";
        case ESP_RST_WDT:      return "Watchdog";
        case ESP_RST_DEEPSLEEP: return "Uscita deep sleep";
        case ESP_RST_BROWNOUT: return "Brownout";
        case ESP_RST_SDIO:     return "Reset SDIO";
        case ESP_RST_UNKNOWN:
        default:               return "Sconosciuto";
    }
}

void BoardDiagnostics::collectSiliconInfo() {
    esp_chip_info_t info;
    esp_chip_info(&info);

    std::snprintf(g_report.chipModel, sizeof(g_report.chipModel), "%s",
                  ESP.getChipModel());
    g_report.chipRevision = static_cast<uint8_t>(info.revision);
    g_report.chipCores    = static_cast<uint8_t>(info.cores);
    g_report.cpuFreqMhz   = ESP.getCpuFreqMHz();
    g_report.efuseMac     = ESP.getEfuseMac();

    std::snprintf(g_report.sdkVersion, sizeof(g_report.sdkVersion), "%s",
                  ESP.getSdkVersion());

    g_report.flashSizeBytes   = static_cast<uint32_t>(ESP.getFlashChipSize());
    g_report.flashSpeedHz     = ESP.getFlashChipSpeed();
    g_report.internalRamBytes = heap_caps_get_total_size(MALLOC_CAP_INTERNAL);
    g_report.freeHeapAtBoot   = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);

    g_report.psramSizeBytes = static_cast<uint32_t>(ESP.getPsramSize());
    g_report.psramPresent   = (g_report.psramSizeBytes > 0);

    // This firmware targets the N16R8, which has 16 MB of flash and 8 MB of
    // PSRAM. Flash of that size with no PSRAM is the signature of a wrong
    // memory_type in platformio.ini rather than a hardware fault, so say so.
    g_report.psramExpectedButMissing =
        (!g_report.psramPresent) && (g_report.flashSizeBytes >= 8 * 1024 * 1024);

    const int reason = static_cast<int>(esp_reset_reason());
    g_report.resetReason = static_cast<uint8_t>(reason);
    std::snprintf(g_report.resetReasonName, sizeof(g_report.resetReasonName), "%s",
                  resetReasonName(reason));
    g_report.resetWasAbnormal = (reason == ESP_RST_PANIC || reason == ESP_RST_INT_WDT ||
                                 reason == ESP_RST_TASK_WDT || reason == ESP_RST_WDT ||
                                 reason == ESP_RST_BROWNOUT);

    g_report.sketchSizeBytes      = static_cast<uint32_t>(ESP.getSketchSize());
    g_report.freeSketchSpaceBytes = static_cast<uint32_t>(ESP.getFreeSketchSpace());

    std::snprintf(g_report.firmwareVersion, sizeof(g_report.firmwareVersion), "%s",
                  config::FIRMWARE_VERSION);
    std::snprintf(g_report.buildTimestamp, sizeof(g_report.buildTimestamp), "%s %s",
                  __DATE__, __TIME__);
}

uint8_t BoardDiagnostics::scanI2C() {
    g_report.i2cDeviceCount =
        hw::I2CBus::instance().scan(g_report.i2cAddresses, MAX_I2C_DEVICES);
    return g_report.i2cDeviceCount;
}

void BoardDiagnostics::collectFilesystemInfo() {
    auto& sm = storage::StorageManager::instance();
    g_report.fsMounted    = sm.isMounted();
    g_report.fsTotalBytes = sm.totalBytes();
    g_report.fsUsedBytes  = sm.usedBytes();
}

bool BoardDiagnostics::readChipTemperature(float& outCelsius) {
#if TS_HAS_TEMP_SENSOR
    if (!g_tempSensorStarted) {
        temp_sensor_config_t cfg = TSENS_CONFIG_DEFAULT();
        if (temp_sensor_set_config(cfg) != ESP_OK) {
            return false;
        }
        if (temp_sensor_start() != ESP_OK) {
            return false;
        }
        g_tempSensorStarted = true;
    }
    float value = 0.0f;
    if (temp_sensor_read_celsius(&value) != ESP_OK) {
        return false;
    }
    outCelsius = value;
    return true;
#else
    (void)outCelsius;
    return false;
#endif
}

void BoardDiagnostics::logSummary() {
    const BootReport& r = g_report;

    TS_LOGI(kTag, "==================================================");
    TS_LOGI(kTag, "%s v%s  (build %s)", config::FIRMWARE_NAME, r.firmwareVersion,
            r.buildTimestamp);
    TS_LOGI(kTag, "--------------------------------------------------");
    TS_LOGI(kTag, "SoC     : %s rev%u, %u core(s) @ %lu MHz", r.chipModel,
            r.chipRevision, r.chipCores, static_cast<unsigned long>(r.cpuFreqMhz));
    TS_LOGI(kTag, "SDK     : %s", r.sdkVersion);
    TS_LOGI(kTag, "MAC     : %04X%08X",
            static_cast<uint16_t>(r.efuseMac >> 32),
            static_cast<uint32_t>(r.efuseMac));
    TS_LOGI(kTag, "Flash   : %lu MB @ %lu MHz",
            static_cast<unsigned long>(r.flashSizeBytes / (1024 * 1024)),
            static_cast<unsigned long>(r.flashSpeedHz / 1000000));
    TS_LOGI(kTag, "SRAM    : %lu KB total, %lu KB free at boot",
            static_cast<unsigned long>(r.internalRamBytes / 1024),
            static_cast<unsigned long>(r.freeHeapAtBoot / 1024));

    if (r.psramPresent) {
        TS_LOGI(kTag, "PSRAM   : %lu MB OK",
                static_cast<unsigned long>(r.psramSizeBytes / (1024 * 1024)));
    } else if (r.psramExpectedButMissing) {
        TS_LOGE(kTag, "PSRAM   : NOT DETECTED - check that platformio.ini sets");
        TS_LOGE(kTag, "          board_build.arduino.memory_type = qio_opi");
        TS_LOGE(kTag, "          Running in reduced mode.");
    } else {
        TS_LOGW(kTag, "PSRAM   : absent, running in reduced mode");
    }

    TS_LOGI(kTag, "Firmware: %lu KB used, %lu KB free in the OTA slot",
            static_cast<unsigned long>(r.sketchSizeBytes / 1024),
            static_cast<unsigned long>(r.freeSketchSpaceBytes / 1024));

    if (r.resetWasAbnormal) {
        TS_LOGW(kTag, "Reset   : %s  <-- previous run ended badly",
                r.resetReasonName);
    } else {
        TS_LOGI(kTag, "Reset   : %s", r.resetReasonName);
    }

    if (r.fsMounted) {
        TS_LOGI(kTag, "LittleFS: %lu KB used of %lu KB",
                static_cast<unsigned long>(r.fsUsedBytes / 1024),
                static_cast<unsigned long>(r.fsTotalBytes / 1024));
    } else {
        TS_LOGE(kTag, "LittleFS: NOT MOUNTED - tracks and settings unavailable");
    }

    if (r.i2cDeviceCount == 0) {
        TS_LOGE(kTag, "I2C     : no devices on SDA=%d SCL=%d", PIN_I2C_SDA, PIN_I2C_SCL);
    } else {
        char list[48] = {0};
        size_t used = 0;
        for (uint8_t i = 0; i < r.i2cDeviceCount && i < MAX_I2C_DEVICES; ++i) {
            const int n = std::snprintf(list + used, sizeof(list) - used, "0x%02X ",
                                        r.i2cAddresses[i]);
            if (n <= 0 || static_cast<size_t>(n) >= sizeof(list) - used) {
                break;
            }
            used += static_cast<size_t>(n);
        }
        TS_LOGI(kTag, "I2C     : %u device(s): %s", r.i2cDeviceCount, list);
    }

    TS_LOGI(kTag, "--------------------------------------------------");
    TS_LOGI(kTag, "Display : %s", r.displayOk ? "OK" : "FAULT");
    if (r.envOk) {
        TS_LOGI(kTag, "Env     : %s at 0x%02X", r.envChipName, r.envAddress);
    } else {
        TS_LOGW(kTag, "Env     : ABSENT - temperature/pressure unavailable");
    }
    if (r.imuOk) {
        TS_LOGI(kTag, "IMU     : MPU6050 at 0x%02X", r.imuAddress);
    } else {
        TS_LOGW(kTag, "IMU     : ABSENT - heading falls back to GPS course");
    }
    TS_LOGI(kTag, "GPS     : %s", r.gpsOk ? "UART open" : "FAULT");
    TS_LOGI(kTag, "Buttons : %s", r.buttonsOk ? "OK" : "FAULT");
#if TS_ENABLE_BATTERY_MONITOR
    TS_LOGI(kTag, "Battery : monitor enabled");
#else
    TS_LOGI(kTag, "Battery : no measuring circuit - level not reported");
#endif
    TS_LOGI(kTag, "==================================================");
}

}  // namespace board
}  // namespace ts
