/**
 * @file BME280Manager.h
 * @brief Driver for the AZDelivery GY-BME280 environment sensor.
 *
 * Written against the Bosch BME280 datasheet rather than wrapping a third
 * party library, because this firmware needs things a generic wrapper does not
 * offer: probing both possible addresses, telling a real BME280 from the
 * BMP280 that is frequently sold in the same package, per-reading plausibility
 * gates, and an error counter that feeds the Diagnostics screen.
 *
 * ---------------------------------------------------------------------------
 *  BMP280 vs BME280
 * ---------------------------------------------------------------------------
 *  Chip ID 0x60 is a BME280 and has a humidity sensor.
 *  Chip IDs 0x56/0x57/0x58 are BMP280 samples and have NO humidity sensor.
 *  Many "BME280" modules on the market are actually BMP280. When that is what
 *  is found, the driver reports EnvChip::BMP280, sets hasHumidity=false, and
 *  the UI shows "--" for humidity instead of a fabricated number.
 *
 * ---------------------------------------------------------------------------
 *  Self-heating
 * ---------------------------------------------------------------------------
 *  The sensor sits centimetres from an ESP32-S3 and a backlit display, so its
 *  temperature reads high by typically 1-3 degrees. setTemperatureOffset()
 *  exposes a user-settable correction; the uncorrected value is kept in
 *  EnvironmentData::temperatureRawC so the offset is always visible, never
 *  hidden.
 */

#pragma once

#include <cstdint>

#include "sensors/SensorSnapshot.h"

namespace ts {
namespace sensors {

class BME280Manager {
public:
    /// Single instance, for the same reason as MPU6050Manager::instance().
    static BME280Manager& instance();

    BME280Manager() = default;

    /**
     * @brief Probe both addresses, identify the chip, load its factory
     *        calibration and configure the measurement pipeline.
     * @return false if no supported chip answered. The rest of the firmware
     *         keeps working; environment readings are simply unavailable.
     */
    bool begin();

    /// Soft-reset and reconfigure. Used by the Diagnostics screen.
    bool reset();

    bool         detected() const { return chip_ != EnvChip::None; }
    EnvChip      chip() const     { return chip_; }
    uint8_t      address() const  { return address_; }
    SensorStatus status() const   { return status_; }

    /**
     * @brief Take one measurement, filter it and update the cached data.
     * @return false if the transaction failed or the values were implausible.
     *
     * Call from the environment task only. The result is published to
     * SystemState by the caller; this class does no locking of its own.
     */
    bool read();

    /// The most recent successfully filtered reading.
    const EnvironmentData& data() const { return data_; }

    /// Read once, bypassing the smoothing filter. Used by the pressure
    /// experiment, which does its own averaging over many samples.
    bool readRaw(float& temperatureC, float& humidityPct, float& pressurePa);

    // --- User calibration ---------------------------------------------------

    void  setTemperatureOffset(float degreesC);
    float temperatureOffset() const { return tempOffsetC_; }

    void  setPressureOffset(float pascals);
    float pressureOffset() const { return pressureOffsetPa_; }

    /**
     * @brief Set the sea-level reference (QNH) by hand, in pascals.
     * Mode B of the pressure experiment.
     */
    void setSeaLevelPressure(float pascals);

    /**
     * @brief Derive the sea-level reference from the current pressure and a
     *        known altitude. Mode A: called once with the GPS altitude.
     * @return false if the current pressure is not usable.
     */
    bool calibrateFromAltitude(float altitudeM);

    float seaLevelPressure() const  { return seaLevelPa_; }
    bool  baroCalibrated() const    { return baroCalibrated_; }
    void  clearBaroCalibration();

    uint32_t errorCount() const { return errorCount_; }

private:
    /// Factory trimming parameters, read once from the chip's NVM.
    struct Calibration {
        uint16_t T1 = 0;
        int16_t  T2 = 0, T3 = 0;
        uint16_t P1 = 0;
        int16_t  P2 = 0, P3 = 0, P4 = 0, P5 = 0, P6 = 0, P7 = 0, P8 = 0, P9 = 0;
        uint8_t  H1 = 0;
        int16_t  H2 = 0;
        uint8_t  H3 = 0;
        int16_t  H4 = 0, H5 = 0;
        int8_t   H6 = 0;
    };

    bool probeAddress(uint8_t address);
    bool loadCalibration();
    bool configure();
    bool readRawRegisters(int32_t& adcT, int32_t& adcP, int32_t& adcH);

    /// Bosch fixed-point compensation. compensateTemperature() must run first:
    /// it produces tFine_, which the other two depend on.
    int32_t  compensateTemperature(int32_t adcT);
    uint32_t compensatePressure(int32_t adcP) const;
    uint32_t compensateHumidity(int32_t adcH) const;

    void noteError();
    void noteSuccess();

    Calibration calib_{};
    int32_t     tFine_ = 0;

    EnvChip      chip_    = EnvChip::None;
    uint8_t      address_ = 0;
    SensorStatus status_  = SensorStatus::Absent;

    EnvironmentData data_{};

    float tempOffsetC_     = 0.0f;
    float pressureOffsetPa_ = 0.0f;
    float seaLevelPa_      = 0.0f;
    bool  baroCalibrated_  = false;

    bool     filterPrimed_    = false;
    uint32_t errorCount_      = 0;
    uint8_t  consecutiveErrors_ = 0;
};

}  // namespace sensors
}  // namespace ts
