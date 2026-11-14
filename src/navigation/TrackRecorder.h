/**
 * @file TrackRecorder.h
 * @brief Adaptive GPS track logging with crash-safe buffering.
 *
 * ---------------------------------------------------------------------------
 *  WHEN A POINT IS RECORDED
 * ---------------------------------------------------------------------------
 *  Not "once per second". Logging on a fixed timer produces a dense cloud of
 *  noise while the user stands still, and misses the corner they turned
 *  between two ticks. A point is written when ANY of these is true:
 *
 *    - MIN_INTERVAL has passed AND at least MIN_DISTANCE has been covered;
 *    - the course has changed by more than COURSE_CHANGE degrees (a corner,
 *      recorded immediately so the drawn track keeps its shape);
 *    - MAX_INTERVAL has passed with nothing else happening (a heartbeat, so a
 *      long rest still leaves evidence in the file).
 *
 *  Below STATIONARY_SPEED only the heartbeat fires. That single rule is what
 *  stops a lunch break from turning into two thousand overlapping points.
 *
 * ---------------------------------------------------------------------------
 *  CRASH SAFETY
 * ---------------------------------------------------------------------------
 *  Points accumulate in a small RAM buffer and are flushed every
 *  TRACK_FLUSH_EVERY_POINTS points or TRACK_FLUSH_INTERVAL_MS, whichever comes
 *  first. Worst case a power loss costs the buffered points - about ten
 *  seconds of walking - and the file that survives is repaired at the next
 *  boot by TrackStorage::recoverIncompleteTracks().
 *
 *  Writing every point immediately would triple the flash wear for no real
 *  gain; buffering the whole track in RAM would risk losing an entire day.
 */

#pragma once

#include <cstddef>
#include <cstdint>

#include "Config.h"
#include "gps/GPSFix.h"
#include "navigation/NavigationTypes.h"
#include "sensors/SensorSnapshot.h"
#include "storage/TrackFormat.h"

namespace ts {
namespace nav {

class TrackRecorder {
public:
    static TrackRecorder& instance();

    bool begin();

    // --- Lifecycle ----------------------------------------------------------

    /**
     * @brief Arm a new recording under @p name.
     *
     * Enters WaitingFix; the file is created and the first point written only
     * once a fix passes the validity gates, so an aborted attempt with no
     * signal leaves nothing behind.
     *
     * @return false if storage is unavailable, too full, or a recording is
     *         already in progress.
     */
    bool start(const char* name);

    bool pause();
    bool resume();

    /// Flush, write the final header and close. The track becomes Complete.
    bool stop();

    /// Abandon the recording and delete the file. Requires UI confirmation.
    bool cancel();

    /// Flag the next recorded point as a user waypoint, and force it to be
    /// recorded immediately rather than waiting for a trigger.
    bool markWaypoint();

    // --- Feeding ------------------------------------------------------------

    /**
     * @brief Offer the latest sensor state. Call at the navigation task rate.
     *
     * Decides whether this instant deserves a point, updates the running
     * statistics and flushes when due. Cheap when nothing needs recording.
     */
    void update(const gps::GPSFix& fix, const sensors::EnvironmentData& env,
                const sensors::AttitudeData& attitude);

    /// Write any buffered points now. Called on pause, stop and low battery.
    bool flush();

    // --- State --------------------------------------------------------------

    RecordingStatus status() const { return status_; }
    bool isRecording() const { return status_.state == RecordingState::Recording; }
    bool isActive() const { return status_.isActive(); }
    const char* filePath() const { return path_; }

private:
    TrackRecorder() = default;

    bool shouldRecord(const gps::GPSFix& fix, uint32_t now, bool& outIsCorner) const;
    bool createFile();
    void appendPoint(const storage::TrackPoint& point);
    void updateStatistics(const storage::TrackPoint& point);
    void resetSession();

    RecordingState stateBeforePause_ = RecordingState::Idle;
    RecordingStatus status_{};

    char path_[40] = {0};
    storage::TrackHeader header_{};

    /// Points staged in RAM between flushes. Zero-initialised so that no
    /// indeterminate byte can ever reach the file, even on a code path that
    /// forgot to fill a record.
    storage::TrackPointRecord buffer_[config::TRACK_FLUSH_EVERY_POINTS] = {};
    uint16_t bufferCount_ = 0;

    /// CRC accumulated across every flushed record, so finalising the file
    /// never has to read the whole thing back.
    uint32_t payloadCrc_ = 0;

    // Trigger state
    uint32_t lastPointMs_    = 0;
    uint32_t lastFlushMs_    = 0;
    double   lastLat_        = 0.0;
    double   lastLon_        = 0.0;
    float    lastCourseDeg_  = 0.0f;
    float    lastAltitudeM_  = 0.0f;
    bool     havePrevious_   = false;
    bool     pendingWaypoint_ = false;
    bool     pendingSegmentStart_ = false;

    // Running statistics
    double   totalDistanceM_ = 0.0;
    double   speedSum_       = 0.0;
    uint32_t speedSamples_   = 0;
    float    lastStatAltitude_ = 0.0f;
    bool     haveStatAltitude_ = false;
    uint32_t startMs_        = 0;
    uint32_t pausedMs_       = 0;
    uint32_t pauseStartedMs_ = 0;
};

}  // namespace nav
}  // namespace ts
