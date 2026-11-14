/**
 * @file TrackStorage.h
 * @brief Reading, writing, listing and repairing .tsk track files.
 *
 * File naming: /tracks/<id>.tsk, where <id> is the monotonic counter from
 * StorageManager. The user-visible name lives inside the header, so renaming
 * a track never touches the filesystem namespace and a name containing a
 * slash, a NUL or an accented character can never produce an illegal path.
 *
 * ---------------------------------------------------------------------------
 *  CRASH RECOVERY
 * ---------------------------------------------------------------------------
 *  A file being recorded has status Incomplete and a payload CRC of 0. If the
 *  device loses power mid-write, the file survives with those markers plus
 *  possibly a partially written final record.
 *
 *  recoverIncompleteTracks(), run once at boot, finds every such file,
 *  truncates it to a whole number of records, recomputes the statistics and
 *  the CRC from the points that did survive, and marks it Recovered. The user
 *  keeps everything up to the moment of the power loss. Nothing is deleted.
 */

#pragma once

#include <cstddef>
#include <cstdint>

#include "storage/TrackFormat.h"

class Print;

namespace ts {
namespace storage {

/// Everything the track list needs, without opening the point payload.
struct TrackInfo {
    uint32_t id = 0;
    char     name[TRACK_NAME_CAPACITY] = {0};
    char     path[40] = {0};

    uint32_t startUtc    = 0;
    uint32_t endUtc      = 0;
    uint32_t durationSec = 0;
    uint32_t pointCount  = 0;
    float    distanceM   = 0.0f;

    float altMinM    = 0.0f;
    float altMaxM    = 0.0f;
    float speedAvgMs = 0.0f;
    float speedMaxMs = 0.0f;

    double startLat = 0.0;
    double startLon = 0.0;
    double endLat   = 0.0;
    double endLon   = 0.0;

    TrackStatus status   = TrackStatus::Incomplete;
    uint32_t    fileSize = 0;
    bool        valid    = false;
};

class TrackStorage {
public:
    static TrackStorage& instance();

    /// Scan the tracks directory and repair anything left Incomplete.
    bool begin();

    // --- Listing ------------------------------------------------------------

    /**
     * @brief Fill @p out with track metadata, newest first.
     * @return Number of entries written, capped at @p maxEntries.
     */
    uint8_t listTracks(TrackInfo* out, uint8_t maxEntries);

    /// Number of valid .tsk files present.
    uint8_t trackCount();

    /// Look up one track by id.
    bool findTrack(uint32_t id, TrackInfo& out);

    // --- Recording lifecycle ------------------------------------------------

    /**
     * @brief Create a new file with an Incomplete header.
     * @param outPath Receives the path, for the recorder to append to.
     * @return false if storage is unavailable or too full.
     */
    bool createTrack(uint32_t id, const char* name, char* outPath, size_t pathSize);

    /**
     * @brief Append encoded points to an open track file.
     *
     * Opens, appends and closes each time rather than holding a File handle
     * across the whole recording. That costs a few milliseconds per flush and
     * buys a guarantee: LittleFS metadata is consistent between flushes, so a
     * power loss can only ever cost the points still in the RAM buffer.
     */
    bool appendPoints(const char* path, const TrackPointRecord* records, size_t count);

    /**
     * @brief Write the final header: statistics, payload CRC and Complete.
     * @param runningPayloadCrc The CRC accumulated by the recorder while
     *        writing, so the file does not have to be read back to finish it.
     */
    bool finalizeTrack(const char* path, TrackHeader& header,
                       uint32_t runningPayloadCrc);

    // --- Reading ------------------------------------------------------------

    /**
     * @brief Read up to @p maxRecords points starting at @p firstIndex.
     * @return Number of records actually read.
     */
    uint32_t readPoints(const char* path, uint32_t firstIndex,
                        TrackPointRecord* out, uint32_t maxRecords);

    /**
     * @brief Read points thinned by a stride, for a whole-track overview.
     *
     * Reading every point of a 4000-point track to draw an 80 pixel wide map
     * would be pure waste; a stride large enough to yield roughly @p maxRecords
     * samples gives the same picture for a fraction of the I/O.
     */
    uint32_t readPointsStrided(const char* path, TrackPointRecord* out,
                               uint32_t maxRecords, uint32_t totalPoints);

    /// Verify a track end to end: header CRC, size and payload CRC.
    bool verifyTrack(const char* path);

    // --- Management ---------------------------------------------------------

    bool deleteTrack(uint32_t id);
    bool renameTrack(uint32_t id, const char* newName);

    /// Copy a track under a new id and name.
    bool duplicateTrack(uint32_t id, const char* newName, uint32_t& outNewId);

    // --- Recovery -----------------------------------------------------------

    /**
     * @brief Repair every Incomplete file found in the tracks directory.
     * @return Number of files repaired.
     */
    uint8_t recoverIncompleteTracks();

    // --- Export -------------------------------------------------------------

    /**
     * @brief Stream a track to @p out as CSV with a header row.
     * Written record by record so a 4000-point track never needs a buffer.
     */
    bool exportCsv(uint32_t id, Print& out);

    /// Build the path for an id. Always NUL terminates.
    static void buildPath(uint32_t id, char* out, size_t outSize);

private:
    TrackStorage() = default;

    /// Recompute the statistics of a file from its points. Used by recovery.
    bool rebuildStatistics(const char* path, TrackHeader& header);

    // These three were public but, unlike every other method here, never
    // took StorageManager::Lock themselves - every existing call happened
    // to already be inside a caller that held it, which is an easy contract
    // to break by accident (the BLE TRACKS characteristic stack-overflow
    // bug this session started as exactly this kind of "looked safe to call
    // directly" mistake). Private keeps them reachable only from call sites
    // in this file that are already known to hold the lock.
    bool writeHeader(const char* path, TrackHeader& header);
    bool readHeader(const char* path, TrackHeader& out);
    bool computePayloadCrc(const char* path, uint32_t pointCount, uint32_t& outCrc);

    uint8_t cachedCount_ = 0;
};

}  // namespace storage
}  // namespace ts
