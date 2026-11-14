/**
 * @file StorageManager.h
 * @brief LittleFS mounting, free-space accounting and cross-task serialisation.
 *
 * ---------------------------------------------------------------------------
 *  NEVER FORMATS WITHOUT PERMISSION
 * ---------------------------------------------------------------------------
 *  begin() mounts with formatOnFail = false. If the filesystem is damaged the
 *  device comes up with storage disabled and says so on the Diagnostics
 *  screen; formatting is a separate, explicitly confirmed action. Auto-format
 *  would silently destroy every recorded track the moment a single sector went
 *  bad, which is the worst possible response to a recoverable fault.
 *
 * ---------------------------------------------------------------------------
 *  SERIALISATION
 * ---------------------------------------------------------------------------
 *  The storage task writes track points while the UI task may be listing files
 *  or reading a track for display. LittleFS is not re-entrant across those, so
 *  every access goes through the mutex, normally via the Lock RAII helper.
 */

#pragma once

#include <cstddef>
#include <cstdint>

namespace ts {
namespace storage {

class StorageManager {
public:
    static StorageManager& instance();

    /// Mount LittleFS and create the directory layout. Never formats.
    bool begin();

    bool isMounted() const { return mounted_; }

    /// True when the mount failed and only a format can recover it.
    bool needsFormat() const { return mountFailed_; }

    /**
     * @brief Format the partition and remount. Destroys everything.
     * Only ever called from a confirmed user action on the Diagnostics screen.
     */
    bool formatAndMount();

    uint64_t totalBytes() const;
    uint64_t usedBytes() const;
    uint64_t freeBytes() const;
    uint8_t  usedPercent() const;

    /// True if at least @p bytes are free, with the safety reserve honoured.
    bool hasFreeSpace(uint32_t bytes) const;

    /// True when free space has fallen below STORAGE_MIN_FREE_BYTES.
    bool isLowOnSpace() const;

    /// Create /tracks, /exp and /envlog if they are missing.
    bool ensureDirectories();

    /**
     * @brief Allocate the next track id. Monotonic across reboots via NVS, so
     *        two tracks can never collide even after a factory reset of the
     *        filesystem alone.
     */
    uint32_t nextTrackId();

    /// Current value of the id counter without consuming one.
    uint32_t peekTrackId() const;

    /// RAII lock over the filesystem. Always check held() before touching it.
    class Lock {
    public:
        explicit Lock(uint32_t timeoutMs = 0);
        ~Lock();
        Lock(const Lock&)            = delete;
        Lock& operator=(const Lock&) = delete;
        bool held() const { return held_; }

    private:
        bool held_;
    };

    /// Diagnostics counters.
    uint32_t lockTimeouts() const;
    uint32_t writeErrors() const { return writeErrors_; }
    void     noteWriteError() { ++writeErrors_; }

private:
    StorageManager() = default;

    static bool takeMutex(uint32_t timeoutMs);
    static void giveMutex();

    bool     mounted_     = false;
    bool     mountFailed_ = false;
    uint32_t writeErrors_ = 0;
};

/// Default timeout callers wait for the filesystem mutex.
constexpr uint32_t STORAGE_LOCK_TIMEOUT_MS = 3000;

}  // namespace storage
}  // namespace ts
