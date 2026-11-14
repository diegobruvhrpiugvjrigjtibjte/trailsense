#include "wifi/TimeSyncManager.h"

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

#include <cstdio>
#include <cstring>
#include <ctime>

#include "Config.h"
#include "core/EventBus.h"
#include "utils/Logger.h"
#include "wifi/WiFiManager.h"

namespace ts {
namespace net {
namespace {

constexpr const char* kTag = "NTP";

/// Anything before 2024 means SNTP has not answered yet, whatever the clock
/// happens to read.
constexpr time_t kMinPlausibleUtc = 1704067200;

constexpr uint32_t kLockTimeoutMs = 200;

SemaphoreHandle_t asSem(void* p) {
    return static_cast<SemaphoreHandle_t>(p);
}

}  // namespace

TimeSyncManager& TimeSyncManager::instance() {
    static TimeSyncManager inst;
    return inst;
}

bool TimeSyncManager::lock() const {
    if (mutex_ == nullptr) {
        return false;
    }
    return xSemaphoreTake(asSem(mutex_), pdMS_TO_TICKS(kLockTimeoutMs)) == pdTRUE;
}

void TimeSyncManager::unlock() const {
    if (mutex_ != nullptr) {
        xSemaphoreGive(asSem(mutex_));
    }
}

bool TimeSyncManager::begin() {
    if (mutex_ == nullptr) {
        mutex_ = xSemaphoreCreateMutex();
    }
    state_ = State::Idle;
    lastError_[0] = '\0';
    return true;
}

void TimeSyncManager::applyTimezone(const char* posixTz) {
    timeutil::setTimezone(posixTz);
    // Re-arm the SNTP client with the new zone. configTzTime is idempotent and
    // does not block; it only configures the background client.
    configTzTime(timeutil::timezoneString(), config::NTP_SERVER_1, config::NTP_SERVER_2);
}

bool TimeSyncManager::requestSync() {
    if (!WiFiManager::instance().isConnected()) {
        if (lock()) {
            std::snprintf(lastError_, sizeof(lastError_), "Wi-Fi non connesso");
            state_ = State::Failed;
            unlock();
        }
        return false;
    }
    if (state() == State::Waiting) {
        return true;
    }

    // configTzTime starts the ESP-IDF SNTP client in the background. There is
    // deliberately no blocking wait here: tick() polls for the result instead,
    // so an unreachable server costs nothing but a timeout.
    configTzTime(timeutil::timezoneString(), config::NTP_SERVER_1, config::NTP_SERVER_2);

    if (lock()) {
        state_        = State::Waiting;
        requestedMs_  = millis();
        lastError_[0] = '\0';
        unlock();
    }
    TS_LOGI(kTag, "sync requested from %s", config::NTP_SERVER_1);
    return true;
}

void TimeSyncManager::tick() {
    if (state() != State::Waiting) {
        return;
    }

    const time_t now = time(nullptr);
    if (now >= kMinPlausibleUtc) {
        if (lock()) {
            state_       = State::Synced;
            lastSyncUtc_ = static_cast<uint32_t>(now);
            lastSyncMs_  = millis();
            unlock();
        }

        // force = true: NTP outranks every other source, so it may overwrite a
        // GPS-derived time that TimeUtils would otherwise protect.
        timeutil::setUtc(now, timeutil::TimeSource::NTP, true);

        TS_LOGI(kTag, "clock synchronised (utc=%lu)",
                static_cast<unsigned long>(lastSyncUtc_));
        core::EventBus::instance().publish(core::EventType::TimeSynced);
        core::EventBus::instance().setAlert(core::kAlertTimeUnset, false);
        return;
    }

    if (millis() - requestedMs_ > config::NTP_TIMEOUT_MS) {
        if (lock()) {
            state_ = State::Failed;
            std::snprintf(lastError_, sizeof(lastError_), "Nessuna risposta NTP");
            unlock();
        }
        TS_LOGW(kTag, "sync timed out after %lu ms",
                static_cast<unsigned long>(config::NTP_TIMEOUT_MS));
    }
}

TimeSyncManager::State TimeSyncManager::state() const {
    if (!lock()) {
        return state_;
    }
    const State s = state_;
    unlock();
    return s;
}

uint32_t TimeSyncManager::lastSyncUtc() const {
    if (!lock()) {
        return lastSyncUtc_;
    }
    const uint32_t v = lastSyncUtc_;
    unlock();
    return v;
}

uint32_t TimeSyncManager::lastSyncMs() const {
    if (!lock()) {
        return lastSyncMs_;
    }
    const uint32_t v = lastSyncMs_;
    unlock();
    return v;
}

void TimeSyncManager::lastError(char* out, size_t outSize) const {
    if (out == nullptr || outSize == 0) {
        return;
    }
    out[0] = '\0';
    if (!lock()) {
        return;
    }
    std::strncpy(out, lastError_, outSize - 1);
    out[outSize - 1] = '\0';
    unlock();
}

}  // namespace net
}  // namespace ts
