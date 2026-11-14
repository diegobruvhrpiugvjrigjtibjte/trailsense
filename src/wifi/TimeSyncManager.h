/**
 * @file TimeSyncManager.h
 * @brief NTP time synchronisation over WiFi.
 *
 * The clock has three possible sources, in order of accuracy: NTP, GPS, and
 * whatever the user last set by hand. TimeUtils enforces the precedence; this
 * class only supplies the NTP half, asynchronously, so a slow or unreachable
 * server cannot stall the WiFi task.
 */

#pragma once

#include <cstddef>
#include <cstdint>

#include "utils/TimeUtils.h"

namespace ts {
namespace net {

class TimeSyncManager {
public:
    enum class State : uint8_t {
        Idle = 0,
        Waiting,   ///< Request issued, waiting for the SNTP client.
        Synced,
        Failed,
    };

    static TimeSyncManager& instance();

    bool begin();

    /**
     * @brief Kick off a sync. Requires an active WiFi connection.
     * @return false if WiFi is down or a sync is already running.
     */
    bool requestSync();

    /// Drive the state machine. Call from the WiFi task.
    void tick();

    State    state() const;
    bool     isSynced() const { return state() == State::Synced; }
    uint32_t lastSyncUtc() const;
    uint32_t lastSyncMs() const;
    /// Copies into @p out rather than returning a pointer to internal
    /// storage, so a reader can never observe a partially-written string
    /// while tick() is mid-snprintf on the WiFi task.
    void lastError(char* out, size_t outSize) const;

    /// Apply a timezone change to the SNTP client as well as to TimeUtils.
    void applyTimezone(const char* posixTz);

private:
    TimeSyncManager() = default;

    /// requestSync() runs on the UI task (WiFiScreen's "sync now" button)
    /// while tick() runs on the WiFi task, both writing state_/requestedMs_/
    /// lastError_ - previously with no lock between them at all, unlike
    /// every sibling manager touched from more than one task.
    bool lock() const;
    void unlock() const;

    void* mutex_ = nullptr;   ///< SemaphoreHandle_t, opaque here.

    State    state_       = State::Idle;
    uint32_t requestedMs_ = 0;
    uint32_t lastSyncUtc_ = 0;
    uint32_t lastSyncMs_  = 0;
    char     lastError_[32] = {0};
};

}  // namespace net
}  // namespace ts
