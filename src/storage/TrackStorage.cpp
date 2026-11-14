#include "storage/TrackStorage.h"

#include <Arduino.h>
#include <LittleFS.h>

#include <cmath>
#include <cstdio>
#include <cstring>

#include "Config.h"
#include "navigation/NavigationMath.h"
#include "storage/CRC.h"
#include "storage/StorageManager.h"
#include "utils/Logger.h"
#include "utils/TimeUtils.h"

namespace ts {
namespace storage {
namespace {

constexpr const char* kTag = "TRK";
constexpr const char* kExtension = ".tsk";

/// Records processed per chunk when reading a file back. 16 x 44 = 704 bytes,
/// which sits comfortably on the storage task's stack.
constexpr uint32_t kChunkRecords = 16;

}  // namespace

TrackStorage& TrackStorage::instance() {
    static TrackStorage inst;
    return inst;
}

void TrackStorage::buildPath(uint32_t id, char* out, size_t outSize) {
    if (out == nullptr || outSize == 0) {
        return;
    }
    std::snprintf(out, outSize, "%s/%lu%s", config::PATH_TRACKS,
                  static_cast<unsigned long>(id), kExtension);
}

bool TrackStorage::begin() {
    if (!StorageManager::instance().isMounted()) {
        TS_LOGW(kTag, "storage not mounted: tracks unavailable");
        return false;
    }
    const uint8_t repaired = recoverIncompleteTracks();
    if (repaired > 0) {
        TS_LOGW(kTag, "%u interrupted track(s) recovered", repaired);
    }
    cachedCount_ = trackCount();
    TS_LOGI(kTag, "%u track(s) on disk", cachedCount_);
    return true;
}

// -----------------------------------------------------------------------------
// Header I/O
// -----------------------------------------------------------------------------

bool TrackStorage::readHeader(const char* path, TrackHeader& out) {
    File f = LittleFS.open(path, "r");
    if (!f) {
        return false;
    }
    const size_t got = f.read(reinterpret_cast<uint8_t*>(&out), sizeof(out));
    f.close();

    if (got != sizeof(out)) {
        return false;
    }
    return validateTrackHeader(out);
}

bool TrackStorage::writeHeader(const char* path, TrackHeader& header) {
    finalizeTrackHeader(header);

    // "r+" keeps the payload; "w" would truncate the entire track.
    File f = LittleFS.open(path, "r+");
    if (!f) {
        TS_LOGE(kTag, "cannot open %s to rewrite header", path);
        return false;
    }
    f.seek(0);
    const size_t written =
        f.write(reinterpret_cast<const uint8_t*>(&header), sizeof(header));
    f.close();

    if (written != sizeof(header)) {
        StorageManager::instance().noteWriteError();
        TS_LOGE(kTag, "header write was short on %s", path);
        return false;
    }
    return true;
}

// -----------------------------------------------------------------------------
// Listing
// -----------------------------------------------------------------------------

uint8_t TrackStorage::listTracks(TrackInfo* out, uint8_t maxEntries) {
    if (out == nullptr || maxEntries == 0) {
        return 0;
    }
    StorageManager::Lock lock;
    if (!lock.held() || !StorageManager::instance().isMounted()) {
        return 0;
    }

    File dir = LittleFS.open(config::PATH_TRACKS);
    if (!dir || !dir.isDirectory()) {
        return 0;
    }

    uint8_t count = 0;
    File entry = dir.openNextFile();
    while (entry) {
        if (entry.isDirectory()) {
            entry = dir.openNextFile();
            continue;
        }

        const char* name = entry.name();
        const size_t nameLen = (name != nullptr) ? std::strlen(name) : 0;
        const bool isTrack = nameLen > 4 &&
                             std::strcmp(name + nameLen - 4, kExtension) == 0;
        if (!isTrack) {
            entry = dir.openNextFile();
            continue;
        }

        TrackHeader header;
        const size_t got = entry.read(reinterpret_cast<uint8_t*>(&header), sizeof(header));
        const uint32_t fileSize = static_cast<uint32_t>(entry.size());
        entry.close();

        if (got == sizeof(header) && validateTrackHeader(header) &&
            count < maxEntries) {
            TrackInfo& info = out[count];
            info = TrackInfo{};
            info.id = header.trackId;
            std::memcpy(info.name, header.name, TRACK_NAME_CAPACITY);
            info.name[TRACK_NAME_CAPACITY - 1] = '\0';
            buildPath(header.trackId, info.path, sizeof(info.path));

            info.startUtc    = header.startTimeUtc;
            info.endUtc      = header.endTimeUtc;
            info.durationSec = header.durationSec;
            info.pointCount  = header.pointCount;
            info.distanceM   = static_cast<float>(header.distanceCm) / 100.0f;
            info.altMinM     = static_cast<float>(header.altMinM);
            info.altMaxM     = static_cast<float>(header.altMaxM);
            info.speedAvgMs  = static_cast<float>(header.speedAvgCms) / 100.0f;
            info.speedMaxMs  = static_cast<float>(header.speedMaxCms) / 100.0f;
            info.startLat    = static_cast<double>(header.startLatE7) / 1e7;
            info.startLon    = static_cast<double>(header.startLonE7) / 1e7;
            info.endLat      = static_cast<double>(header.endLatE7) / 1e7;
            info.endLon      = static_cast<double>(header.endLonE7) / 1e7;
            info.status      = static_cast<TrackStatus>(header.status);
            info.fileSize    = fileSize;
            info.valid       = true;
            ++count;
        }

        entry = dir.openNextFile();
    }
    dir.close();

    // Newest first. Insertion sort: at most TRACK_MAX_TRACKS entries, and it
    // costs nothing compared with the file reads that just happened.
    for (uint8_t i = 1; i < count; ++i) {
        TrackInfo key = out[i];
        int8_t j = static_cast<int8_t>(i) - 1;
        while (j >= 0 && out[j].startUtc < key.startUtc) {
            out[j + 1] = out[j];
            --j;
        }
        out[j + 1] = key;
    }

    cachedCount_ = count;
    return count;
}

uint8_t TrackStorage::trackCount() {
    StorageManager::Lock lock;
    if (!lock.held() || !StorageManager::instance().isMounted()) {
        return 0;
    }

    File dir = LittleFS.open(config::PATH_TRACKS);
    if (!dir || !dir.isDirectory()) {
        return 0;
    }

    uint8_t count = 0;
    File entry = dir.openNextFile();
    while (entry && count < 255) {
        const char* name = entry.name();
        const size_t nameLen = (name != nullptr) ? std::strlen(name) : 0;
        if (!entry.isDirectory() && nameLen > 4 &&
            std::strcmp(name + nameLen - 4, kExtension) == 0) {
            ++count;
        }
        entry.close();
        entry = dir.openNextFile();
    }
    dir.close();
    return count;
}

bool TrackStorage::findTrack(uint32_t id, TrackInfo& out) {
    char path[40];
    buildPath(id, path, sizeof(path));

    StorageManager::Lock lock;
    if (!lock.held()) {
        return false;
    }

    TrackHeader header;
    if (!readHeader(path, header)) {
        return false;
    }

    File f = LittleFS.open(path, "r");
    const uint32_t fileSize = f ? static_cast<uint32_t>(f.size()) : 0;
    if (f) {
        f.close();
    }

    out = TrackInfo{};
    out.id = header.trackId;
    std::memcpy(out.name, header.name, TRACK_NAME_CAPACITY);
    out.name[TRACK_NAME_CAPACITY - 1] = '\0';
    std::strncpy(out.path, path, sizeof(out.path) - 1);
    out.path[sizeof(out.path) - 1] = '\0';

    out.startUtc    = header.startTimeUtc;
    out.endUtc      = header.endTimeUtc;
    out.durationSec = header.durationSec;
    out.pointCount  = header.pointCount;
    out.distanceM   = static_cast<float>(header.distanceCm) / 100.0f;
    out.altMinM     = static_cast<float>(header.altMinM);
    out.altMaxM     = static_cast<float>(header.altMaxM);
    out.speedAvgMs  = static_cast<float>(header.speedAvgCms) / 100.0f;
    out.speedMaxMs  = static_cast<float>(header.speedMaxCms) / 100.0f;
    out.startLat    = static_cast<double>(header.startLatE7) / 1e7;
    out.startLon    = static_cast<double>(header.startLonE7) / 1e7;
    out.endLat      = static_cast<double>(header.endLatE7) / 1e7;
    out.endLon      = static_cast<double>(header.endLonE7) / 1e7;
    out.status      = static_cast<TrackStatus>(header.status);
    out.fileSize    = fileSize;
    out.valid       = true;
    return true;
}

// -----------------------------------------------------------------------------
// Recording lifecycle
// -----------------------------------------------------------------------------

bool TrackStorage::createTrack(uint32_t id, const char* name, char* outPath,
                               size_t pathSize) {
    auto& sm = StorageManager::instance();
    if (!sm.isMounted()) {
        TS_LOGE(kTag, "cannot create track: storage not mounted");
        return false;
    }
    if (!sm.hasFreeSpace(config::STORAGE_MIN_FREE_BYTES)) {
        TS_LOGE(kTag, "cannot create track: only %lu KB free",
                static_cast<unsigned long>(sm.freeBytes() / 1024));
        return false;
    }

    char path[40];
    buildPath(id, path, sizeof(path));

    StorageManager::Lock lock;
    if (!lock.held()) {
        return false;
    }

    TrackHeader header;
    initTrackHeader(header, id, name);
    header.startTimeUtc = static_cast<uint32_t>(timeutil::nowUtc());

    File f = LittleFS.open(path, "w");
    if (!f) {
        TS_LOGE(kTag, "cannot create %s", path);
        return false;
    }
    finalizeTrackHeader(header);
    const size_t written =
        f.write(reinterpret_cast<const uint8_t*>(&header), sizeof(header));
    f.close();

    if (written != sizeof(header)) {
        sm.noteWriteError();
        LittleFS.remove(path);
        return false;
    }

    if (outPath != nullptr && pathSize > 0) {
        std::strncpy(outPath, path, pathSize - 1);
        outPath[pathSize - 1] = '\0';
    }
    TS_LOGI(kTag, "created %s for '%s'", path, header.name);
    return true;
}

bool TrackStorage::appendPoints(const char* path, const TrackPointRecord* records,
                                size_t count) {
    if (path == nullptr || records == nullptr || count == 0) {
        return true;   // nothing to do is not a failure
    }

    StorageManager::Lock lock;
    if (!lock.held()) {
        TS_LOGW(kTag, "append timed out waiting for the filesystem");
        return false;
    }

    File f = LittleFS.open(path, "a");
    if (!f) {
        StorageManager::instance().noteWriteError();
        TS_LOGE(kTag, "cannot open %s to append", path);
        return false;
    }

    const size_t bytes = count * sizeof(TrackPointRecord);
    const size_t written =
        f.write(reinterpret_cast<const uint8_t*>(records), bytes);
    f.close();

    if (written != bytes) {
        StorageManager::instance().noteWriteError();
        TS_LOGE(kTag, "append wrote %u of %u bytes", static_cast<unsigned>(written),
                static_cast<unsigned>(bytes));
        return false;
    }
    return true;
}

bool TrackStorage::finalizeTrack(const char* path, TrackHeader& header,
                                 uint32_t runningPayloadCrc) {
    header.payloadCrc32 = runningPayloadCrc;
    header.status       = static_cast<uint8_t>(TrackStatus::Complete);
    header.endTimeUtc   = static_cast<uint32_t>(timeutil::nowUtc());

    StorageManager::Lock lock;
    if (!lock.held()) {
        return false;
    }
    const bool ok = writeHeader(path, header);
    if (ok) {
        TS_LOGI(kTag, "finalised %s: %lu points, %.1f m", path,
                static_cast<unsigned long>(header.pointCount),
                static_cast<double>(header.distanceCm) / 100.0);
    }
    return ok;
}

// -----------------------------------------------------------------------------
// Reading
// -----------------------------------------------------------------------------

uint32_t TrackStorage::readPoints(const char* path, uint32_t firstIndex,
                                  TrackPointRecord* out, uint32_t maxRecords) {
    if (path == nullptr || out == nullptr || maxRecords == 0) {
        return 0;
    }

    StorageManager::Lock lock;
    if (!lock.held()) {
        return 0;
    }

    File f = LittleFS.open(path, "r");
    if (!f) {
        return 0;
    }

    const uint32_t available = trackPointsInFile(f.size());
    if (firstIndex >= available) {
        f.close();
        return 0;
    }

    const uint32_t toRead =
        (firstIndex + maxRecords > available) ? (available - firstIndex) : maxRecords;

    if (!f.seek(trackPointOffset(firstIndex))) {
        f.close();
        return 0;
    }
    const size_t bytes = toRead * sizeof(TrackPointRecord);
    const size_t got   = f.read(reinterpret_cast<uint8_t*>(out), bytes);
    f.close();

    return static_cast<uint32_t>(got / sizeof(TrackPointRecord));
}

uint32_t TrackStorage::readPointsStrided(const char* path, TrackPointRecord* out,
                                         uint32_t maxRecords, uint32_t totalPoints) {
    if (path == nullptr || out == nullptr || maxRecords == 0 || totalPoints == 0) {
        return 0;
    }
    if (totalPoints <= maxRecords) {
        return readPoints(path, 0, out, maxRecords);
    }

    StorageManager::Lock lock;
    if (!lock.held()) {
        return 0;
    }

    File f = LittleFS.open(path, "r");
    if (!f) {
        return 0;
    }
    const uint32_t available = trackPointsInFile(f.size());
    if (available == 0) {
        f.close();
        return 0;
    }

    const uint32_t stride = (available + maxRecords - 1) / maxRecords;
    uint32_t written = 0;

    for (uint32_t i = 0; i < available && written < maxRecords; i += stride) {
        if (!f.seek(trackPointOffset(i))) {
            break;
        }
        if (f.read(reinterpret_cast<uint8_t*>(&out[written]),
                   sizeof(TrackPointRecord)) != sizeof(TrackPointRecord)) {
            break;
        }
        ++written;
    }

    // Always include the final point, so the drawn track really ends where the
    // recording ended rather than at whatever the stride happened to land on.
    if (written > 0 && written < maxRecords && available > 0) {
        if (f.seek(trackPointOffset(available - 1)) &&
            f.read(reinterpret_cast<uint8_t*>(&out[written]),
                   sizeof(TrackPointRecord)) == sizeof(TrackPointRecord)) {
            ++written;
        }
    }

    f.close();
    return written;
}

bool TrackStorage::computePayloadCrc(const char* path, uint32_t pointCount,
                                     uint32_t& outCrc) {
    File f = LittleFS.open(path, "r");
    if (!f) {
        return false;
    }
    if (!f.seek(sizeof(TrackHeader))) {
        f.close();
        return false;
    }

    TrackPointRecord chunk[kChunkRecords];
    uint32_t running = crc::CRC32_INIT;
    uint32_t remaining = pointCount;

    while (remaining > 0) {
        const uint32_t batch = (remaining > kChunkRecords) ? kChunkRecords : remaining;
        const size_t bytes = batch * sizeof(TrackPointRecord);
        if (f.read(reinterpret_cast<uint8_t*>(chunk), bytes) != bytes) {
            f.close();
            return false;
        }
        running = crc::crc32Update(running, chunk, bytes);
        remaining -= batch;
    }

    f.close();
    outCrc = crc::crc32Finalize(running);
    return true;
}

bool TrackStorage::verifyTrack(const char* path) {
    StorageManager::Lock lock;
    if (!lock.held()) {
        return false;
    }

    TrackHeader header;
    if (!readHeader(path, header)) {
        return false;
    }

    File f = LittleFS.open(path, "r");
    if (!f) {
        return false;
    }
    const uint32_t inFile = trackPointsInFile(f.size());
    f.close();

    if (inFile < header.pointCount) {
        TS_LOGW(kTag, "%s claims %lu points but holds %lu", path,
                static_cast<unsigned long>(header.pointCount),
                static_cast<unsigned long>(inFile));
        return false;
    }
    // An in-progress recording legitimately has no payload CRC yet.
    if (header.status == static_cast<uint8_t>(TrackStatus::Incomplete)) {
        return true;
    }

    uint32_t crcValue = 0;
    if (!computePayloadCrc(path, header.pointCount, crcValue)) {
        return false;
    }
    if (crcValue != header.payloadCrc32) {
        TS_LOGE(kTag, "%s payload CRC mismatch", path);
        return false;
    }
    return true;
}

// -----------------------------------------------------------------------------
// Management
// -----------------------------------------------------------------------------

bool TrackStorage::deleteTrack(uint32_t id) {
    char path[40];
    buildPath(id, path, sizeof(path));

    StorageManager::Lock lock;
    if (!lock.held()) {
        return false;
    }
    if (!LittleFS.exists(path)) {
        return false;
    }
    const bool ok = LittleFS.remove(path);
    if (ok) {
        TS_LOGW(kTag, "deleted track %lu", static_cast<unsigned long>(id));
        if (cachedCount_ > 0) {
            --cachedCount_;
        }
    }
    return ok;
}

bool TrackStorage::renameTrack(uint32_t id, const char* newName) {
    char path[40];
    buildPath(id, path, sizeof(path));

    StorageManager::Lock lock;
    if (!lock.held()) {
        return false;
    }

    TrackHeader header;
    if (!readHeader(path, header)) {
        return false;
    }
    setTrackName(header, newName);
    return writeHeader(path, header);
}

bool TrackStorage::duplicateTrack(uint32_t id, const char* newName,
                                  uint32_t& outNewId) {
    char srcPath[40];
    buildPath(id, srcPath, sizeof(srcPath));

    TrackHeader header;
    {
        StorageManager::Lock lock;
        if (!lock.held() || !readHeader(srcPath, header)) {
            return false;
        }
    }

    auto& sm = StorageManager::instance();
    const uint32_t needed =
        sizeof(TrackHeader) + header.pointCount * sizeof(TrackPointRecord);
    if (!sm.hasFreeSpace(needed)) {
        TS_LOGE(kTag, "not enough space to duplicate track %lu",
                static_cast<unsigned long>(id));
        return false;
    }

    outNewId = sm.nextTrackId();
    char dstPath[40];
    buildPath(outNewId, dstPath, sizeof(dstPath));

    StorageManager::Lock lock;
    if (!lock.held()) {
        return false;
    }

    File src = LittleFS.open(srcPath, "r");
    File dst = LittleFS.open(dstPath, "w");
    if (!src || !dst) {
        if (src) src.close();
        if (dst) dst.close();
        return false;
    }

    // Write the new header first, then stream the payload verbatim: the point
    // data is identical, only the identity changes.
    TrackHeader newHeader = header;
    newHeader.trackId = outNewId;
    setTrackName(newHeader, newName);
    finalizeTrackHeader(newHeader);
    dst.write(reinterpret_cast<const uint8_t*>(&newHeader), sizeof(newHeader));

    src.seek(sizeof(TrackHeader));
    uint8_t buffer[512];
    bool ok = true;
    while (src.available() > 0) {
        const size_t got = src.read(buffer, sizeof(buffer));
        if (got == 0) {
            break;
        }
        if (dst.write(buffer, got) != got) {
            ok = false;
            break;
        }
    }

    src.close();
    dst.close();

    if (!ok) {
        LittleFS.remove(dstPath);
        StorageManager::instance().noteWriteError();
        return false;
    }
    TS_LOGI(kTag, "duplicated track %lu as %lu", static_cast<unsigned long>(id),
            static_cast<unsigned long>(outNewId));
    return true;
}

// -----------------------------------------------------------------------------
// Recovery
// -----------------------------------------------------------------------------

bool TrackStorage::rebuildStatistics(const char* path, TrackHeader& header) {
    File f = LittleFS.open(path, "r");
    if (!f) {
        return false;
    }

    const uint32_t whole = trackPointsInFile(f.size());
    if (whole == 0) {
        f.close();
        return false;
    }

    if (!f.seek(sizeof(TrackHeader))) {
        f.close();
        return false;
    }

    TrackPointRecord chunk[kChunkRecords];
    uint32_t running = crc::CRC32_INIT;

    double   totalDistance = 0.0;
    double   speedSum      = 0.0;
    uint16_t speedMax      = 0;
    int16_t  altMin        = 32767;
    int16_t  altMax        = -32768;
    double   prevLat = 0.0, prevLon = 0.0;
    bool     havePrev = false;
    uint32_t firstUtc = 0, lastUtc = 0;
    int32_t  firstLat = 0, firstLon = 0, lastLat = 0, lastLon = 0;
    uint32_t processed = 0;

    while (processed < whole) {
        const uint32_t remaining = whole - processed;
        const uint32_t batch = (remaining > kChunkRecords) ? kChunkRecords : remaining;
        const size_t bytes = batch * sizeof(TrackPointRecord);
        if (f.read(reinterpret_cast<uint8_t*>(chunk), bytes) != bytes) {
            break;
        }
        running = crc::crc32Update(running, chunk, bytes);

        for (uint32_t i = 0; i < batch; ++i) {
            const TrackPointRecord& r = chunk[i];
            const double lat = static_cast<double>(r.latE7) / 1e7;
            const double lon = static_cast<double>(r.lonE7) / 1e7;

            if (processed == 0 && i == 0) {
                firstUtc = r.timestampUtc;
                firstLat = r.latE7;
                firstLon = r.lonE7;
            }
            lastUtc = r.timestampUtc;
            lastLat = r.latE7;
            lastLon = r.lonE7;

            if (havePrev && nav::isValidCoordinate(lat, lon)) {
                totalDistance += nav::haversineDistance(prevLat, prevLon, lat, lon);
            }
            if (nav::isValidCoordinate(lat, lon)) {
                prevLat  = lat;
                prevLon  = lon;
                havePrev = true;
            }

            speedSum += r.speedCms;
            if (r.speedCms > speedMax) {
                speedMax = r.speedCms;
            }
            if (r.altGpsM < altMin) altMin = r.altGpsM;
            if (r.altGpsM > altMax) altMax = r.altGpsM;
        }
        processed += batch;
    }
    f.close();

    if (processed == 0) {
        return false;
    }

    header.pointCount   = processed;
    header.payloadCrc32 = crc::crc32Finalize(running);
    header.distanceCm   = static_cast<uint32_t>(totalDistance * 100.0);
    header.speedAvgCms  = static_cast<uint16_t>(speedSum / processed);
    header.speedMaxCms  = speedMax;
    header.altMinM      = altMin;
    header.altMaxM      = altMax;
    header.startTimeUtc = firstUtc;
    header.endTimeUtc   = lastUtc;
    header.durationSec  = (lastUtc > firstUtc) ? (lastUtc - firstUtc) : 0;
    header.startLatE7   = firstLat;
    header.startLonE7   = firstLon;
    header.endLatE7     = lastLat;
    header.endLonE7     = lastLon;
    return true;
}

uint8_t TrackStorage::recoverIncompleteTracks() {
    StorageManager::Lock lock;
    if (!lock.held() || !StorageManager::instance().isMounted()) {
        return 0;
    }

    File dir = LittleFS.open(config::PATH_TRACKS);
    if (!dir || !dir.isDirectory()) {
        return 0;
    }

    // Collect the paths first: repairing a file while iterating the directory
    // handle is not safe on LittleFS.
    char     paths[config::TRACK_MAX_TRACKS][40];
    uint8_t  candidates = 0;

    File entry = dir.openNextFile();
    while (entry && candidates < config::TRACK_MAX_TRACKS) {
        const char* name = entry.name();
        const size_t nameLen = (name != nullptr) ? std::strlen(name) : 0;
        const bool isTrack = !entry.isDirectory() && nameLen > 4 &&
                             std::strcmp(name + nameLen - 4, kExtension) == 0;
        if (isTrack) {
            TrackHeader header;
            if (entry.read(reinterpret_cast<uint8_t*>(&header), sizeof(header)) ==
                    sizeof(header) &&
                validateTrackHeader(header) &&
                header.status == static_cast<uint8_t>(TrackStatus::Incomplete)) {
                buildPath(header.trackId, paths[candidates], sizeof(paths[0]));
                ++candidates;
            }
        }
        entry.close();
        entry = dir.openNextFile();
    }
    dir.close();

    uint8_t repaired = 0;
    for (uint8_t i = 0; i < candidates; ++i) {
        TrackHeader header;
        if (!readHeader(paths[i], header)) {
            continue;
        }

        // Truncate any partially written trailing record. Without this the
        // payload CRC would cover half a point and never verify again.
        File f = LittleFS.open(paths[i], "r+");
        if (!f) {
            continue;
        }
        const size_t   size  = f.size();
        const uint32_t whole = trackPointsInFile(size);
        const size_t   wanted = trackPointOffset(whole);
        bool needTruncate = (size != wanted);
        f.close();

        if (needTruncate) {
            // LittleFS in Arduino-ESP32 has no truncate(); rewrite the file
            // keeping only whole records.
            File src = LittleFS.open(paths[i], "r");
            File tmp = LittleFS.open("/tracks/.repair", "w");
            if (!src || !tmp) {
                if (src) src.close();
                if (tmp) tmp.close();
                continue;
            }
            uint8_t buffer[512];
            size_t remaining = wanted;
            bool copyOk = true;
            while (remaining > 0) {
                const size_t want = (remaining > sizeof(buffer)) ? sizeof(buffer) : remaining;
                const size_t got  = src.read(buffer, want);
                if (got == 0 || tmp.write(buffer, got) != got) {
                    copyOk = false;
                    break;
                }
                remaining -= got;
            }
            src.close();
            tmp.close();

            if (!copyOk) {
                LittleFS.remove("/tracks/.repair");
                TS_LOGE(kTag, "could not truncate %s", paths[i]);
                continue;
            }
            LittleFS.remove(paths[i]);
            LittleFS.rename("/tracks/.repair", paths[i]);
        }

        if (whole == 0) {
            // The recording was interrupted before a single point landed. An
            // empty track has nothing to offer the user; remove it.
            LittleFS.remove(paths[i]);
            TS_LOGW(kTag, "removed empty interrupted track %s", paths[i]);
            continue;
        }

        if (!rebuildStatistics(paths[i], header)) {
            TS_LOGE(kTag, "statistics rebuild failed for %s", paths[i]);
            continue;
        }
        header.status = static_cast<uint8_t>(TrackStatus::Recovered);
        if (writeHeader(paths[i], header)) {
            ++repaired;
            TS_LOGW(kTag, "recovered %s: %lu points, %.1f m", paths[i],
                    static_cast<unsigned long>(header.pointCount),
                    static_cast<double>(header.distanceCm) / 100.0);
        }
    }

    return repaired;
}

// -----------------------------------------------------------------------------
// Export
// -----------------------------------------------------------------------------

bool TrackStorage::exportCsv(uint32_t id, Print& out) {
    char path[40];
    buildPath(id, path, sizeof(path));

    StorageManager::Lock lock;
    if (!lock.held()) {
        return false;
    }

    TrackHeader header;
    if (!readHeader(path, header)) {
        return false;
    }

    File f = LittleFS.open(path, "r");
    if (!f) {
        return false;
    }
    const uint32_t available = trackPointsInFile(f.size());
    if (!f.seek(sizeof(TrackHeader))) {
        f.close();
        return false;
    }

    out.printf("# TrailSense track export v%u\r\n", TRACK_FORMAT_VERSION);
    out.printf("# id=%lu name=%s points=%lu distance_m=%.2f\r\n",
               static_cast<unsigned long>(header.trackId), header.name,
               static_cast<unsigned long>(available),
               static_cast<double>(header.distanceCm) / 100.0);
    out.print("index,utc_iso,unix_utc,latitude,longitude,alt_gps_m,alt_baro_m,"
              "speed_ms,course_deg,heading_deg,heading_quality,roll_deg,pitch_deg,"
              "pressure_pa,temperature_c,humidity_pct,satellites,hdop,"
              "distance_m,flags\r\n");

    TrackPointRecord chunk[kChunkRecords];
    uint32_t index = 0;
    char isoBuf[24];

    while (index < available) {
        const uint32_t remaining = available - index;
        const uint32_t batch = (remaining > kChunkRecords) ? kChunkRecords : remaining;
        const size_t bytes = batch * sizeof(TrackPointRecord);
        if (f.read(reinterpret_cast<uint8_t*>(chunk), bytes) != bytes) {
            break;
        }

        for (uint32_t i = 0; i < batch; ++i) {
            TrackPoint p;
            decodeTrackPoint(chunk[i], p);
            timeutil::formatIsoUtc(isoBuf, sizeof(isoBuf),
                                   static_cast<time_t>(p.timestampUtc));

            out.printf("%lu,%s,%lu,%.7f,%.7f,%.1f,%.1f,%.2f,%.1f,%.1f,%u,"
                       "%.2f,%.2f,%.2f,%.2f,%.2f,%u,%.1f,%.1f,0x%02X\r\n",
                       static_cast<unsigned long>(index + i), isoBuf,
                       static_cast<unsigned long>(p.timestampUtc),
                       p.latitude, p.longitude,
                       static_cast<double>(p.altitudeGpsM),
                       static_cast<double>(p.altitudeBaroM),
                       static_cast<double>(p.speedMs),
                       static_cast<double>(p.courseDeg),
                       static_cast<double>(p.headingDeg),
                       static_cast<unsigned>(p.headingQuality),
                       static_cast<double>(p.rollDeg),
                       static_cast<double>(p.pitchDeg),
                       static_cast<double>(p.pressurePa),
                       static_cast<double>(p.temperatureC),
                       static_cast<double>(p.humidityPct),
                       static_cast<unsigned>(p.satellites),
                       static_cast<double>(p.hdop),
                       static_cast<double>(p.cumulativeDistanceM),
                       static_cast<unsigned>(p.flags));
        }

        index += batch;
        // Yield between chunks: a 4000-point export takes several seconds and
        // must not starve the sensor tasks or trip the watchdog.
        vTaskDelay(1);
    }

    f.close();
    out.printf("# end, %lu rows\r\n", static_cast<unsigned long>(index));
    return true;
}

}  // namespace storage
}  // namespace ts
