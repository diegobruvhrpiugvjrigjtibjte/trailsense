#include "sensors/MPU6050Manager.h"

#include <Arduino.h>
#include <Preferences.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

#include <cmath>

#include "Config.h"
#include "board/BoardConfig.h"
#include "board/I2CBus.h"
#include "utils/Logger.h"
#include "utils/MathUtils.h"

namespace ts {
namespace sensors {
namespace {

constexpr const char* kTag = "IMU";

// --- Register map -----------------------------------------------------------
constexpr uint8_t REG_SMPLRT_DIV   = 0x19;
constexpr uint8_t REG_CONFIG       = 0x1A;
constexpr uint8_t REG_GYRO_CONFIG  = 0x1B;
constexpr uint8_t REG_ACCEL_CONFIG = 0x1C;
constexpr uint8_t REG_INT_PIN_CFG  = 0x37;
constexpr uint8_t REG_INT_ENABLE   = 0x38;
constexpr uint8_t REG_INT_STATUS   = 0x3A;
constexpr uint8_t REG_ACCEL_XOUT_H = 0x3B;
constexpr uint8_t REG_PWR_MGMT_1   = 0x6B;
constexpr uint8_t REG_WHO_AM_I     = 0x75;

constexpr uint8_t PWR_DEVICE_RESET = 0x80;
constexpr uint8_t PWR_SLEEP        = 0x40;
/// Clock source 1: the X-axis gyro PLL. More stable than the internal
/// oscillator, and recommended by the datasheet over CLKSEL 0.
constexpr uint8_t PWR_CLKSEL_PLL_X = 0x01;

constexpr uint8_t INT_PIN_ACTIVE_LOW   = 0x80;
constexpr uint8_t INT_PIN_OPEN_DRAIN   = 0x40;
constexpr uint8_t INT_PIN_LATCH        = 0x20;
constexpr uint8_t INT_PIN_ANY_RD_CLEAR = 0x10;
constexpr uint8_t INT_ENABLE_DATA_RDY  = 0x01;

/// Accelerometer LSB per g, indexed by AFS_SEL.
constexpr float kAccelScale[4] = {16384.0f, 8192.0f, 4096.0f, 2048.0f};
/// Gyroscope LSB per deg/s, indexed by FS_SEL.
constexpr float kGyroScale[4] = {131.0f, 65.5f, 32.8f, 16.4f};

/// Samples the device must be still for before bias averaging begins.
constexpr uint16_t kSettleSamples = 50;   ///< 0.5 s at 100 Hz
/// Give up if calibration has not completed within this window.
constexpr uint32_t kCalTimeoutMs = 30000;

// --- Data-ready interrupt ---------------------------------------------------
// The ISR does one thing: give a binary semaphore. Everything else happens in
// the IMU task, so nothing that could block ever runs in interrupt context.
SemaphoreHandle_t g_dataReadySem = nullptr;

void IRAM_ATTR onDataReadyIsr() {
    BaseType_t higherPriorityTaskWoken = pdFALSE;
    if (g_dataReadySem != nullptr) {
        xSemaphoreGiveFromISR(g_dataReadySem, &higherPriorityTaskWoken);
    }
    if (higherPriorityTaskWoken == pdTRUE) {
        portYIELD_FROM_ISR();
    }
}

}  // namespace

// -----------------------------------------------------------------------------
// AxisMap
// -----------------------------------------------------------------------------

bool AxisMap::isValid() const {
    const int8_t sources[3] = {xSource, ySource, zSource};
    const int8_t signs[3]   = {xSign, ySign, zSign};

    bool seen[3] = {false, false, false};
    for (int i = 0; i < 3; ++i) {
        if (sources[i] < 0 || sources[i] > 2) {
            return false;
        }
        if (seen[sources[i]]) {
            return false;   // duplicate source: not a permutation
        }
        seen[sources[i]] = true;
        if (signs[i] != 1 && signs[i] != -1) {
            return false;
        }
    }
    return true;
}

AxisMap axisPresetToMap(AxisPreset preset) {
    AxisMap m;
    switch (preset) {
        case AxisPreset::RotateZ90:
            m = AxisMap{1, 1, 0, -1, 2, 1};
            break;
        case AxisPreset::RotateZ180:
            m = AxisMap{0, -1, 1, -1, 2, 1};
            break;
        case AxisPreset::RotateZ270:
            m = AxisMap{1, -1, 0, 1, 2, 1};
            break;
        case AxisPreset::FlipXIdentity:
            m = AxisMap{0, 1, 1, -1, 2, -1};
            break;
        case AxisPreset::FlipXRotateZ90:
            m = AxisMap{1, 1, 0, 1, 2, -1};
            break;
        case AxisPreset::FlipXRotateZ180:
            m = AxisMap{0, -1, 1, 1, 2, -1};
            break;
        case AxisPreset::FlipXRotateZ270:
            m = AxisMap{1, -1, 0, -1, 2, -1};
            break;
        case AxisPreset::Identity:
        default:
            m = AxisMap{0, 1, 1, 1, 2, 1};
            break;
    }
    return m;
}

const char* axisPresetName(AxisPreset preset) {
    switch (preset) {
        case AxisPreset::RotateZ90:       return "Ruotato 90";
        case AxisPreset::RotateZ180:      return "Ruotato 180";
        case AxisPreset::RotateZ270:      return "Ruotato 270";
        case AxisPreset::FlipXIdentity:   return "Capovolto 0";
        case AxisPreset::FlipXRotateZ90:  return "Capovolto 90";
        case AxisPreset::FlipXRotateZ180: return "Capovolto 180";
        case AxisPreset::FlipXRotateZ270: return "Capovolto 270";
        case AxisPreset::Identity:
        default:                          return "Standard";
    }
}

MPU6050Manager& MPU6050Manager::instance() {
    static MPU6050Manager inst;
    return inst;
}

// -----------------------------------------------------------------------------
// Bring-up
// -----------------------------------------------------------------------------

bool MPU6050Manager::probeAddress(uint8_t address) {
    auto& bus = hw::I2CBus::instance();
    if (!bus.probe(address)) {
        return false;
    }
    uint8_t who = 0;
    if (bus.readRegister(address, REG_WHO_AM_I, who) != hw::I2CResult::Ok) {
        return false;
    }
    // WHO_AM_I returns the address with bit 0 masked out, so both 0x68 and
    // 0x69 report 0x68. Some MPU6500/9250 clones answer 0x70/0x71/0x73.
    if (who != config::MPU_WHOAMI_EXPECTED && who != 0x70 && who != 0x71 &&
        who != 0x73 && who != 0x68) {
        TS_LOGW(kTag, "unexpected WHO_AM_I 0x%02X at 0x%02X", who, address);
        return false;
    }
    address_ = address;
    return true;
}

bool MPU6050Manager::begin() {
    detected_ = false;
    address_  = 0;
    status_   = SensorStatus::Absent;
    sample_   = ImuSample{};

    if (!probeAddress(config::MPU_ADDR_PRIMARY) &&
        !probeAddress(config::MPU_ADDR_SECONDARY)) {
        TS_LOGW(kTag, "no MPU6050 at 0x%02X or 0x%02X",
                config::MPU_ADDR_PRIMARY, config::MPU_ADDR_SECONDARY);
        return false;
    }

    if (!reset()) {
        status_ = SensorStatus::Fault;
        return false;
    }

    detected_          = true;
    status_            = SensorStatus::Ok;
    sample_.i2cAddress = address_;
    sample_.status     = status_;

    configureInterrupt();

    TS_LOGI(kTag, "MPU6050 at 0x%02X, accel +/-%dg gyro +/-%ddps, INT %s",
            address_,
            static_cast<int>(2 << config::MPU_ACCEL_FS_SEL),
            static_cast<int>(250 << config::MPU_GYRO_FS_SEL),
            interruptAttached_ ? "on" : "polling");
    return true;
}

bool MPU6050Manager::reset() {
    auto& bus = hw::I2CBus::instance();

    if (bus.writeRegister(address_, REG_PWR_MGMT_1, PWR_DEVICE_RESET) !=
        hw::I2CResult::Ok) {
        return false;
    }
    vTaskDelay(pdMS_TO_TICKS(100));   // datasheet: 100 ms after a device reset

    if (!configure()) {
        return false;
    }

    consecutiveErrors_ = 0;
    return true;
}

bool MPU6050Manager::configure() {
    auto& bus = hw::I2CBus::instance();

    // Wake from sleep and select the gyro PLL as clock source.
    if (bus.writeRegister(address_, REG_PWR_MGMT_1, PWR_CLKSEL_PLL_X) !=
        hw::I2CResult::Ok) {
        return false;
    }
    vTaskDelay(pdMS_TO_TICKS(10));

    const uint8_t gyroFs  = math::clamp<uint8_t>(config::MPU_GYRO_FS_SEL, 0, 3);
    const uint8_t accelFs = math::clamp<uint8_t>(config::MPU_ACCEL_FS_SEL, 0, 3);
    const uint8_t dlpf    = math::clamp<uint8_t>(config::MPU_DLPF_CFG, 0, 6);

    gyroScale_  = kGyroScale[gyroFs];
    accelScale_ = kAccelScale[accelFs];

    // DLPF first: it changes the internal sample rate that SMPLRT_DIV divides,
    // so writing it after the divider would silently change the output rate.
    if (bus.writeRegister(address_, REG_CONFIG, dlpf) != hw::I2CResult::Ok) {
        return false;
    }
    if (bus.writeRegister(address_, REG_SMPLRT_DIV, config::MPU_SAMPLE_DIV) !=
        hw::I2CResult::Ok) {
        return false;
    }
    if (bus.writeRegister(address_, REG_GYRO_CONFIG,
                          static_cast<uint8_t>(gyroFs << 3)) != hw::I2CResult::Ok) {
        return false;
    }
    if (bus.writeRegister(address_, REG_ACCEL_CONFIG,
                          static_cast<uint8_t>(accelFs << 3)) != hw::I2CResult::Ok) {
        return false;
    }

    // Verify one register actually stuck. A module on a marginal supply will
    // ACK writes and then forget them; better to fail loudly at boot.
    uint8_t verify = 0;
    if (bus.readRegister(address_, REG_GYRO_CONFIG, verify) != hw::I2CResult::Ok ||
        verify != static_cast<uint8_t>(gyroFs << 3)) {
        TS_LOGE(kTag, "gyro config readback 0x%02X", verify);
        return false;
    }
    return true;
}

bool MPU6050Manager::configureInterrupt() {
    interruptAttached_ = false;
    if (!board::MPU_INT_CONNECTED || board::PIN_MPU_INT < 0) {
        return false;
    }

    auto& bus = hw::I2CBus::instance();

    // Active low, open drain, latched until any register read clears it.
    // Open drain plus the internal pull-up means an unwired or removed module
    // simply leaves the line idle high instead of floating and firing noise.
    const uint8_t pinCfg = INT_PIN_ACTIVE_LOW | INT_PIN_OPEN_DRAIN |
                           INT_PIN_LATCH | INT_PIN_ANY_RD_CLEAR;
    if (bus.writeRegister(address_, REG_INT_PIN_CFG, pinCfg) != hw::I2CResult::Ok) {
        return false;
    }
    if (bus.writeRegister(address_, REG_INT_ENABLE, INT_ENABLE_DATA_RDY) !=
        hw::I2CResult::Ok) {
        return false;
    }

    if (g_dataReadySem == nullptr) {
        g_dataReadySem = xSemaphoreCreateBinary();
        if (g_dataReadySem == nullptr) {
            return false;
        }
    }

    pinMode(board::PIN_MPU_INT, INPUT_PULLUP);
    attachInterrupt(digitalPinToInterrupt(board::PIN_MPU_INT), onDataReadyIsr, FALLING);
    interruptAttached_ = true;
    return true;
}

bool MPU6050Manager::waitForDataReady(uint32_t timeoutMs) {
    if (!interruptAttached_ || g_dataReadySem == nullptr) {
        return false;
    }
    return xSemaphoreTake(g_dataReadySem, pdMS_TO_TICKS(timeoutMs)) == pdTRUE;
}

// -----------------------------------------------------------------------------
// Reading
// -----------------------------------------------------------------------------

bool MPU6050Manager::readBurst(int16_t raw[7]) {
    uint8_t buf[14];
    // Single burst: accel XYZ, temperature, gyro XYZ. Reading them separately
    // would mix samples from two different conversion cycles.
    if (hw::I2CBus::instance().readRegisters(address_, REG_ACCEL_XOUT_H, buf,
                                             sizeof(buf)) != hw::I2CResult::Ok) {
        return false;
    }
    for (int i = 0; i < 7; ++i) {
        raw[i] = static_cast<int16_t>((static_cast<uint16_t>(buf[i * 2]) << 8) |
                                      buf[i * 2 + 1]);
    }
    return true;
}

void MPU6050Manager::applyAxisMap(const float in[3], float out[3]) const {
    out[0] = in[axisMap_.xSource] * static_cast<float>(axisMap_.xSign);
    out[1] = in[axisMap_.ySource] * static_cast<float>(axisMap_.ySign);
    out[2] = in[axisMap_.zSource] * static_cast<float>(axisMap_.zSign);
}

bool MPU6050Manager::read() {
    if (!detected_) {
        return false;
    }

    applyPendingRequests();

    int16_t raw[7];
    if (!readBurst(raw)) {
        noteError();
        sample_.valid  = false;
        sample_.status = status_;
        return false;
    }

    // An all-zero or all-0xFFFF burst means the module has lost power or the
    // bus is floating; either way it is not a real measurement.
    bool allSame = true;
    for (int i = 1; i < 7; ++i) {
        if (raw[i] != raw[0]) {
            allSame = false;
            break;
        }
    }
    if (allSame && (raw[0] == 0 || raw[0] == -1)) {
        noteError();
        sample_.valid = false;
        return false;
    }

    const float accelSensor[3] = {
        static_cast<float>(raw[0]) / accelScale_,
        static_cast<float>(raw[1]) / accelScale_,
        static_cast<float>(raw[2]) / accelScale_,
    };
    const float gyroSensor[3] = {
        static_cast<float>(raw[4]) / gyroScale_,
        static_cast<float>(raw[5]) / gyroScale_,
        static_cast<float>(raw[6]) / gyroScale_,
    };

    float accel[3];
    float gyro[3];
    applyAxisMap(accelSensor, accel);
    applyAxisMap(gyroSensor, gyro);

    // Feed the calibration state machine with the mapped, un-biased values.
    updateCalibration(accel, gyro);

    sample_.ax = accel[0] - accelBias_[0];
    sample_.ay = accel[1] - accelBias_[1];
    sample_.az = accel[2] - accelBias_[2];
    sample_.gx = gyro[0] - gyroBias_[0];
    sample_.gy = gyro[1] - gyroBias_[1];
    sample_.gz = gyro[2] - gyroBias_[2];

    // Datasheet transfer function for the die temperature sensor.
    sample_.temperatureC = static_cast<float>(raw[3]) / 340.0f + 36.53f;

    sample_.valid       = true;
    sample_.calibrated  = calibrated_;
    sample_.i2cAddress  = address_;
    sample_.timestampMs = millis();
    sample_.errorCount  = errorCount_;

    noteSuccess();
    sample_.status = status_;
    return true;
}

// -----------------------------------------------------------------------------
// Calibration
// -----------------------------------------------------------------------------

void MPU6050Manager::setAxisMap(const AxisMap& map) {
    if (!map.isValid()) {
        TS_LOGW(kTag, "rejected invalid axis map");
        return;
    }
    // Queued for the IMU task to apply - see applyPendingRequests(). Leaves
    // preset_ untouched, matching the previous behaviour: a hand-set map
    // does not correspond to any particular preset.
    requestedAxisMap_     = map;
    axisChangeRequested_  = true;
}

void MPU6050Manager::setAxisPreset(AxisPreset preset) {
    if (preset >= AxisPreset::Count) {
        return;
    }
    requestedAxisMap_    = axisPresetToMap(preset);
    requestedPreset_     = preset;
    axisChangeRequested_ = true;
    presetAlsoRequested_ = true;
}

bool MPU6050Manager::startCalibration(bool includeAccel) {
    // detected_ is only ever set once, in begin(); read() itself bails out
    // before applyPendingRequests() whenever it is false, so nothing on the
    // IMU task ever touches calPhase_/calError_ in that case either - this
    // one branch is safe to write directly rather than queue.
    if (!detected_) {
        calPhase_ = CalPhase::Failed;
        calError_ = CalError::NotDetected;
        return false;
    }

    calStartIncludeAccel_ = includeAccel;
    calStartRequested_    = true;
    TS_LOGI(kTag, "calibration requested (accel %s)", includeAccel ? "yes" : "no");
    return true;
}

void MPU6050Manager::abortCalibration() {
    calAbortRequested_ = true;
}

uint8_t MPU6050Manager::calibrationProgress() const {
    switch (calPhase_) {
        case CalPhase::Settling:
            return static_cast<uint8_t>(
                (static_cast<uint32_t>(calSettleCount_) * 10U) / kSettleSamples);
        case CalPhase::Sampling: {
            const uint32_t pct = 10U + (static_cast<uint32_t>(calSampleCount_) * 90U) /
                                           config::MPU_CALIB_SAMPLES;
            return static_cast<uint8_t>(math::minOf<uint32_t>(pct, 100U));
        }
        case CalPhase::Done:
            return 100;
        default:
            return 0;
    }
}

void MPU6050Manager::updateCalibration(const float accel[3], const float gyro[3]) {
    if (calPhase_ != CalPhase::Settling && calPhase_ != CalPhase::Sampling) {
        return;
    }

    if (millis() - calStartMs_ > kCalTimeoutMs) {
        calPhase_ = CalPhase::Failed;
        calError_ = CalError::Timeout;
        status_   = SensorStatus::Ok;
        TS_LOGW(kTag, "calibration timed out");
        return;
    }

    // Motion gate. Calibrating while the device moves would fold the movement
    // into the bias, which is exactly the failure that makes a gyro drift.
    const float accelMag = std::sqrt(accel[0] * accel[0] + accel[1] * accel[1] +
                                     accel[2] * accel[2]);
    const bool rotating = std::fabs(gyro[0]) > config::MPU_CALIB_MAX_GYRO_DPS ||
                          std::fabs(gyro[1]) > config::MPU_CALIB_MAX_GYRO_DPS ||
                          std::fabs(gyro[2]) > config::MPU_CALIB_MAX_GYRO_DPS;
    const bool shaken = std::fabs(accelMag - 1.0f) > config::MPU_CALIB_MAX_ACC_DEV_G;

    if (rotating || shaken) {
        if (calPhase_ == CalPhase::Sampling) {
            // Disturbed mid-average: throw the partial result away and settle
            // again rather than keeping a contaminated bias.
            TS_LOGD(kTag, "movement during calibration, restarting");
            calPhase_       = CalPhase::Settling;
            calSampleCount_ = 0;
            for (int i = 0; i < 3; ++i) {
                calGyroSum_[i]  = 0.0;
                calAccelSum_[i] = 0.0;
            }
        }
        calSettleCount_ = 0;
        return;
    }

    if (calPhase_ == CalPhase::Settling) {
        ++calSettleCount_;
        if (calSettleCount_ >= kSettleSamples) {
            calPhase_ = CalPhase::Sampling;
        }
        return;
    }

    for (int i = 0; i < 3; ++i) {
        calGyroSum_[i]  += gyro[i];
        calAccelSum_[i] += accel[i];
    }
    ++calSampleCount_;

    if (calSampleCount_ < config::MPU_CALIB_SAMPLES) {
        return;
    }

    const double n = static_cast<double>(calSampleCount_);
    for (int i = 0; i < 3; ++i) {
        gyroBias_[i] = static_cast<float>(calGyroSum_[i] / n);
    }

    if (calIncludeAccel_) {
        // The device is flat and face up, so the expected reading in the device
        // frame is (0, 0, +1 g). Whatever else is measured is the bias.
        // Note this cannot correct scale-factor error, only offset - a full
        // six-position calibration would, and is deliberately out of scope.
        accelBias_[0] = static_cast<float>(calAccelSum_[0] / n);
        accelBias_[1] = static_cast<float>(calAccelSum_[1] / n);
        accelBias_[2] = static_cast<float>(calAccelSum_[2] / n) - 1.0f;
    }

    calibrated_ = true;
    calPhase_   = CalPhase::Done;
    calError_   = CalError::None;
    status_     = SensorStatus::Ok;

    TS_LOGI(kTag, "calibrated: gyro bias %.3f %.3f %.3f dps",
            gyroBias_[0], gyroBias_[1], gyroBias_[2]);
    saveCalibration();
}

void MPU6050Manager::gyroBias(float& x, float& y, float& z) const {
    x = gyroBias_[0];
    y = gyroBias_[1];
    z = gyroBias_[2];
}

void MPU6050Manager::accelBias(float& x, float& y, float& z) const {
    x = accelBias_[0];
    y = accelBias_[1];
    z = accelBias_[2];
}

bool MPU6050Manager::saveCalibration() {
    Preferences prefs;
    if (!prefs.begin(config::NVS_NAMESPACE_CAL, false)) {
        TS_LOGE(kTag, "NVS open failed");
        return false;
    }
    prefs.putBytes("gyroBias", gyroBias_, sizeof(gyroBias_));
    prefs.putBytes("accBias", accelBias_, sizeof(accelBias_));
    prefs.putBytes("axisMap", &axisMap_, sizeof(axisMap_));
    prefs.putUChar("preset", static_cast<uint8_t>(preset_));
    prefs.putBool("calibrated", calibrated_);
    prefs.end();
    TS_LOGI(kTag, "calibration saved to NVS");
    return true;
}

bool MPU6050Manager::loadCalibration() {
    Preferences prefs;
    if (!prefs.begin(config::NVS_NAMESPACE_CAL, true)) {
        return false;
    }

    bool ok = false;
    if (prefs.getBytesLength("gyroBias") == sizeof(gyroBias_)) {
        prefs.getBytes("gyroBias", gyroBias_, sizeof(gyroBias_));
        ok = true;
    }
    if (prefs.getBytesLength("accBias") == sizeof(accelBias_)) {
        prefs.getBytes("accBias", accelBias_, sizeof(accelBias_));
    }
    if (prefs.getBytesLength("axisMap") == sizeof(axisMap_)) {
        AxisMap stored;
        prefs.getBytes("axisMap", &stored, sizeof(stored));
        // Validate before trusting: a corrupted NVS blob could otherwise index
        // out of bounds in applyAxisMap().
        if (stored.isValid()) {
            axisMap_ = stored;
        } else {
            TS_LOGW(kTag, "stored axis map invalid, using identity");
        }
    }
    const uint8_t preset = prefs.getUChar("preset", 0);
    if (preset < static_cast<uint8_t>(AxisPreset::Count)) {
        preset_ = static_cast<AxisPreset>(preset);
    }
    calibrated_ = prefs.getBool("calibrated", false) && ok;
    prefs.end();

    if (calibrated_) {
        TS_LOGI(kTag, "calibration restored: gyro bias %.3f %.3f %.3f dps",
                gyroBias_[0], gyroBias_[1], gyroBias_[2]);
    }
    return calibrated_;
}

void MPU6050Manager::clearCalibration() {
    calClearRequested_ = true;
}

void MPU6050Manager::applyPendingRequests() {
    if (axisChangeRequested_) {
        axisChangeRequested_ = false;
        axisMap_ = requestedAxisMap_;   // already validated by the setter
        if (presetAlsoRequested_) {
            presetAlsoRequested_ = false;
            preset_ = requestedPreset_;
        }
    }

    if (calAbortRequested_) {
        calAbortRequested_ = false;
        if (calPhase_ != CalPhase::Idle) {
            calPhase_ = CalPhase::Idle;
            calError_ = CalError::None;
            status_   = SensorStatus::Ok;   // detected_ is true; read() already checked
            TS_LOGI(kTag, "calibration aborted");
        }
    }

    if (calClearRequested_) {
        calClearRequested_ = false;
        for (int i = 0; i < 3; ++i) {
            gyroBias_[i]  = 0.0f;
            accelBias_[i] = 0.0f;
        }
        calibrated_ = false;
        calPhase_   = CalPhase::Idle;

        Preferences prefs;
        if (prefs.begin(config::NVS_NAMESPACE_CAL, false)) {
            prefs.clear();
            prefs.end();
        }
        TS_LOGI(kTag, "calibration cleared");
    }

    if (calStartRequested_) {
        calStartRequested_ = false;
        calIncludeAccel_   = calStartIncludeAccel_;
        calPhase_          = CalPhase::Settling;
        calError_          = CalError::None;
        calSampleCount_    = 0;
        calSettleCount_    = 0;
        calStartMs_        = millis();
        for (int i = 0; i < 3; ++i) {
            calGyroSum_[i]  = 0.0;
            calAccelSum_[i] = 0.0;
        }
        status_ = SensorStatus::Calibrating;
        TS_LOGI(kTag, "calibration started (accel %s)", calIncludeAccel_ ? "yes" : "no");
    }
}

// -----------------------------------------------------------------------------
// Health
// -----------------------------------------------------------------------------

void MPU6050Manager::noteError() {
    ++errorCount_;
    if (consecutiveErrors_ < 255) {
        ++consecutiveErrors_;
    }
    if (consecutiveErrors_ >= config::SENSOR_FAULT_THRESHOLD) {
        if (status_ != SensorStatus::Fault) {
            TS_LOGE(kTag, "taken offline after %u consecutive errors", consecutiveErrors_);
        }
        status_ = SensorStatus::Fault;
    } else if (status_ == SensorStatus::Ok) {
        status_ = SensorStatus::Degraded;
    }
}

void MPU6050Manager::noteSuccess() {
    consecutiveErrors_ = 0;
    if (calPhase_ == CalPhase::Settling || calPhase_ == CalPhase::Sampling) {
        status_ = SensorStatus::Calibrating;
        return;
    }
    if (status_ != SensorStatus::Ok && detected_) {
        if (status_ == SensorStatus::Fault) {
            TS_LOGI(kTag, "recovered");
        }
        status_ = SensorStatus::Ok;
    }
}

}  // namespace sensors
}  // namespace ts
