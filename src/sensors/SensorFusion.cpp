#include "sensors/SensorFusion.h"

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

#include <cmath>

#include "Config.h"
#include "navigation/NavigationMath.h"
#include "utils/Logger.h"
#include "utils/MathUtils.h"

namespace ts {
namespace sensors {
namespace {

constexpr const char* kTag = "FUSE";
constexpr uint32_t kLockTimeoutMs = 20;

SemaphoreHandle_t asSem(void* p) {
    return static_cast<SemaphoreHandle_t>(p);
}

/// Integration step bounds. A scheduling hiccup must not inject a 2 second
/// step into the quaternion integrator.
constexpr float kMinDt = 0.001f;
constexpr float kMaxDt = 0.100f;

/// Accelerometer magnitude must be within this of 1 g for the gravity
/// correction to be applied. Under acceleration (a stumble, a swinging arm)
/// the measured vector is not gravity, and using it would tilt the estimate.
constexpr float kGravityTrustBandG = 0.25f;

/// Motion detector: how far the filtered acceleration magnitude may sit from
/// 1 g, or the gyro rate from zero, before the device counts as moving.
constexpr float kMotionAccelThresholdG = 0.06f;
constexpr float kMotionGyroThresholdDps = 8.0f;

/// Blend factor for the running average of GPS course. Slow enough that one
/// bad course reading cannot swing the reference.
constexpr float kCourseAverageAlpha = 0.35f;

/// Heading is Good only if it was disciplined within this window.
constexpr uint32_t kHeadingGoodWindowMs = 8000;

}  // namespace

bool SensorFusion::lock() const {
    if (mutex_ == nullptr) {
        return false;
    }
    return xSemaphoreTake(asSem(mutex_), pdMS_TO_TICKS(kLockTimeoutMs)) == pdTRUE;
}

void SensorFusion::unlock() const {
    if (mutex_ != nullptr) {
        xSemaphoreGive(asSem(mutex_));
    }
}

void SensorFusion::reset() {
    // g_fusion (AppController.cpp) is a plain namespace-scope global, built
    // during static initialisation before FreeRTOS is necessarily ready for
    // xSemaphoreCreateMutex() - unlike this codebase's singletons, whose
    // instance() lazily constructs on first call from task context. reset()
    // is only ever called from AppController::initSensors(), already
    // running as a task, which is what makes creating the mutex here safe.
    if (mutex_ == nullptr) {
        mutex_ = xSemaphoreCreateMutex();
    }

    q0_ = 1.0f;
    q1_ = q2_ = q3_ = 0.0f;
    integralX_ = integralY_ = integralZ_ = 0.0f;

    initialised_       = false;
    haveYaw_           = false;
    headingLocked_     = false;
    gpsLockSamples_    = 0;
    haveCourseAverage_ = false;
    lastImuMs_         = 0;
    lastDisciplineMs_  = 0;
    accelMagFiltered_  = 1.0f;

    attitude_ = AttitudeData{};
    TS_LOGI(kTag, "filter reset");
}

void SensorFusion::setImuAvailable(bool available) {
    if (imuAvailable_ == available) {
        return;
    }
    imuAvailable_ = available;
    if (!available) {
        // Without an IMU the only heading source left is the GPS course, and
        // roll/pitch simply do not exist. Say so rather than reporting zeros
        // as if they were measurements.
        attitude_.rollDeg  = 0.0f;
        attitude_.pitchDeg = 0.0f;
        attitude_.valid    = false;
        TS_LOGW(kTag, "no IMU: heading falls back to GPS course only");
    } else {
        reset();
    }
}

// -----------------------------------------------------------------------------
// Mahony filter
// -----------------------------------------------------------------------------

void SensorFusion::updateQuaternion(float gx, float gy, float gz, float ax, float ay,
                                    float az, float dt) {
    // Gyro rates arrive in deg/s; the quaternion integrator needs rad/s.
    float gxr = static_cast<float>(nav::degToRad(gx));
    float gyr = static_cast<float>(nav::degToRad(gy));
    float gzr = static_cast<float>(nav::degToRad(gz));

    const float accelNorm = std::sqrt(ax * ax + ay * ay + az * az);

    // Only correct with the accelerometer when it is plausibly measuring
    // gravity alone. During linear acceleration the vector is not vertical,
    // and feeding it in would pitch the estimate towards the motion.
    if (accelNorm > 1e-3f && std::fabs(accelNorm - 1.0f) < kGravityTrustBandG) {
        const float axn = ax / accelNorm;
        const float ayn = ay / accelNorm;
        const float azn = az / accelNorm;

        // Gravity direction as predicted by the current attitude.
        const float vx = 2.0f * (q1_ * q3_ - q0_ * q2_);
        const float vy = 2.0f * (q0_ * q1_ + q2_ * q3_);
        const float vz = q0_ * q0_ - q1_ * q1_ - q2_ * q2_ + q3_ * q3_;

        // Error is the cross product of measured and predicted gravity.
        const float ex = ayn * vz - azn * vy;
        const float ey = azn * vx - axn * vz;
        const float ez = axn * vy - ayn * vx;

        if (config::FUSION_MAHONY_KI > 0.0f) {
            integralX_ += config::FUSION_MAHONY_KI * ex * dt;
            integralY_ += config::FUSION_MAHONY_KI * ey * dt;
            integralZ_ += config::FUSION_MAHONY_KI * ez * dt;

            // Clamp the integral so a long period of bad data cannot wind it
            // up into a correction that then takes minutes to unwind.
            const float limit = 0.05f;
            integralX_ = math::clamp(integralX_, -limit, limit);
            integralY_ = math::clamp(integralY_, -limit, limit);
            integralZ_ = math::clamp(integralZ_, -limit, limit);

            gxr += integralX_;
            gyr += integralY_;
            gzr += integralZ_;
        }

        gxr += config::FUSION_MAHONY_KP * ex;
        gyr += config::FUSION_MAHONY_KP * ey;
        gzr += config::FUSION_MAHONY_KP * ez;
    }

    // Integrate the quaternion rate of change.
    const float halfDt = 0.5f * dt;
    const float dq0 = (-q1_ * gxr - q2_ * gyr - q3_ * gzr) * halfDt;
    const float dq1 = (q0_ * gxr + q2_ * gzr - q3_ * gyr) * halfDt;
    const float dq2 = (q0_ * gyr - q1_ * gzr + q3_ * gxr) * halfDt;
    const float dq3 = (q0_ * gzr + q1_ * gyr - q2_ * gxr) * halfDt;

    q0_ += dq0;
    q1_ += dq1;
    q2_ += dq2;
    q3_ += dq3;

    const float norm = std::sqrt(q0_ * q0_ + q1_ * q1_ + q2_ * q2_ + q3_ * q3_);
    if (norm > 1e-9f) {
        const float inv = 1.0f / norm;
        q0_ *= inv;
        q1_ *= inv;
        q2_ *= inv;
        q3_ *= inv;
    } else {
        // Numerically degenerate: restart from identity rather than
        // propagating NaN into every downstream angle.
        q0_ = 1.0f;
        q1_ = q2_ = q3_ = 0.0f;
    }
}

void SensorFusion::quaternionToEuler(float& roll, float& pitch, float& yaw) const {
    // Standard ZYX extraction. Pitch uses asin, whose argument is clamped so
    // that a slightly denormalised quaternion cannot produce NaN at +/-90 deg
    // - the classic gimbal-lock crash.
    const float sinp = math::clamp(2.0f * (q0_ * q2_ - q3_ * q1_), -1.0f, 1.0f);

    roll = static_cast<float>(nav::radToDeg(
        std::atan2(2.0f * (q0_ * q1_ + q2_ * q3_),
                   1.0f - 2.0f * (q1_ * q1_ + q2_ * q2_))));
    pitch = static_cast<float>(nav::radToDeg(std::asin(sinp)));
    yaw = static_cast<float>(nav::radToDeg(
        std::atan2(2.0f * (q0_ * q3_ + q1_ * q2_),
                   1.0f - 2.0f * (q2_ * q2_ + q3_ * q3_))));
}

// -----------------------------------------------------------------------------
// IMU update
// -----------------------------------------------------------------------------

void SensorFusion::updateImu(const ImuSample& sample) {
    if (!imuAvailable_ || !sample.valid) {
        return;
    }

    // RAII: several early returns follow, and a plain lock()/unlock() pair
    // would need repeating before every one of them.
    ScopedLock guard(this);
    if (!guard.held()) {
        return;   // busy this tick: the next sample 10 ms later is not worth blocking for
    }

    if (!initialised_) {
        lastImuMs_   = sample.timestampMs;
        initialised_ = true;
        return;   // no dt yet
    }

    const uint32_t deltaMs = sample.timestampMs - lastImuMs_;
    lastImuMs_ = sample.timestampMs;
    if (deltaMs == 0) {
        return;
    }
    const float dt = math::clamp(static_cast<float>(deltaMs) / 1000.0f, kMinDt, kMaxDt);

    updateQuaternion(sample.gx, sample.gy, sample.gz, sample.ax, sample.ay, sample.az,
                     dt);

    float roll = 0.0f, pitch = 0.0f, yaw = 0.0f;
    quaternionToEuler(roll, pitch, yaw);

    attitude_.rollDeg        = roll;
    attitude_.pitchDeg       = pitch;
    attitude_.yawRelativeDeg = nav::normalizeAngle360(yaw);

    // Propagate the absolute heading by the CHANGE in quaternion yaw. Using
    // the delta rather than the value is what lets the GPS corrections
    // accumulate into headingDeg_ instead of being overwritten every tick.
    if (haveYaw_) {
        const float deltaYaw = nav::angleDifference(previousYawDeg_, yaw);
        headingDeg_ = nav::normalizeAngle360(headingDeg_ + deltaYaw);
    }
    previousYawDeg_ = yaw;
    haveYaw_ = true;

    // Motion detector. Both conditions matter: walking with a steady hand
    // barely disturbs the accelerometer, and a slow pan barely disturbs it
    // either, but between them they catch the cases that count.
    const float accelMag = std::sqrt(sample.ax * sample.ax + sample.ay * sample.ay +
                                     sample.az * sample.az);
    accelMagFiltered_ = math::lowPass(accelMagFiltered_, accelMag, 0.15f);
    const float gyroMag = std::sqrt(sample.gx * sample.gx + sample.gy * sample.gy +
                                    sample.gz * sample.gz);

    attitude_.accelMagnitudeG = accelMagFiltered_;
    attitude_.moving = (std::fabs(accelMagFiltered_ - 1.0f) > kMotionAccelThresholdG) ||
                       (gyroMag > kMotionGyroThresholdDps);

    attitude_.valid       = true;
    attitude_.timestampMs = sample.timestampMs;

    updateQuality(sample.timestampMs);
}

// -----------------------------------------------------------------------------
// GPS discipline
// -----------------------------------------------------------------------------

void SensorFusion::updateGps(const gps::GPSFix& fix) {
    ScopedLock guard(this);
    if (!guard.held()) {
        return;
    }

    const uint32_t now = millis();

    // Every one of these must hold. This is the gate that keeps the firmware
    // from claiming a heading it has no evidence for.
    const bool qualifies = fix.valid &&
                           fix.courseValid &&
                           fix.speedMs >= headingMinSpeedMs_ &&
                           fix.ageMs <= config::GPS_FIX_MAX_AGE_MS &&
                           fix.hdop <= config::GPS_MAX_HDOP;

    if (!qualifies) {
        // Not a failure - just no new information about which way is north.
        // The existing estimate is kept and ages naturally.
        updateQuality(now);
        return;
    }

    // Smooth the course reference. At a slow walk a single course reading can
    // be tens of degrees off; averaging several is what the requirement to
    // "not trust a single course" comes down to.
    if (!haveCourseAverage_) {
        courseAverageDeg_  = fix.courseDeg;
        haveCourseAverage_ = true;
    } else {
        courseAverageDeg_ =
            nav::interpolateAngle(courseAverageDeg_, fix.courseDeg, kCourseAverageAlpha);
    }

    if (gpsLockSamples_ < config::HEADING_GPS_LOCK_SAMPLES) {
        ++gpsLockSamples_;
    }

    if (!headingLocked_) {
        if (gpsLockSamples_ < config::HEADING_GPS_LOCK_SAMPLES) {
            updateQuality(now);
            return;   // still building confidence
        }
        // First lock: snap straight to the reference. There is no previous
        // estimate worth preserving, so a gradual approach would only mean the
        // arrow points the wrong way for several seconds.
        headingDeg_    = courseAverageDeg_;
        headingLocked_ = true;
        TS_LOGI(kTag, "heading locked to GPS course %.0f deg", courseAverageDeg_);
    } else {
        // Already locked: correct a small fraction of the error per update so
        // the map eases round instead of jumping.
        const float error = nav::angleDifference(headingDeg_, courseAverageDeg_);
        headingDeg_ = nav::normalizeAngle360(
            headingDeg_ + error * config::HEADING_GPS_CORRECT_GAIN);
    }

    lastDisciplineMs_ = now;
    ++disciplineCount_;
    updateQuality(now);
}

void SensorFusion::updateQuality(uint32_t now) {
    const uint32_t age =
        headingLocked_ ? (now - lastDisciplineMs_) : UINT32_MAX;

    attitude_.headingAgeMs = age;
    attitude_.headingDeg   = nav::normalizeAngle360(headingDeg_);

    if (!headingLocked_) {
        attitude_.quality      = HeadingQuality::Unavailable;
        attitude_.qualityScore = 0;
        return;
    }

    if (age > config::HEADING_VALID_TIMEOUT_MS) {
        // Held too long without a movement reference. The gyro has been
        // integrating unopposed and the value can no longer be defended.
        attitude_.quality      = HeadingQuality::Stale;
        attitude_.qualityScore = 40;
        return;
    }

    if (age <= kHeadingGoodWindowMs &&
        gpsLockSamples_ >= config::HEADING_GPS_LOCK_SAMPLES) {
        attitude_.quality = HeadingQuality::Good;
        // Score decays linearly across the good window.
        const uint32_t score =
            255U - (age * 55U) / kHeadingGoodWindowMs;
        attitude_.qualityScore = static_cast<uint8_t>(score);
        return;
    }

    attitude_.quality = HeadingQuality::Coarse;
    const uint32_t span = config::HEADING_VALID_TIMEOUT_MS - kHeadingGoodWindowMs;
    const uint32_t into = age - kHeadingGoodWindowMs;
    const uint32_t score = (span > 0) ? (200U - (into * 130U) / span) : 120U;
    attitude_.qualityScore = static_cast<uint8_t>(math::clamp<uint32_t>(score, 60U, 200U));
}

// -----------------------------------------------------------------------------
// Display heading
// -----------------------------------------------------------------------------

AttitudeData SensorFusion::attitude() const {
    // held() is not even checked: whether or not the lock was actually
    // acquired, returning the current attitude_ is correct either way -
    // worst case (a lock timeout) this is the same unguarded copy the field
    // always used to be, not a wrong one.
    ScopedLock guard(this);
    return attitude_;
}

float SensorFusion::updateDisplayHeading(float dtSeconds) {
    ScopedLock guard(this);
    if (!guard.held()) {
        return displayHeadingDeg_;
    }

    const float target = nav::normalizeAngle360(headingDeg_);

    if (!headingUsable()) {
        // Freeze the drawn heading rather than letting an untrustworthy value
        // rotate the map. The UI shows the "heading unreliable" state instead.
        return displayHeadingDeg_;
    }

    displayHeadingDeg_ = nav::smoothAngleTowards(
        displayHeadingDeg_, target, dtSeconds, config::HEADING_DISPLAY_DEADZONE_DEG,
        config::HEADING_DISPLAY_MAX_RATE_DPS, config::HEADING_DISPLAY_SMOOTH_ALPHA);
    return displayHeadingDeg_;
}

bool SensorFusion::headingUsable() const {
    return attitude_.quality == HeadingQuality::Good ||
           attitude_.quality == HeadingQuality::Coarse;
}

}  // namespace sensors
}  // namespace ts
