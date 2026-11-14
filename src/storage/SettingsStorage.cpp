#include "storage/SettingsStorage.h"

#include <Arduino.h>
#include <LittleFS.h>

#include <cstring>

#include "storage/CRC.h"
#include "storage/StorageManager.h"
#include "utils/Logger.h"

namespace ts {
namespace storage {
namespace {
constexpr const char* kTag = "CFG";
/// Written alongside the live file so a power loss during save cannot destroy
/// both copies at once.
constexpr const char* kTempPath = "/settings.tmp";
}  // namespace

SettingsStorage& SettingsStorage::instance() {
    static SettingsStorage inst;
    return inst;
}

uint32_t SettingsStorage::computeCrc(const Settings& s) {
    // Everything except the trailing crc32 field itself.
    return crc::crc32(&s, sizeof(Settings) - sizeof(uint32_t));
}

void SettingsStorage::applyDefaults() {
    settings_ = Settings{};
    settings_.size = static_cast<uint16_t>(sizeof(Settings));
    std::strncpy(settings_.timezone, config::DEFAULT_TZ_POSIX,
                 sizeof(settings_.timezone) - 1);
    settings_.timezone[sizeof(settings_.timezone) - 1] = '\0';
    settings_.logLevel = static_cast<uint8_t>(TS_LOG_LEVEL);
}

bool SettingsStorage::begin() {
    applyDefaults();
    loaded_ = false;

    // Every other LittleFS access in the app goes through this lock (see
    // StorageManager.h) - this one used to be the one exception, racing
    // unguarded against TrackStorage's own reads/writes on a different task
    // for every open()/read()/write()/rename() below.
    StorageManager::Lock lock(STORAGE_LOCK_TIMEOUT_MS);
    if (!lock.held()) {
        TS_LOGW(kTag, "begin: filesystem busy, using defaults for now");
        dirty_ = true;
        dirtySinceMs_ = millis();
        return false;
    }

    File f = LittleFS.open(config::PATH_SETTINGS, "r");
    if (!f) {
        TS_LOGI(kTag, "no settings file: using defaults");
        dirty_ = true;
        dirtySinceMs_ = millis();
        return false;
    }

    Settings stored{};
    const size_t got = f.read(reinterpret_cast<uint8_t*>(&stored), sizeof(stored));
    const size_t fileSize = f.size();
    f.close();

    if (got != sizeof(stored) || fileSize != sizeof(stored)) {
        TS_LOGW(kTag, "settings file is %u bytes, expected %u: using defaults",
                static_cast<unsigned>(fileSize), static_cast<unsigned>(sizeof(stored)));
        return false;
    }
    if (stored.version != config::SETTINGS_VERSION || stored.size != sizeof(Settings)) {
        // A future migration would convert here. For now the defaults win, and
        // the old file is left on disk rather than destroyed.
        TS_LOGW(kTag, "settings version %u/%u, expected %u/%u: using defaults",
                stored.version, stored.size, config::SETTINGS_VERSION,
                static_cast<unsigned>(sizeof(Settings)));
        return false;
    }
    if (computeCrc(stored) != stored.crc32) {
        TS_LOGE(kTag, "settings CRC mismatch: using defaults");
        return false;
    }

    settings_ = stored;
    loaded_   = true;
    dirty_    = false;
    TS_LOGI(kTag, "settings loaded (brightness %u, tz %s)", settings_.brightness,
            settings_.timezone);
    return true;
}

void SettingsStorage::markDirty() {
    if (!dirty_) {
        dirtySinceMs_ = millis();
    }
    dirty_ = true;
}

void SettingsStorage::tick() {
    if (!dirty_) {
        return;
    }
    if (millis() - dirtySinceMs_ < SETTINGS_WRITE_DELAY_MS) {
        return;   // still settling: the user may still be holding a button
    }
    save();
}

bool SettingsStorage::save() {
    settings_.version = config::SETTINGS_VERSION;
    settings_.size    = static_cast<uint16_t>(sizeof(Settings));
    settings_.crc32   = computeCrc(settings_);

    // See begin() for why this needs to be locked: every LittleFS call below
    // used to run unguarded against StorageManager's own mutex, free to
    // interleave with TrackStorage's writes on the storage task (or even
    // formatAndMount() unmounting the filesystem outright) while this task
    // was mid-open()/read()/write()/rename().
    StorageManager::Lock lock(STORAGE_LOCK_TIMEOUT_MS);
    if (!lock.held()) {
        TS_LOGW(kTag, "save: filesystem busy, will retry next tick");
        return false;
    }

    // Skip the write entirely if the bytes on disk already match. Holding a
    // slider then returning it to its original value must not cost an erase.
    File existing = LittleFS.open(config::PATH_SETTINGS, "r");
    if (existing && existing.size() == sizeof(Settings)) {
        Settings onDisk{};
        if (existing.read(reinterpret_cast<uint8_t*>(&onDisk), sizeof(onDisk)) ==
            sizeof(onDisk)) {
            existing.close();
            if (std::memcmp(&onDisk, &settings_, sizeof(Settings)) == 0) {
                dirty_ = false;
                return true;
            }
        } else {
            existing.close();
        }
    } else if (existing) {
        existing.close();
    }

    // Write to a temporary file first, then rename. LittleFS renames are
    // atomic, so an interrupted save leaves the previous settings intact
    // instead of a half-written file that fails its CRC.
    File tmp = LittleFS.open(kTempPath, "w");
    if (!tmp) {
        TS_LOGE(kTag, "cannot open %s for writing", kTempPath);
        return false;
    }
    const size_t written =
        tmp.write(reinterpret_cast<const uint8_t*>(&settings_), sizeof(settings_));
    tmp.close();

    if (written != sizeof(settings_)) {
        TS_LOGE(kTag, "short write: %u of %u bytes", static_cast<unsigned>(written),
                static_cast<unsigned>(sizeof(settings_)));
        LittleFS.remove(kTempPath);
        return false;
    }

    LittleFS.remove(config::PATH_SETTINGS);
    if (!LittleFS.rename(kTempPath, config::PATH_SETTINGS)) {
        TS_LOGE(kTag, "rename failed");
        return false;
    }

    dirty_      = false;
    lastSaveMs_ = millis();
    ++writeCount_;
    TS_LOGD(kTag, "settings written (%lu total)", static_cast<unsigned long>(writeCount_));
    return true;
}

bool SettingsStorage::resetToDefaults() {
    applyDefaults();
    dirty_ = true;
    TS_LOGW(kTag, "settings reset to defaults");
    return save();
}

}  // namespace storage
}  // namespace ts
