#include "storage/StorageManager.h"

#include <Arduino.h>
#include <LittleFS.h>
#include <Preferences.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

#include "Config.h"
#include "utils/Logger.h"

namespace ts {
namespace storage {
namespace {

constexpr const char* kTag = "FS";

SemaphoreHandle_t g_mutex = nullptr;
uint32_t          g_lockTimeouts = 0;

/// Never let the filesystem fill completely: LittleFS needs free blocks to
/// perform its own garbage collection, and a 100% full volume can fail to
/// delete files, which would trap the user with no way to make room.
constexpr uint32_t kReserveBytes = 64 * 1024;

constexpr const char* kNvsKeyNextId = "nextTrackId";

}  // namespace

StorageManager& StorageManager::instance() {
    static StorageManager inst;
    return inst;
}

bool StorageManager::takeMutex(uint32_t timeoutMs) {
    if (g_mutex == nullptr) {
        return false;
    }
    const uint32_t ms = (timeoutMs == 0) ? STORAGE_LOCK_TIMEOUT_MS : timeoutMs;
    if (xSemaphoreTake(g_mutex, pdMS_TO_TICKS(ms)) == pdTRUE) {
        return true;
    }
    ++g_lockTimeouts;
    return false;
}

void StorageManager::giveMutex() {
    if (g_mutex != nullptr) {
        xSemaphoreGive(g_mutex);
    }
}

StorageManager::Lock::Lock(uint32_t timeoutMs) : held_(false) {
    held_ = StorageManager::takeMutex(timeoutMs);
}

StorageManager::Lock::~Lock() {
    if (held_) {
        StorageManager::giveMutex();
    }
}

bool StorageManager::begin() {
    if (g_mutex == nullptr) {
        g_mutex = xSemaphoreCreateMutex();
        if (g_mutex == nullptr) {
            TS_LOGE(kTag, "mutex allocation failed");
            return false;
        }
    }

    // formatOnFail = false. See the header for why this matters.
    if (!LittleFS.begin(false, "/littlefs", 10, config::FS_PARTITION_LABEL)) {
        mounted_     = false;
        mountFailed_ = true;
        TS_LOGE(kTag, "LittleFS mount FAILED on partition '%s' - storage disabled",
                config::FS_PARTITION_LABEL);
        return false;
    }

    mounted_     = true;
    mountFailed_ = false;

    if (!ensureDirectories()) {
        TS_LOGW(kTag, "could not create all directories");
    }

    TS_LOGI(kTag, "LittleFS mounted: %lu KB used of %lu KB",
            static_cast<unsigned long>(usedBytes() / 1024),
            static_cast<unsigned long>(totalBytes() / 1024));
    return true;
}

bool StorageManager::formatAndMount() {
    TS_LOGW(kTag, "formatting LittleFS - all stored data will be lost");

    // Unmounting out from under a concurrent write is worse than the usual
    // unsynchronised read/write pair every other LittleFS caller already
    // avoids via this same lock - held for the whole format+remount, not
    // just the acquire, since that is exactly the window nothing else may
    // touch the filesystem in.
    Lock lock(STORAGE_LOCK_TIMEOUT_MS);
    if (!lock.held()) {
        TS_LOGE(kTag, "format: filesystem busy, not formatting");
        return false;
    }

    LittleFS.end();
    if (!LittleFS.format()) {
        TS_LOGE(kTag, "format failed");
        mounted_     = false;
        mountFailed_ = true;
        return false;
    }
    if (!LittleFS.begin(false, "/littlefs", 10, config::FS_PARTITION_LABEL)) {
        TS_LOGE(kTag, "mount after format failed");
        mounted_     = false;
        mountFailed_ = true;
        return false;
    }

    mounted_     = true;
    mountFailed_ = false;
    ensureDirectories();
    TS_LOGI(kTag, "format complete, %lu KB available",
            static_cast<unsigned long>(freeBytes() / 1024));
    return true;
}

bool StorageManager::ensureDirectories() {
    if (!mounted_) {
        return false;
    }
    bool ok = true;
    const char* dirs[] = {config::PATH_TRACKS, config::PATH_EXPERIMENTS,
                          config::PATH_ENVLOGS};
    for (const char* dir : dirs) {
        if (LittleFS.exists(dir)) {
            continue;
        }
        if (!LittleFS.mkdir(dir)) {
            TS_LOGW(kTag, "mkdir %s failed", dir);
            ok = false;
        }
    }
    return ok;
}

uint64_t StorageManager::totalBytes() const {
    return mounted_ ? LittleFS.totalBytes() : 0;
}

uint64_t StorageManager::usedBytes() const {
    return mounted_ ? LittleFS.usedBytes() : 0;
}

uint64_t StorageManager::freeBytes() const {
    if (!mounted_) {
        return 0;
    }
    const uint64_t total = LittleFS.totalBytes();
    const uint64_t used  = LittleFS.usedBytes();
    return (total > used) ? (total - used) : 0;
}

uint8_t StorageManager::usedPercent() const {
    const uint64_t total = totalBytes();
    if (total == 0) {
        return 0;
    }
    return static_cast<uint8_t>((usedBytes() * 100ULL) / total);
}

bool StorageManager::hasFreeSpace(uint32_t bytes) const {
    const uint64_t available = freeBytes();
    if (available <= kReserveBytes) {
        return false;
    }
    return (available - kReserveBytes) >= static_cast<uint64_t>(bytes);
}

bool StorageManager::isLowOnSpace() const {
    return freeBytes() < config::STORAGE_MIN_FREE_BYTES;
}

uint32_t StorageManager::nextTrackId() {
    Preferences prefs;
    if (!prefs.begin(config::NVS_NAMESPACE_SYS, false)) {
        // NVS unavailable: fall back to something time-based rather than
        // returning a colliding zero.
        TS_LOGW(kTag, "NVS unavailable, deriving track id from uptime");
        return millis();
    }
    const uint32_t id = prefs.getULong(kNvsKeyNextId, 1);
    prefs.putULong(kNvsKeyNextId, id + 1);
    prefs.end();
    return id;
}

uint32_t StorageManager::lockTimeouts() const {
    return g_lockTimeouts;
}

uint32_t StorageManager::peekTrackId() const {
    Preferences prefs;
    if (!prefs.begin(config::NVS_NAMESPACE_SYS, true)) {
        return 0;
    }
    const uint32_t id = prefs.getULong(kNvsKeyNextId, 1);
    prefs.end();
    return id;
}

}  // namespace storage
}  // namespace ts
