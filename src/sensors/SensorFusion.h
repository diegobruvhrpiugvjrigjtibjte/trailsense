/**
 * @file SensorFusion.h
 * @brief Attitude estimation and GPS-disciplined heading.
 *
 * ===========================================================================
 *  THE HONEST VERSION OF WHAT THIS CAN AND CANNOT DO
 * ===========================================================================
 *
 *  Available inputs: a 3-axis accelerometer, a 3-axis gyroscope, and the GPS
 *  course over ground. There is NO magnetometer.
 *
 *  ROLL and PITCH are observable. Gravity gives an absolute vertical
 *  reference, so the accelerometer corrects gyro drift on those two axes
 *  indefinitely. These are trustworthy whether the user is moving or not.
 *
 *  YAW is NOT observable from the IMU alone. Rotating about the gravity vector
 *  changes nothing the accelerometer can see, so the gyro integrates yaw with
 *  nothing to correct it and the estimate drifts - typically a few degrees per
 *  minute for this part. On its own it is a relative angle, not a bearing.
 *
 *  The only absolute heading reference on this device is the GPS course over
 *  ground, and that is only meaningful while genuinely moving: a stationary
 *  receiver reports a course that wanders randomly.
 *
 *  So the heading works like this:
 *
 *    1. The gyro provides fast, smooth yaw changes between GPS updates.
 *    2. While the user walks faster than HEADING_GPS_MIN_SPEED_MS with a
 *       recent, low-HDOP fix, the GPS course slowly pulls the yaw estimate
 *       into alignment - a few percent of the error per tick, so the map never
 *       snaps.
 *    3. When the user stops, the last heading is held rather than being
 *       corrupted by meaningless course reports.
 *    4. If they stay stopped past HEADING_VALID_TIMEOUT_MS, the heading is
 *       declared Stale and the UI says so instead of pretending.
 *
 *  Consequence, stated plainly in the user guide: standing still, this device
 *  cannot tell you which way you are facing. Walk ten metres and it can.
 *
 * ===========================================================================
 *  TILT
 * ===========================================================================
 *  Yaw is taken from the quaternion, not from integrating the raw Z gyro. That
 *  is what keeps the map still when the device is tilted like a phone: the
 *  quaternion separates the rotation about the true vertical from rotation
 *  about the device's own axes, so pitching the screen towards you does not
 *  register as turning. Using raw gz would spin the map every time the wrist
 *  moved.
 */

#pragma once

#include <cstdint>

#include "Config.h"
#include "gps/GPSFix.h"
#include "sensors/SensorSnapshot.h"

namespace ts {
namespace sensors {

class SensorFusion {
public:
    SensorFusion() = default;

    /// Reset the filter to the identity attitude and drop any heading lock.
    void reset();

    /// Tell the filter whether a working IMU exists. With false, roll and
    /// pitch are unavailable and the heading falls back to raw GPS course.
    void setImuAvailable(bool available);
    bool imuAvailable() const { return imuAvailable_; }

    /**
     * @brief Advance the attitude filter with one IMU sample.
     *
     * dt is derived from consecutive sample timestamps and clamped, so a
     * scheduling hiccup cannot inject a huge integration step.
     */
    void updateImu(const ImuSample& sample);

    /**
     * @brief Offer a GPS fix as a yaw reference.
     *
     * The fix is used only if it qualifies: course valid, speed above the
     * threshold, fix recent, HDOP acceptable. Otherwise it is ignored - which
     * is the entire point.
     */
    void updateGps(const gps::GPSFix& fix);

    /// Current fused attitude, with quality metadata.
    AttitudeData attitude() const;

    /**
     * @brief Heading to actually draw with: dead-banded and rate limited.
     *
     * Call once per render/navigation tick with the elapsed time. Never call
     * it from two places with different dt or the slew limiter loses meaning.
     */
    float updateDisplayHeading(float dtSeconds);

    /// The last value returned by updateDisplayHeading().
    float displayHeading() const { return displayHeadingDeg_; }

