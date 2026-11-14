/**
 * @file MPU6050Manager.h
 * @brief Driver for the GY-521 / MPU6050 six-axis IMU.
 *
 * ---------------------------------------------------------------------------
 *  WHAT THIS SENSOR IS NOT
 * ---------------------------------------------------------------------------
 *  The MPU6050 contains a 3-axis accelerometer and a 3-axis gyroscope. It has
 *  NO magnetometer. It therefore cannot measure magnetic north, and no amount
 *  of filtering will make it do so. Roll and pitch are absolute (gravity gives
 *  a reference); yaw is only ever relative and drifts. Absolute heading comes
 *  from the GPS course, and only while the user is genuinely moving - see
 *  SensorFusion.
 *
 * ---------------------------------------------------------------------------
 *  MOUNTING ORIENTATION
 * ---------------------------------------------------------------------------
 *  The firmware never assumes how the breakout is glued into the case. AxisMap
 *  describes which physical sensor axis maps to which device axis and with
 *  what sign; the Calibration screen shows the live axes so the mapping can be
 *  verified by eye and changed without recompiling.
 *
 *  Device frame convention (looking at the screen, portrait):
 *      +X to the right, +Y towards the top of the screen, +Z out of the face.
 *  Lying flat and face up, the accelerometer must read about (0, 0, +1 g).
 *
 * ---------------------------------------------------------------------------
 *  CALIBRATION
 * ---------------------------------------------------------------------------
 *  Non-blocking: startCalibration() arms a state machine that consumes the
 *  samples the IMU task is already taking, so the UI keeps running and can
 *  show progress. Motion aborts it - calibrating a moving gyro would bake the
 *  movement into the bias.
 */

#pragma once

#include <cstdint>

#include "sensors/SensorSnapshot.h"

namespace ts {
namespace sensors {

/**
 * @brief Permutation and sign mapping from sensor axes to device axes.
 *
 * Each device axis names the sensor axis it comes from (0=X, 1=Y, 2=Z) and the
 * sign to apply. The default is the identity map.
 */
struct AxisMap {
    int8_t xSource = 0;
    int8_t xSign   = 1;
    int8_t ySource = 1;
    int8_t ySign   = 1;
    int8_t zSource = 2;
    int8_t zSign   = 1;

    /// True if the map is a legal permutation with unit signs.
    bool isValid() const;
};

/// The eight sensible mountings: four rotations about Z, each face up or down.
enum class AxisPreset : uint8_t {
    Identity = 0,     ///< Sensor axes match device axes.
    RotateZ90,        ///< Module turned 90 deg clockwise on the board.
    RotateZ180,
    RotateZ270,
    FlipXIdentity,    ///< Module mounted on the underside, no rotation.
    FlipXRotateZ90,
    FlipXRotateZ180,
    FlipXRotateZ270,
    Count
};

AxisMap     axisPresetToMap(AxisPreset preset);
const char* axisPresetName(AxisPreset preset);

class MPU6050Manager {
public:
    /// Progress of the non-blocking calibration state machine.
    enum class CalPhase : uint8_t {
        Idle = 0,
        Settling,   ///< Waiting for the device to be put down and stop moving.
        Sampling,   ///< Averaging bias.
        Done,
        Failed,
    };

    /// Why a calibration attempt ended.
    enum class CalError : uint8_t {
        None = 0,
        Moving,        ///< Device was disturbed during sampling.
        SensorError,   ///< I2C failures during sampling.
        NotDetected,
        Timeout,
    };

    /// Single instance, owned here rather than by AppController so the
    /// Calibration and Diagnostics screens can reach it without a back
    /// pointer through half the application.
    static MPU6050Manager& instance();

    MPU6050Manager() = default;

    /// Probe 0x68/0x69, check WHO_AM_I, wake the chip and configure it.
    bool begin();

    /// Re-apply the full configuration after a soft reset.
    bool reset();

    bool         detected() const { return detected_; }
    uint8_t      address() const  { return address_; }
    SensorStatus status() const   { return status_; }

    /**
     * @brief Read one accel+temp+gyro burst, apply bias and axis mapping.
     * @return false on bus error or implausible data.
     *
     * Also drives the calibration state machine when one is running.
     */
    bool read();

    const ImuSample& sample() const { return sample_; }

    /**
     * @brief Block until the data-ready interrupt fires, or the timeout expires.
     *
     * If the INT pad is not wired (BoardConfig::MPU_INT_CONNECTED == false)
     * this returns immediately and the caller falls back to fixed-rate polling.
     *
     * @return true if an interrupt was received.
     */
    bool waitForDataReady(uint32_t timeoutMs);

