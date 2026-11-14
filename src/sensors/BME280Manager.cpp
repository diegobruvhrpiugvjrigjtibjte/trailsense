#include "sensors/BME280Manager.h"

#include <Arduino.h>

#include "Config.h"
#include "board/I2CBus.h"
#include "sensors/Barometry.h"
#include "utils/Logger.h"
#include "utils/MathUtils.h"

namespace ts {
namespace sensors {
namespace {

constexpr const char* kTag = "BME";

// --- Register map (BME280 datasheet, section 5.3) ---------------------------
constexpr uint8_t REG_CALIB_00   = 0x88;  ///< 26 bytes: T1..T3, P1..P9, H1
constexpr uint8_t REG_CHIP_ID    = 0xD0;
constexpr uint8_t REG_RESET      = 0xE0;
constexpr uint8_t REG_CALIB_26   = 0xE1;  ///< 7 bytes: H2..H6
constexpr uint8_t REG_CTRL_HUM   = 0xF2;
constexpr uint8_t REG_STATUS     = 0xF3;
constexpr uint8_t REG_CTRL_MEAS  = 0xF4;
constexpr uint8_t REG_CONFIG     = 0xF5;
constexpr uint8_t REG_PRESS_MSB  = 0xF7;  ///< 8 bytes: press, temp, hum

constexpr uint8_t RESET_MAGIC = 0xB6;
constexpr uint8_t STATUS_IM_UPDATE = 0x01;  ///< NVM copy in progress

// --- Measurement configuration ----------------------------------------------
// Oversampling: pressure x16 (the value the altimetry depends on), temperature
// x2, humidity x1. This is the datasheet's "indoor navigation" profile, chosen
// because pressure resolution is what limits altitude resolution.
constexpr uint8_t OSRS_T = 2;  ///< x2
constexpr uint8_t OSRS_P = 5;  ///< x16
constexpr uint8_t OSRS_H = 1;  ///< x1
constexpr uint8_t MODE_NORMAL = 3;
constexpr uint8_t MODE_SLEEP  = 0;

// IIR filter coefficient 4. Coefficient 16 would be quieter still, but its
// ~4 s settling time fights the software EMA and the experiment's own 5 s
// averaging window; 4 is the point where the two stop working against each
// other.
constexpr uint8_t FILTER_COEFF = 2;   ///< register value 2 == coefficient 4
// Standby 250 ms, so a fresh conversion is always waiting at the 2 Hz task rate
// without running the chip continuously.
constexpr uint8_t T_STANDBY = 3;      ///< register value 3 == 250 ms

/// Raw ADC value the chip returns when a channel is disabled or unread.
constexpr int32_t ADC_SKIPPED = 0x80000;

uint16_t le16u(const uint8_t* p) {
    return static_cast<uint16_t>(p[0] | (static_cast<uint16_t>(p[1]) << 8));
}

int16_t le16s(const uint8_t* p) {
    return static_cast<int16_t>(le16u(p));
}

}  // namespace

BME280Manager& BME280Manager::instance() {
    static BME280Manager inst;
    return inst;
}

// -----------------------------------------------------------------------------
// Bring-up
// -----------------------------------------------------------------------------

bool BME280Manager::probeAddress(uint8_t address) {
    auto& bus = hw::I2CBus::instance();
    if (!bus.probe(address)) {
        return false;
    }

    uint8_t id = 0;
    if (bus.readRegister(address, REG_CHIP_ID, id) != hw::I2CResult::Ok) {
        return false;
    }

    if (id == config::BME280_CHIPID_BME280) {
        chip_ = EnvChip::BME280;
    } else if (id == config::BME280_CHIPID_BMP280 ||
               id == config::BME280_CHIPID_BMP280_S1 ||
               id == config::BME280_CHIPID_BMP280_S2) {
        chip_ = EnvChip::BMP280;
        TS_LOGW(kTag, "chip id 0x%02X is a BMP280: no humidity sensor", id);
    } else {
        TS_LOGW(kTag, "unknown chip id 0x%02X at 0x%02X", id, address);
        return false;
    }

    address_ = address;
    return true;
}

bool BME280Manager::begin() {
    chip_    = EnvChip::None;
    address_ = 0;
    status_  = SensorStatus::Absent;
    data_    = EnvironmentData{};

    if (!probeAddress(config::BME280_ADDR_PRIMARY) &&
        !probeAddress(config::BME280_ADDR_SECONDARY)) {
        TS_LOGW(kTag, "no BME280/BMP280 at 0x%02X or 0x%02X",
                config::BME280_ADDR_PRIMARY, config::BME280_ADDR_SECONDARY);
        return false;
    }

    if (!reset()) {
        status_ = SensorStatus::Fault;
        return false;
    }

    data_.chip        = chip_;
    data_.i2cAddress  = address_;
    data_.hasHumidity = (chip_ == EnvChip::BME280);
    status_           = SensorStatus::Ok;
    data_.status      = status_;

    TS_LOGI(kTag, "%s at 0x%02X, humidity %s",
            (chip_ == EnvChip::BME280) ? "BME280" : "BMP280",
            address_, data_.hasHumidity ? "yes" : "no");
    return true;
}

bool BME280Manager::reset() {
    auto& bus = hw::I2CBus::instance();

    if (bus.writeRegister(address_, REG_RESET, RESET_MAGIC) != hw::I2CResult::Ok) {
        TS_LOGE(kTag, "soft reset failed");
        return false;
    }
    // The datasheet allows up to 2 ms for the startup sequence, then the NVM
    // copy must finish before the trimming registers can be read.
    vTaskDelay(pdMS_TO_TICKS(5));

    for (int attempt = 0; attempt < 20; ++attempt) {
        uint8_t st = 0;
        if (bus.readRegister(address_, REG_STATUS, st) == hw::I2CResult::Ok &&
            (st & STATUS_IM_UPDATE) == 0) {
            break;
        }
        vTaskDelay(pdMS_TO_TICKS(5));
    }

    if (!loadCalibration()) {
        TS_LOGE(kTag, "calibration read failed");
        return false;
    }
    if (!configure()) {
        TS_LOGE(kTag, "configuration failed");
        return false;
    }

    filterPrimed_      = false;
    consecutiveErrors_ = 0;
    return true;
}

bool BME280Manager::loadCalibration() {
    auto& bus = hw::I2CBus::instance();

    uint8_t block[26];
    if (bus.readRegisters(address_, REG_CALIB_00, block, sizeof(block)) !=
        hw::I2CResult::Ok) {
        return false;
    }

    calib_.T1 = le16u(&block[0]);
    calib_.T2 = le16s(&block[2]);
    calib_.T3 = le16s(&block[4]);
    calib_.P1 = le16u(&block[6]);
    calib_.P2 = le16s(&block[8]);
    calib_.P3 = le16s(&block[10]);
    calib_.P4 = le16s(&block[12]);
    calib_.P5 = le16s(&block[14]);
    calib_.P6 = le16s(&block[16]);
    calib_.P7 = le16s(&block[18]);
    calib_.P8 = le16s(&block[20]);
    calib_.P9 = le16s(&block[22]);
    // block[24] is register 0xA0, reserved.
    calib_.H1 = block[25];

    // A chip whose T1 or P1 reads as 0 or 0xFFFF has not really answered; using
    // those values would produce wild temperatures instead of an honest error.
    if (calib_.T1 == 0 || calib_.T1 == 0xFFFF || calib_.P1 == 0 || calib_.P1 == 0xFFFF) {
        TS_LOGE(kTag, "implausible calibration (T1=%u P1=%u)", calib_.T1, calib_.P1);
        return false;
    }

    if (chip_ == EnvChip::BME280) {
        uint8_t h[7];
        if (bus.readRegisters(address_, REG_CALIB_26, h, sizeof(h)) != hw::I2CResult::Ok) {
            return false;
        }
        calib_.H2 = le16s(&h[0]);
        calib_.H3 = h[2];
        // H4 and H5 share the nibbles of byte 0xE5 - a classic source of bugs.
        calib_.H4 = static_cast<int16_t>((static_cast<int16_t>(static_cast<int8_t>(h[3])) << 4) |
                                         (h[4] & 0x0F));
        calib_.H5 = static_cast<int16_t>((static_cast<int16_t>(static_cast<int8_t>(h[5])) << 4) |
                                         (h[4] >> 4));
        calib_.H6 = static_cast<int8_t>(h[6]);
    }

    return true;
}

bool BME280Manager::configure() {
    auto& bus = hw::I2CBus::instance();

    // Put the chip to sleep first: ctrl_meas and config are only latched
    // reliably while it is not converting.
    if (bus.writeRegister(address_, REG_CTRL_MEAS, MODE_SLEEP) != hw::I2CResult::Ok) {
        return false;
    }

    const uint8_t configReg = static_cast<uint8_t>((T_STANDBY << 5) | (FILTER_COEFF << 2));
    if (bus.writeRegister(address_, REG_CONFIG, configReg) != hw::I2CResult::Ok) {
        return false;
    }

    if (chip_ == EnvChip::BME280) {
        // ctrl_hum must be written BEFORE ctrl_meas; the datasheet states its
        // value only takes effect on the following ctrl_meas write.
        if (bus.writeRegister(address_, REG_CTRL_HUM, OSRS_H) != hw::I2CResult::Ok) {
            return false;
        }
    }

    const uint8_t ctrlMeas =
        static_cast<uint8_t>((OSRS_T << 5) | (OSRS_P << 2) | MODE_NORMAL);
    if (bus.writeRegister(address_, REG_CTRL_MEAS, ctrlMeas) != hw::I2CResult::Ok) {
        return false;
    }

    // Read back: if the chip did not latch the mode we would silently return
    // stale data forever.
    uint8_t verify = 0;
    if (bus.readRegister(address_, REG_CTRL_MEAS, verify) != hw::I2CResult::Ok ||
        verify != ctrlMeas) {
        TS_LOGE(kTag, "ctrl_meas readback 0x%02X, expected 0x%02X", verify, ctrlMeas);
        return false;
    }
    return true;
}

// -----------------------------------------------------------------------------
// Bosch compensation (datasheet section 4.2.3, fixed point)
// -----------------------------------------------------------------------------

int32_t BME280Manager::compensateTemperature(int32_t adcT) {
    const int32_t t1 = static_cast<int32_t>(calib_.T1);
    int32_t var1 = ((((adcT >> 3) - (t1 << 1))) * static_cast<int32_t>(calib_.T2)) >> 11;
    int32_t var2 = (((((adcT >> 4) - t1) * ((adcT >> 4) - t1)) >> 12) *
                    static_cast<int32_t>(calib_.T3)) >> 14;
    tFine_ = var1 + var2;
    return (tFine_ * 5 + 128) >> 8;   // 0.01 degC
}

uint32_t BME280Manager::compensatePressure(int32_t adcP) const {
    int64_t var1 = static_cast<int64_t>(tFine_) - 128000;
    int64_t var2 = var1 * var1 * static_cast<int64_t>(calib_.P6);
    var2 = var2 + ((var1 * static_cast<int64_t>(calib_.P5)) << 17);
    var2 = var2 + (static_cast<int64_t>(calib_.P4) << 35);
    var1 = ((var1 * var1 * static_cast<int64_t>(calib_.P3)) >> 8) +
           ((var1 * static_cast<int64_t>(calib_.P2)) << 12);
    var1 = (((static_cast<int64_t>(1) << 47) + var1)) * static_cast<int64_t>(calib_.P1) >> 33;

    if (var1 == 0) {
        return 0;   // would divide by zero
    }

    int64_t p = 1048576 - adcP;
    p = (((p << 31) - var2) * 3125) / var1;
    var1 = (static_cast<int64_t>(calib_.P9) * (p >> 13) * (p >> 13)) >> 25;
    var2 = (static_cast<int64_t>(calib_.P8) * p) >> 19;
    p = ((p + var1 + var2) >> 8) + (static_cast<int64_t>(calib_.P7) << 4);

    if (p < 0) {
        return 0;
    }
    return static_cast<uint32_t>(p);   // Q24.8 pascals
}

uint32_t BME280Manager::compensateHumidity(int32_t adcH) const {
    int32_t v = tFine_ - 76800;
    v = (((((adcH << 14) - (static_cast<int32_t>(calib_.H4) << 20) -
            (static_cast<int32_t>(calib_.H5) * v)) + 16384) >> 15) *
         (((((((v * static_cast<int32_t>(calib_.H6)) >> 10) *
              (((v * static_cast<int32_t>(calib_.H3)) >> 11) + 32768)) >> 10) +
            2097152) * static_cast<int32_t>(calib_.H2) + 8192) >> 14));
    v = v - (((((v >> 15) * (v >> 15)) >> 7) * static_cast<int32_t>(calib_.H1)) >> 4);

    if (v < 0) {
        v = 0;
    }
    if (v > 419430400) {
        v = 419430400;
    }
    return static_cast<uint32_t>(v >> 12);   // Q22.10 %RH
}

// -----------------------------------------------------------------------------
// Reading
// -----------------------------------------------------------------------------

bool BME280Manager::readRawRegisters(int32_t& adcT, int32_t& adcP, int32_t& adcH) {
    uint8_t raw[8];
    // One burst read of all eight data registers. Reading them individually
    // would let the chip latch a new conversion halfway through and mix two
    // different measurements into one sample.
    const hw::I2CResult r =
        hw::I2CBus::instance().readRegisters(address_, REG_PRESS_MSB, raw, sizeof(raw));
    if (r != hw::I2CResult::Ok) {
        TS_LOGD(kTag, "burst read failed: %s", hw::I2CBus::resultName(r));
        return false;
    }

    adcP = (static_cast<int32_t>(raw[0]) << 12) |
           (static_cast<int32_t>(raw[1]) << 4)  |
           (static_cast<int32_t>(raw[2]) >> 4);
    adcT = (static_cast<int32_t>(raw[3]) << 12) |
           (static_cast<int32_t>(raw[4]) << 4)  |
           (static_cast<int32_t>(raw[5]) >> 4);
    adcH = (static_cast<int32_t>(raw[6]) << 8) | static_cast<int32_t>(raw[7]);
    return true;
}

bool BME280Manager::readRaw(float& temperatureC, float& humidityPct, float& pressurePa) {
    if (chip_ == EnvChip::None) {
        return false;
    }

    int32_t adcT = 0, adcP = 0, adcH = 0;
    if (!readRawRegisters(adcT, adcP, adcH)) {
        noteError();
        return false;
    }
    if (adcT == ADC_SKIPPED || adcP == ADC_SKIPPED) {
        noteError();
        return false;
    }

    temperatureC = static_cast<float>(compensateTemperature(adcT)) / 100.0f;
    pressurePa   = static_cast<float>(compensatePressure(adcP)) / 256.0f;
    humidityPct  = (chip_ == EnvChip::BME280)
                       ? static_cast<float>(compensateHumidity(adcH)) / 1024.0f
                       : 0.0f;

    pressurePa += pressureOffsetPa_;

    // Plausibility gates. A sensor that has lost power mid-transaction returns
    // values that compensate to nonsense; those must not reach the UI or, far
    // worse, a recorded track.
    if (temperatureC < config::TEMP_MIN_VALID_C || temperatureC > config::TEMP_MAX_VALID_C) {
        TS_LOGD(kTag, "temperature %.2f out of range", temperatureC);
        noteError();
        return false;
    }
    if (pressurePa < config::PRESS_MIN_VALID_PA || pressurePa > config::PRESS_MAX_VALID_PA) {
        TS_LOGD(kTag, "pressure %.0f out of range", pressurePa);
        noteError();
        return false;
    }
    if (chip_ == EnvChip::BME280 &&
        (humidityPct < config::HUM_MIN_VALID_PCT || humidityPct > config::HUM_MAX_VALID_PCT)) {
        humidityPct = math::clamp(humidityPct, config::HUM_MIN_VALID_PCT,
                                  config::HUM_MAX_VALID_PCT);
    }

    noteSuccess();
    return true;
}

bool BME280Manager::read() {
    float t = 0.0f, h = 0.0f, p = 0.0f;
    if (!readRaw(t, h, p)) {
        data_.valid  = false;
        data_.status = status_;
        return false;
    }

    if (!filterPrimed_) {
        data_.temperatureRawC = t;
        data_.humidityPct     = h;
        data_.pressureRawPa   = p;
        filterPrimed_         = true;
    } else {
        data_.temperatureRawC =
            math::lowPass(data_.temperatureRawC, t, config::ENV_FILTER_ALPHA_TEMP);
        data_.humidityPct =
            math::lowPass(data_.humidityPct, h, config::ENV_FILTER_ALPHA_HUM);
        data_.pressureRawPa =
            math::lowPass(data_.pressureRawPa, p, config::ENV_FILTER_ALPHA_PRESS);
    }

    data_.temperatureC = data_.temperatureRawC + tempOffsetC_;
    data_.pressurePa   = data_.pressureRawPa;
    data_.hasHumidity  = (chip_ == EnvChip::BME280);
    if (!data_.hasHumidity) {
        data_.humidityPct = 0.0f;
    }

    data_.baroCalibrated = baroCalibrated_;
    data_.seaLevelPa     = seaLevelPa_;
    if (baroCalibrated_) {
        float altitude = 0.0f;
        if (baro::altitudeFromPressure(data_.pressurePa, seaLevelPa_, altitude)) {
            data_.altitudeBaroM = altitude;
        } else {
            data_.baroCalibrated = false;
        }
    } else {
        data_.altitudeBaroM = 0.0f;
    }

    data_.chip        = chip_;
    data_.i2cAddress  = address_;
    data_.status      = status_;
    data_.errorCount  = errorCount_;
    data_.timestampMs = millis();
    data_.valid       = true;
    return true;
}

// -----------------------------------------------------------------------------
// Calibration and health
// -----------------------------------------------------------------------------

void BME280Manager::setTemperatureOffset(float degreesC) {
    // Bound the correction: anything beyond +/-15 K is a data-entry mistake,
    // not self-heating.
    tempOffsetC_ = math::clamp(degreesC, -15.0f, 15.0f);
}

void BME280Manager::setPressureOffset(float pascals) {
    pressureOffsetPa_ = math::clamp(pascals, -5000.0f, 5000.0f);
}

void BME280Manager::setSeaLevelPressure(float pascals) {
    if (!baro::isPlausiblePressure(pascals)) {
        TS_LOGW(kTag, "rejected QNH %.0f Pa", pascals);
        return;
    }
    seaLevelPa_     = pascals;
    baroCalibrated_ = true;
    TS_LOGI(kTag, "QNH set manually to %.2f hPa", baro::paToHpa(pascals));
}

bool BME280Manager::calibrateFromAltitude(float altitudeM) {
    if (!data_.valid || !baro::isPlausiblePressure(data_.pressurePa)) {
        TS_LOGW(kTag, "cannot calibrate: no valid pressure reading");
        return false;
    }
    float qnh = 0.0f;
    if (!baro::seaLevelPressureFromAltitude(data_.pressurePa, altitudeM, qnh)) {
        TS_LOGW(kTag, "cannot calibrate at altitude %.0f m", altitudeM);
        return false;
    }
    if (!baro::isPlausiblePressure(qnh)) {
        TS_LOGW(kTag, "derived QNH %.0f Pa is implausible", qnh);
        return false;
    }
    seaLevelPa_     = qnh;
    baroCalibrated_ = true;
    TS_LOGI(kTag, "QNH %.2f hPa from altitude %.0f m", baro::paToHpa(qnh), altitudeM);
    return true;
}

void BME280Manager::clearBaroCalibration() {
    baroCalibrated_ = false;
    seaLevelPa_     = 0.0f;
}

void BME280Manager::noteError() {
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

void BME280Manager::noteSuccess() {
    consecutiveErrors_ = 0;
    if (status_ != SensorStatus::Ok && chip_ != EnvChip::None) {
        if (status_ == SensorStatus::Fault) {
            TS_LOGI(kTag, "recovered");
        }
        status_ = SensorStatus::Ok;
    }
}

}  // namespace sensors
}  // namespace ts
