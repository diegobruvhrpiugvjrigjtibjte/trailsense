/**
 * @file BatteryManager.h
 * @brief Battery level from a resistive divider on PIN_BATTERY_ADC.
 *
 * ---------------------------------------------------------------------------
 *  THE CIRCUIT THIS ASSUMES
 * ---------------------------------------------------------------------------
 *  BAT+ --[100k]--+--[100k]-- GND, with GPIO1 (ADC1_CH0) tapping the
 *  midpoint, plus a 100 nF capacitor from that midpoint to GND to give the
 *  ADC's sample-and-hold something to draw from. See WIRING.md.
 *
 *  BATTERY_DIVIDER_RATIO (BoardConfig.h) assumes the two resistors are equal.
 *  Generic 5%-tolerance resistors can be off from each other by enough to
 *  matter (a few percent on the reported voltage); 1% resistors keep that
 *  error negligible. Either way this class does not know or care what is
 *  actually soldered - if you used what a kit had on hand, measure the two
 *  resistors and put the real ratio in BATTERY_DIVIDER_RATIO instead of
 *  trusting the nominal 2.0.
 *
 * ---------------------------------------------------------------------------
 *  PERCENT IS AN ESTIMATE, STATED PLAINLY
 * ---------------------------------------------------------------------------
 *  There is no fuel-gauge chip here, only a voltage reading translated
 *  through a fixed rest-voltage curve for a single-cell Li-ion/LiPo
 *  (voltageToPercent() in the .cpp). That curve assumes the battery is at
 *  rest, not under heavy load, and is a common approximation, not a
 *  measurement of remaining coulombs. Treat the percentage as "roughly this
 *  much left", not as a lab-grade figure.
 */

#pragma once

#include <cstdint>

#include "sensors/SensorSnapshot.h"

namespace ts {
namespace sensors {

class BatteryManager {
public:
    static BatteryManager& instance();

    BatteryManager() = default;

    /// Configures the ADC pin. Always succeeds - there is nothing to probe,
    /// unlike an I2C sensor, so a wiring mistake shows up as an implausible
    /// voltage on the first read() rather than a failed begin().
    bool begin();

    /**
     * @brief Oversample the ADC, convert through the divider ratio, filter
     *        and update the cached data.
     * @return false if the result fell outside BATTERY_MIN_VALID_V /
     *         BATTERY_MAX_VALID_V, in which case the divider is almost
     *         certainly not wired and the cached data is left unpublished by
     *         the caller.
     *
     * Call from the environment task only, at PERIOD_BATTERY_MS - a battery's
     * rest voltage does not move fast enough to justify more, and every read
     * is BATTERY_OVERSAMPLE_COUNT back-to-back ADC samples. This class does
     * no locking of its own; the caller publishes the result to SystemState.
     */
    bool read();

    SensorStatus status() const { return status_; }
    uint32_t     errorCount() const { return errorCount_; }

    /// The most recent successfully filtered reading.
    const BatteryData& data() const { return data_; }

private:
    static int8_t voltageToPercent(float voltageV);

    void noteError();
    void noteSuccess();

    BatteryData data_{};
    SensorStatus status_ = SensorStatus::Absent;

    bool     filterPrimed_      = false;
    uint32_t errorCount_        = 0;
    uint8_t  consecutiveErrors_ = 0;
};

}  // namespace sensors
}  // namespace ts
