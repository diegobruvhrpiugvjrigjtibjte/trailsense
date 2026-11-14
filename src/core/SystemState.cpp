#include "core/SystemState.h"

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

#include "utils/Logger.h"

namespace ts {
namespace core {
namespace {

constexpr const char* kTag = "STATE";

/// Deliberately short: every critical section here is a struct copy. If a
/// caller cannot get in within 50 ms something is very wrong, and blocking
/// longer would only spread the problem to another task.
constexpr uint32_t kLockTimeoutMs = 50;

SemaphoreHandle_t asSem(void* p) {
    return static_cast<SemaphoreHandle_t>(p);
}

}  // namespace

SystemState& SystemState::instance() {
    static SystemState inst;
    return inst;
}

bool SystemState::begin() {
    if (mutex_ != nullptr) {
        return true;
    }
    mutex_ = xSemaphoreCreateMutex();
    if (mutex_ == nullptr) {
        TS_LOGE(kTag, "mutex allocation failed");
        return false;
    }
    return true;
}

bool SystemState::lock() const {
    if (mutex_ == nullptr) {
        return false;
    }
    return xSemaphoreTake(asSem(mutex_), pdMS_TO_TICKS(kLockTimeoutMs)) == pdTRUE;
}

void SystemState::unlock() const {
    if (mutex_ != nullptr) {
        xSemaphoreGive(asSem(mutex_));
    }
}

// A publish that cannot get the lock is dropped rather than retried: the
// producer will publish a fresher value on its next cycle anyway, and blocking
// a sensor task to store a value that is about to be superseded helps nobody.
#define TS_PUBLISH(member, value)   \
    do {                            \
        if (!lock()) return;        \
        member = value;             \
        unlock();                   \
    } while (0)

// A read that cannot get the lock returns the default-constructed value, whose
// `valid` flag is false. Consumers already handle invalid data, so they degrade
// correctly instead of seeing a torn struct.
#define TS_READ(type, member)       \
    do {                            \
        if (!lock()) return type{}; \
        type copy = member;         \
        unlock();                   \
        return copy;                \
    } while (0)

void SystemState::publishEnvironment(const sensors::EnvironmentData& data) {
    TS_PUBLISH(environment_, data);
}

sensors::EnvironmentData SystemState::environment() const {
    TS_READ(sensors::EnvironmentData, environment_);
}

void SystemState::publishImu(const sensors::ImuSample& sample) {
    TS_PUBLISH(imu_, sample);
}

sensors::ImuSample SystemState::imu() const {
    TS_READ(sensors::ImuSample, imu_);
}

void SystemState::publishAttitude(const sensors::AttitudeData& attitude) {
    TS_PUBLISH(attitude_, attitude);
}

sensors::AttitudeData SystemState::attitude() const {
    TS_READ(sensors::AttitudeData, attitude_);
}

void SystemState::publishGps(const gps::GPSFix& fix) {
    TS_PUBLISH(gpsFix_, fix);
}

gps::GPSFix SystemState::gpsFix() const {
    TS_READ(gps::GPSFix, gpsFix_);
}

void SystemState::publishGpsStats(const gps::GPSStats& stats) {
    TS_PUBLISH(gpsStats_, stats);
}

gps::GPSStats SystemState::gpsStats() const {
    TS_READ(gps::GPSStats, gpsStats_);
}

void SystemState::publishRecording(const nav::RecordingStatus& status) {
    TS_PUBLISH(recording_, status);
}

nav::RecordingStatus SystemState::recording() const {
    TS_READ(nav::RecordingStatus, recording_);
}

void SystemState::publishNavigation(const nav::NavigationStatus& status) {
    TS_PUBLISH(navigation_, status);
}

nav::NavigationStatus SystemState::navigation() const {
    TS_READ(nav::NavigationStatus, navigation_);
}

void SystemState::publishWiFi(const net::WiFiStatus& status) {
    TS_PUBLISH(wifi_, status);
}

net::WiFiStatus SystemState::wifi() const {
    TS_READ(net::WiFiStatus, wifi_);
}

void SystemState::publishBattery(const sensors::BatteryData& data) {
    TS_PUBLISH(battery_, data);
}

sensors::BatteryData SystemState::battery() const {
    TS_READ(sensors::BatteryData, battery_);
}

void SystemState::publishHealth(const SystemHealth& health) {
    TS_PUBLISH(health_, health);
}

SystemHealth SystemState::health() const {
    TS_READ(SystemHealth, health_);
}

#undef TS_PUBLISH
#undef TS_READ

void SystemState::setCapabilities(const Capabilities& caps) {
    // Written exactly once, during boot, before any task starts.
    capabilities_ = caps;
    TS_LOGI(kTag,
            "capabilities: display=%d storage=%d psram=%d env=%d imu=%d gps=%d wifi=%d",
            caps.display, caps.storage, caps.psram, caps.envSensor, caps.imu,
            caps.gps, caps.wifi);
}

}  // namespace core
}  // namespace ts