    /// True when the INT line is wired and successfully attached.
    bool interruptActive() const { return interruptAttached_; }

    // --- Axis mapping -------------------------------------------------------

    void    setAxisMap(const AxisMap& map);
    AxisMap axisMap() const { return axisMap_; }
    void    setAxisPreset(AxisPreset preset);
    AxisPreset axisPreset() const { return preset_; }

    // --- Calibration --------------------------------------------------------

    /**
     * @brief Arm the calibration state machine.
     * @param includeAccel Also derive an accelerometer bias. Requires the
     *        device to be lying flat and face up; document this in the UI.
     * @return false if the sensor is absent.
     */
    bool startCalibration(bool includeAccel);

    void     abortCalibration();
    CalPhase calibrationPhase() const { return calPhase_; }
    CalError calibrationError() const { return calError_; }
    /// 0..100.
    uint8_t  calibrationProgress() const;

    bool calibrated() const { return calibrated_; }

    /// Persist the current biases and axis map to NVS.
    bool saveCalibration();
    /// Restore them at boot. Returns false when nothing has been stored yet.
    bool loadCalibration();
    /// Forget the stored calibration and reset the biases to zero.
    void clearCalibration();

    void gyroBias(float& x, float& y, float& z) const;
    void accelBias(float& x, float& y, float& z) const;

    uint32_t errorCount() const { return errorCount_; }

private:
    bool probeAddress(uint8_t address);
    bool configure();
    bool configureInterrupt();
    bool readBurst(int16_t raw[7]);

    /// Apply the axis permutation in place.
    void applyAxisMap(const float in[3], float out[3]) const;

    void updateCalibration(const float accel[3], const float gyro[3]);
    void noteError();
    void noteSuccess();

    /**
     * @brief Apply whatever startCalibration()/abortCalibration()/
     *        clearCalibration()/setAxisMap()/setAxisPreset() queued up.
     *
     * Called once at the top of read(), i.e. only ever on the IMU task.
     * Those five setters used to mutate calPhase_/axisMap_/gyroBias_/etc.
     * directly from whichever task called them (in practice the UI task, via
     * the Calibration screen) while read() - running on the IMU task at
     * MPU_SAMPLE_PERIOD_MS - concurrently read and wrote the very same
     * fields with no lock at all: a startCalibration() landing between two
     * of updateCalibration()'s field writes could resume averaging into a
     * half-zeroed accumulator, or apply a bias computed from a sample count
     * that no longer matches calGyroSum_/calAccelSum_. Funnelling every
     * cross-task request through one flag, consumed only here, means every
     * actual mutation happens on one task, so nothing can ever observe or
     * produce a torn intermediate state.
     */
    void applyPendingRequests();

    bool         detected_ = false;
    uint8_t      address_  = 0;
    SensorStatus status_   = SensorStatus::Absent;

    ImuSample sample_{};

    float accelScale_ = 8192.0f;   ///< LSB per g,   set from MPU_ACCEL_FS_SEL
    float gyroScale_  = 65.5f;     ///< LSB per dps, set from MPU_GYRO_FS_SEL

    AxisMap    axisMap_{};
    AxisPreset preset_ = AxisPreset::Identity;

    float gyroBias_[3]  = {0.0f, 0.0f, 0.0f};
    float accelBias_[3] = {0.0f, 0.0f, 0.0f};
    bool  calibrated_   = false;

    // Calibration state machine
    CalPhase calPhase_        = CalPhase::Idle;
    CalError calError_        = CalError::None;
    bool     calIncludeAccel_ = false;
    uint16_t calSampleCount_  = 0;
    uint16_t calSettleCount_  = 0;
    double   calGyroSum_[3]   = {0.0, 0.0, 0.0};
    double   calAccelSum_[3]  = {0.0, 0.0, 0.0};
    uint32_t calStartMs_      = 0;

    bool     interruptAttached_ = false;
    uint32_t errorCount_        = 0;
    uint8_t  consecutiveErrors_ = 0;

    // Cross-task requests - see applyPendingRequests(). Only ever written by
    // the caller of the corresponding public setter (the UI task in
    // practice), only ever read and cleared on the IMU task.
    bool       calStartRequested_    = false;
    bool       calStartIncludeAccel_ = false;
    bool       calAbortRequested_    = false;
    bool       calClearRequested_    = false;
    bool       axisChangeRequested_  = false;
    bool       presetAlsoRequested_  = false;
    AxisMap    requestedAxisMap_{};
    AxisPreset requestedPreset_      = AxisPreset::Identity;
};

}  // namespace sensors
}  // namespace ts