    /// True when the heading is good enough to rotate the map by.
    bool headingUsable() const;

    /// Consecutive qualifying GPS fixes seen so far (caps at the lock count).
    uint8_t gpsLockSamples() const { return gpsLockSamples_; }

    /// Total yaw corrections applied, for the diagnostics screen.
    uint32_t disciplineCount() const { return disciplineCount_; }

    /// Override the walking-pace threshold used to gate GPS yaw discipline
    /// (see HEADING_GPS_MIN_SPEED_MS above). Defaults to the compiled-in
    /// constant; AppController applies Settings::headingMinSpeedMs at boot.
    void setHeadingMinSpeedMs(float mps) { headingMinSpeedMs_ = mps; }

private:
    void updateQuaternion(float gx, float gy, float gz, float ax, float ay, float az,
                          float dt);
    void quaternionToEuler(float& roll, float& pitch, float& yaw) const;
    void updateQuality(uint32_t now);

    /**
     * @brief Guards headingDeg_/attitude_ against the three tasks that touch
     *        them: updateImu() (IMU task, ~100 Hz), updateGps() (GPS task,
     *        on each fix) and updateDisplayHeading() (navigation task, which
     *        reads headingDeg_ and attitude_.quality via headingUsable() to
     *        decide whether to move the drawn heading at all). All three
     *        used to run with no lock despite AppController pinning IMU,
     *        GPS and navigation tasks to the same core, where real
     *        preemption between them is possible mid-update - unlike
     *        SystemState, which every caller of attitude() outside this
     *        file actually goes through (this class's own attitude() copy
     *        is only read from within AppController, right after
     *        updateImu()/updateGps(), to republish into SystemState).
     *        reset()/setImuAvailable()/setHeadingMinSpeedMs() are not
     *        guarded: all three only ever run once, at boot, before any of
     *        these tasks exist yet.
     */
    bool lock() const;
    void unlock() const;
    void* mutex_ = nullptr;   ///< SemaphoreHandle_t, opaque here.

    /// RAII guard so a function with several early returns (updateImu() in
    /// particular) cannot accidentally leave the mutex held.
    class ScopedLock {
    public:
        explicit ScopedLock(const SensorFusion* self) : self_(self), held_(self->lock()) {}
        ~ScopedLock() {
            if (held_) {
                self_->unlock();
            }
        }
        ScopedLock(const ScopedLock&)            = delete;
        ScopedLock& operator=(const ScopedLock&) = delete;
        bool held() const { return held_; }

    private:
        const SensorFusion* self_;
        bool held_;
    };

    // Mahony filter state: attitude quaternion plus the integral of the
    // accelerometer error, which slowly cancels residual gyro bias.
    float q0_ = 1.0f, q1_ = 0.0f, q2_ = 0.0f, q3_ = 0.0f;
    float integralX_ = 0.0f, integralY_ = 0.0f, integralZ_ = 0.0f;

    bool     imuAvailable_   = false;
    bool     initialised_    = false;
    uint32_t lastImuMs_      = 0;

    /// Yaw straight from the quaternion, only used as a delta source.
    float previousYawDeg_ = 0.0f;
    bool  haveYaw_        = false;

    /// The absolute heading estimate, disciplined by GPS.
    float headingDeg_       = 0.0f;
    bool  headingLocked_    = false;
    uint32_t lastDisciplineMs_ = 0;
    uint8_t  gpsLockSamples_   = 0;
    uint32_t disciplineCount_  = 0;

    /// Rolling average of recent GPS courses, used at slow walking speeds
    /// where a single course reading is too noisy to trust.
    float    courseAverageDeg_ = 0.0f;
    bool     haveCourseAverage_ = false;

    float displayHeadingDeg_ = 0.0f;

    /// Low-passed accelerometer magnitude, for the motion detector.
    float accelMagFiltered_ = 1.0f;

    float headingMinSpeedMs_ = config::HEADING_GPS_MIN_SPEED_MS;

    AttitudeData attitude_{};
};

}  // namespace sensors
}  // namespace ts
