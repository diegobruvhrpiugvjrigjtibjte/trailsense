#include "sensors/BatteryManager.h"

#include <Arduino.h>

#include "Config.h"
#include "board/BoardConfig.h"
#include "utils/Logger.h"
#include "utils/MathUtils.h"

namespace ts {
namespace sensors {
namespace {

constexpr const char* kTag = "BATT";

/// Rest-voltage -> state-of-charge for a single-cell Li-ion/LiPo, a widely
/// used approximation (unloaded cell). Piecewise-linear between these
/// anchor points; see the header for what this is not.
struct CurvePoint {
    float voltage;
    int8_t percent;
};

constexpr CurvePoint kCurve[] = {
    {3.00f,   0}, {3.45f,   5}, {3.68f,  10}, {3.74f,  20}, {3.77f,  30},
    {3.79f,  40}, {3.82f,  50}, {3.87f,  60}, {3.92f,  70}, {3.98f,  80},
    {4.06f,  90}, {4.20f, 100},
};
constexpr size_t kCurvePoints = sizeof(kCurve) / sizeof(kCurve[0]);

}  // namespace

BatteryManager& BatteryManager::instance() {
    static BatteryManager inst;
    return inst;
}

bool BatteryManager::begin() {
    // 11 dB attenuation is what gives the ESP32 ADC its full ~0-3.3 V range;
    // the default is narrower and would clip a divider output above ~1.1 V.
    analogSetPinAttenuation(board::PIN_BATTERY_ADC, ADC_11db);
    status_ = SensorStatus::Ok;
    TS_LOGI(kTag, "monitoring GPIO%d, divider ratio %.2f", board::PIN_BATTERY_ADC,
            static_cast<double>(board::BATTERY_DIVIDER_RATIO));
    return true;
}

int8_t BatteryManager::voltageToPercent(float voltageV) {
    if (voltageV <= kCurve[0].voltage) {
        return kCurve[0].percent;
    }
    if (voltageV >= kCurve[kCurvePoints - 1].voltage) {
        return kCurve[kCurvePoints - 1].percent;
    }
    for (size_t i = 1; i < kCurvePoints; ++i) {
        if (voltageV <= kCurve[i].voltage) {
            const CurvePoint& lo = kCurve[i - 1];
            const CurvePoint& hi = kCurve[i];
            const float t = (voltageV - lo.voltage) / (hi.voltage - lo.voltage);
            return static_cast<int8_t>(
                lo.percent + t * static_cast<float>(hi.percent - lo.percent));
        }
    }
    return kCurve[kCurvePoints - 1].percent;   // unreachable, kept for -Wall
}

bool BatteryManager::read() {
    uint32_t sum = 0;
    for (uint8_t i = 0; i < config::BATTERY_OVERSAMPLE_COUNT; ++i) {
        sum += analogRead(board::PIN_BATTERY_ADC);
    }
    const float raw = static_cast<float>(sum) /
                      static_cast<float>(config::BATTERY_OVERSAMPLE_COUNT);

    // 12-bit reading (0..4095) over the 11 dB range set in begin(), scaled by
    // the divider ratio to recover the actual battery voltage.
    const float pinVoltage = (raw / 4095.0f) * board::BATTERY_ADC_VREF;
    const float voltage = pinVoltage * board::BATTERY_DIVIDER_RATIO;

    if (voltage < config::BATTERY_MIN_VALID_V || voltage > config::BATTERY_MAX_VALID_V) {
        noteError();
        data_.valid  = false;
        data_.status = status_;
        return false;
    }

    const float filtered = filterPrimed_
                               ? math::lowPass(data_.voltage, voltage,
                                               config::BATTERY_FILTER_ALPHA)
                               : voltage;
    filterPrimed_ = true;

    data_.voltage     = filtered;
    data_.percent     = voltageToPercent(filtered);
    data_.valid       = true;
    data_.timestampMs = millis();
    noteSuccess();
    data_.status = status_;
    return true;
}

void BatteryManager::noteError() {
    ++errorCount_;
    if (consecutiveErrors_ < 255) {
        ++consecutiveErrors_;
    }
    if (consecutiveErrors_ >= config::SENSOR_FAULT_THRESHOLD) {
        if (status_ != SensorStatus::Fault) {
            TS_LOGE(kTag, "taken offline after %u consecutive implausible readings",
                    consecutiveErrors_);
        }
        status_ = SensorStatus::Fault;
    } else if (status_ == SensorStatus::Ok) {
        status_ = SensorStatus::Degraded;
    }
}

void BatteryManager::noteSuccess() {
    consecutiveErrors_ = 0;
    if (status_ != SensorStatus::Ok) {
        if (status_ == SensorStatus::Fault) {
            TS_LOGI(kTag, "recovered");
        }
        status_ = SensorStatus::Ok;
    }
}

}  // namespace sensors
}  // namespace ts
