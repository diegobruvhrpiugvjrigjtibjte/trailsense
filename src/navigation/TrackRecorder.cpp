#include "navigation/TrackRecorder.h"

#include <Arduino.h>

#include <cmath>
#include <cstdio>
#include <cstring>

#include "Config.h"
#include "ble/BleInputServer.h"
#include "core/EventBus.h"
#include "navigation/NavigationMath.h"
#include "sensors/BME280Manager.h"
#include "storage/CRC.h"
#include "storage/SettingsStorage.h"
#include "storage/StorageManager.h"
#include "storage/TrackStorage.h"
#include "utils/Logger.h"
#include "utils/TimeUtils.h"

namespace ts {
namespace nav {
namespace {

constexpr const char* kTag = "REC";

/// A corner only counts once the user has actually moved a little; otherwise
/// GPS course noise while standing still would fire the corner trigger
/// continuously.
constexpr float kCornerMinDistanceM = 1.5f;

}  // namespace

const char* recordingStateName(RecordingState state) {
    switch (state) {
        case RecordingState::WaitingFix: return "ATTESA FIX";
        case RecordingState::Recording:  return "REGISTRA";
        case RecordingState::Paused:     return "PAUSA";
        case RecordingState::Stopping:   return "SALVATAGGIO";
        case RecordingState::Error:      return "ERRORE";
        case RecordingState::Idle:
        default:                         return "FERMO";
    }
}

TrackRecorder& TrackRecorder::instance() {
    static TrackRecorder inst;
    return inst;
}

bool TrackRecorder::begin() {
    resetSession();
    return true;
}

void TrackRecorder::resetSession() {
    status_ = RecordingStatus{};
    path_[0] = '\0';
    bufferCount_ = 0;
    payloadCrc_  = crc::CRC32_INIT;

    lastPointMs_   = 0;
    lastFlushMs_   = 0;
    havePrevious_  = false;
    pendingWaypoint_     = false;
    pendingSegmentStart_ = false;

    totalDistanceM_   = 0.0;
    speedSum_         = 0.0;
    speedSamples_     = 0;
    haveStatAltitude_ = false;
    startMs_          = 0;
    pausedMs_         = 0;
    pauseStartedMs_   = 0;
}

// -----------------------------------------------------------------------------
// Lifecycle
// -----------------------------------------------------------------------------

bool TrackRecorder::start(const char* name) {
    if (status_.isActive()) {
        TS_LOGW(kTag, "already recording");
        return false;
    }

    auto& sm = storage::StorageManager::instance();
    if (!sm.isMounted()) {
        std::snprintf(status_.lastError, sizeof(status_.lastError),
                      "Memoria non disponibile");
        status_.state = RecordingState::Error;
        core::EventBus::instance().publish(core::EventType::RecordingFailed);
        return false;
    }
    if (!sm.hasFreeSpace(config::STORAGE_MIN_FREE_BYTES)) {
        std::snprintf(status_.lastError, sizeof(status_.lastError), "Spazio insufficiente");
        status_.state = RecordingState::Error;
        core::EventBus::instance().publish(core::EventType::StorageFull);
        return false;
    }

    resetSession();

    // The name is copied now; the file is created only when the first usable
    // fix arrives, so no empty track is left behind if the user gives up.
    storage::setTrackName(header_, name);
    std::memcpy(status_.name, header_.name, storage::TRACK_NAME_CAPACITY);
    status_.name[storage::TRACK_NAME_CAPACITY - 1] = '\0';

    status_.state    = RecordingState::WaitingFix;
    status_.startUtc = static_cast<uint32_t>(timeutil::nowUtc());
    startMs_         = millis();

    TS_LOGI(kTag, "armed '%s', waiting for a valid fix", status_.name);
    return true;
}

bool TrackRecorder::createFile() {
    auto& sm = storage::StorageManager::instance();
    const uint32_t id = sm.nextTrackId();

    if (!storage::TrackStorage::instance().createTrack(id, status_.name, path_,
                                                       sizeof(path_))) {
        std::snprintf(status_.lastError, sizeof(status_.lastError), "Creazione file fallita");
        status_.state = RecordingState::Error;
        core::EventBus::instance().publish(core::EventType::RecordingFailed);
        return false;
    }

    storage::initTrackHeader(header_, id, status_.name);
    header_.startTimeUtc = static_cast<uint32_t>(timeutil::nowUtc());
    status_.trackId      = id;
    payloadCrc_          = crc::CRC32_INIT;
    lastFlushMs_         = millis();
    return true;
}

bool TrackRecorder::pause() {
    if (status_.state != RecordingState::Recording) {
        return false;
    }
    flush();
    stateBeforePause_ = status_.state;
    status_.state     = RecordingState::Paused;
    pauseStartedMs_   = millis();
    // The next point after resuming starts a new drawing segment, so the map
    // does not connect the two sides of a pause with a straight line through
    // wherever the user was not.
    pendingSegmentStart_ = true;
    TS_LOGI(kTag, "paused at %lu points",
            static_cast<unsigned long>(status_.pointsWritten));
    core::EventBus::instance().publish(core::EventType::RecordingPaused);
    return true;
}

bool TrackRecorder::resume() {
    if (status_.state != RecordingState::Paused) {
        return false;
    }
    // Paused time is excluded from the moving-average speed but kept in the
    // total duration, which is what a walker expects from both numbers.
    pausedMs_ += millis() - pauseStartedMs_;
    status_.state = RecordingState::Recording;
    havePrevious_ = false;   // do not measure distance across the pause
    TS_LOGI(kTag, "resumed");
    core::EventBus::instance().publish(core::EventType::RecordingResumed);
    return true;
}

bool TrackRecorder::stop() {
    if (!status_.isActive()) {
        return false;
    }

    // Armed but never started: nothing was created, so nothing to save.
    if (status_.state == RecordingState::WaitingFix && path_[0] == '\0') {
        TS_LOGI(kTag, "cancelled before the first fix");
        resetSession();
        return true;
    }

    status_.state = RecordingState::Stopping;
    flush();

    header_.pointCount  = status_.pointsWritten;
    header_.durationSec = status_.durationSec;
    header_.distanceCm  = static_cast<uint32_t>(totalDistanceM_ * 100.0);
    header_.speedAvgCms = static_cast<uint16_t>(
        (speedSamples_ > 0) ? ((speedSum_ / speedSamples_) * 100.0) : 0.0);
    header_.speedMaxCms = static_cast<uint16_t>(status_.speedMaxMs * 100.0f);
    header_.altMinM     = static_cast<int16_t>(status_.altMinM);
    header_.altMaxM     = static_cast<int16_t>(status_.altMaxM);

    const bool ok = storage::TrackStorage::instance().finalizeTrack(
        path_, header_, crc::crc32Finalize(payloadCrc_));

    if (ok) {
        TS_LOGI(kTag, "saved '%s': %lu points, %.0f m, %lu s", status_.name,
                static_cast<unsigned long>(status_.pointsWritten), totalDistanceM_,
                static_cast<unsigned long>(status_.durationSec));
        core::EventBus::instance().publish(core::EventType::RecordingStopped);
        ble::BleInputServer::instance().markTracksDirty();
    } else {
        TS_LOGE(kTag, "finalise failed for %s", path_);
        core::EventBus::instance().publish(core::EventType::RecordingFailed);
    }

    const bool wasOk = ok;
    resetSession();
    return wasOk;
}

bool TrackRecorder::cancel() {
    if (!status_.isActive()) {
        return false;
    }
    const uint32_t id = status_.trackId;
    const bool hadFile = (path_[0] != '\0');

    bufferCount_ = 0;   // discard staged points without writing them
    resetSession();

    if (hadFile) {
        // A failed delete (lock contention with a concurrent listTracks()/
        // BLE read, or a LittleFS error) leaves the cancelled file on disk
        // with status still Incomplete, which recoverIncompleteTracks()
        // cannot tell apart from a genuine power loss - it would resurrect
        // exactly the track the user just discarded on the next boot. Log
        // what actually happened instead of claiming success either way.
        if (storage::TrackStorage::instance().deleteTrack(id)) {
            TS_LOGW(kTag, "recording cancelled, track %lu deleted",
                    static_cast<unsigned long>(id));
        } else {
            TS_LOGE(kTag,
                    "recording cancelled but track %lu could not be deleted - "
                    "it will reappear as recovered on next boot",
                    static_cast<unsigned long>(id));
        }
    }
    return true;
}

bool TrackRecorder::markWaypoint() {
    if (status_.state != RecordingState::Recording) {
        return false;
    }
    pendingWaypoint_ = true;
    TS_LOGI(kTag, "waypoint requested");
    return true;
}

// -----------------------------------------------------------------------------
// Trigger logic
// -----------------------------------------------------------------------------

bool TrackRecorder::shouldRecord(const gps::GPSFix& fix, uint32_t now,
                                 bool& outIsCorner) const {
    outIsCorner = false;

    if (!havePrevious_) {
        return true;   // first point of the segment
    }
    if (pendingWaypoint_) {
        return true;   // the user asked for this one explicitly
    }

    const auto& cfg = storage::SettingsStorage::instance().settings();
    const uint32_t elapsed = now - lastPointMs_;

    // Heartbeat: something must land in the file even during a long rest.
    if (elapsed >= config::TRACK_MAX_INTERVAL_MS) {
        return true;
    }
    // Never faster than the configured floor, whatever else happens.
    if (elapsed < cfg.trackMinIntervalMs) {
        return false;
    }

    // Named stepM, not `distance`, so it does not shadow nav::distance().
    const double stepM = nav::haversineDistance(lastLat_, lastLon_,
                                                fix.latitude, fix.longitude);

    // Standing still: only the heartbeat above may fire. This is the rule that
    // keeps GPS wander from becoming a cloud of points.
    if (fix.speedMs < config::TRACK_STATIONARY_SPEED_MS &&
        stepM < static_cast<double>(cfg.trackMinDistanceM)) {
        return false;
    }

    // A real corner deserves its own point immediately, otherwise the drawn
    // track cuts it and the track-back guidance sends the user through it.
    if (fix.courseValid && stepM >= kCornerMinDistanceM) {
        const float turned =
            std::fabs(nav::angleDifference(lastCourseDeg_, fix.courseDeg));
        if (turned >= config::TRACK_COURSE_CHANGE_DEG) {
            outIsCorner = true;
            return true;
        }
    }

    // Altitude deliberately does not trigger a point. A level walk must be
    // recorded exactly like a climb, based on distance, time and real turns.
    return stepM >= static_cast<double>(cfg.trackMinDistanceM);
}

// -----------------------------------------------------------------------------
// Feeding
// -----------------------------------------------------------------------------

void TrackRecorder::update(const gps::GPSFix& fix, const sensors::EnvironmentData& env,
                           const sensors::AttitudeData& attitude) {
    const uint32_t now = millis();

    if (status_.state == RecordingState::Idle ||
        status_.state == RecordingState::Error) {
        return;
    }

    // Duration keeps running through a pause; moving time does not.
    if (startMs_ != 0) {
        status_.durationSec = (now - startMs_) / 1000U;
        const uint32_t pausedTotal =
            pausedMs_ + ((status_.state == RecordingState::Paused)
                             ? (now - pauseStartedMs_)
                             : 0U);
        status_.movingSec = (now - startMs_ - pausedTotal) / 1000U;
    }

    status_.storageLow = storage::StorageManager::instance().isLowOnSpace();
    if (status_.storageLow) {
        core::EventBus::instance().setAlert(core::kAlertStorageLow, true);
    }

    if (status_.state == RecordingState::Paused) {
        return;
    }

    if (!fix.valid) {
        if (status_.state == RecordingState::Recording) {
            ++status_.pointsRejected;
        }
        return;
    }

    // First usable fix while armed: now the file can be created.
    if (status_.state == RecordingState::WaitingFix) {
        if (!createFile()) {
            return;
        }
        status_.state = RecordingState::Recording;
        startMs_      = now;
        status_.startUtc = static_cast<uint32_t>(timeutil::nowUtc());
        pendingSegmentStart_ = true;
        TS_LOGI(kTag, "recording started, %u satellites, HDOP %.1f", fix.satellites,
                static_cast<double>(fix.hdop));
        core::EventBus::instance().publish(core::EventType::RecordingStarted);

        // QNH (sea-level reference) drifts with weather and is different at
        // every new location, so a calibration from a past session - even an
        // earlier auto-calibration from this same feature - is stale and
        // would silently mis-report altitude for the whole new track. Only a
        // reference the user typed in on purpose (Calibrazione / Impostazioni,
        // seaLevelManual=1) is left alone; anything else is refreshed from
        // the first GPS fix of every new recording, which is exactly the
        // altitude a manual calibration would have asked for anyway.
        auto& settings = storage::SettingsStorage::instance();
        const bool manualReference = settings.settings().seaLevelManual != 0;
        if (!manualReference && fix.hasAltitude) {
            auto& bme = sensors::BME280Manager::instance();
            if (bme.calibrateFromAltitude(fix.altitudeM)) {
                settings.mutableSettings().seaLevelPa   = bme.seaLevelPressure();
                settings.mutableSettings().seaLevelManual = 0;
                settings.markDirty();
                TS_LOGI(kTag, "barometer auto-calibrated from GPS altitude at recording start");
            }
        }
    }

    if (status_.state != RecordingState::Recording) {
        return;
    }

    bool isCorner = false;
    if (shouldRecord(fix, now, isCorner)) {
        storage::TrackPoint point;
        point.timestampUtc = (fix.utc > 0) ? static_cast<uint32_t>(fix.utc)
                                           : static_cast<uint32_t>(timeutil::nowUtc());
        point.latitude   = fix.latitude;
        point.longitude  = fix.longitude;
        point.altitudeGpsM = fix.altitudeM;
        point.speedMs    = fix.speedMs;
        point.courseDeg  = fix.courseDeg;
        point.satellites = fix.satellites;
        point.hdop       = fix.hdop;
        point.set(storage::kFlagFixValid, true);

        if (env.valid) {
            point.pressurePa   = env.pressurePa;
            point.temperatureC = env.temperatureC;
            point.humidityPct  = env.humidityPct;
            point.set(storage::kFlagEnvValid, true);
            if (env.baroCalibrated) {
                point.altitudeBaroM = env.altitudeBaroM;
                point.set(storage::kFlagBaroValid, true);
            }
        }

        // One synchronised IMU sample per GPS point, not the 100 Hz stream:
        // the raw stream would be a hundred times the data for information the
        // track does not need.
        if (attitude.valid) {
            point.rollDeg  = attitude.rollDeg;
            point.pitchDeg = attitude.pitchDeg;
            point.set(storage::kFlagImuValid, true);
        }
        point.headingDeg     = attitude.headingDeg;
        point.headingQuality = attitude.qualityScore;
        point.set(storage::kFlagHeadingReliable,
                  attitude.quality == sensors::HeadingQuality::Good);

        if (havePrevious_) {
            const double stepM = nav::haversineDistance(lastLat_, lastLon_,
                                                        fix.latitude, fix.longitude);
            // shouldRecord() can return true for this exact point purely
            // because the heartbeat interval elapsed while standing still
            // (see its own stationary gate) - a lunch break of raw GPS
            // jitter, a few metres of noise every TRACK_MAX_INTERVAL_MS,
            // would otherwise silently inflate the recorded distance over a
            // long rest. Only add the step when it represents the same
            // "actually moved" condition shouldRecord() itself uses to
            // decide a point is more than a heartbeat.
            const auto& cfg = storage::SettingsStorage::instance().settings();
            const bool stationary = fix.speedMs < config::TRACK_STATIONARY_SPEED_MS &&
                                    stepM < static_cast<double>(cfg.trackMinDistanceM);
            if (!stationary) {
                totalDistanceM_ += stepM;
            }
        }
        point.cumulativeDistanceM = static_cast<float>(totalDistanceM_);

        if (pendingWaypoint_) {
            point.set(storage::kFlagWaypoint, true);
            ++status_.waypointCount;
            pendingWaypoint_ = false;
            core::EventBus::instance().publish(core::EventType::WaypointMarked);
        }
        if (pendingSegmentStart_) {
            point.set(storage::kFlagSegmentStart, true);
            pendingSegmentStart_ = false;
        }

        appendPoint(point);
        updateStatistics(point);

        lastPointMs_   = now;
        lastLat_       = fix.latitude;
        lastLon_       = fix.longitude;
        lastAltitudeM_ = fix.altitudeM;
        if (fix.courseValid) {
            lastCourseDeg_ = fix.courseDeg;
        }
        havePrevious_ = true;
        status_.lastPointMs = now;

        if (isCorner) {
            TS_LOGV(kTag, "corner point at %.5f,%.5f", fix.latitude, fix.longitude);
        }
    }

    // Time-based flush, so a slow walk that has not yet filled the buffer still
    // gets its data onto flash within a bounded window.
    if (bufferCount_ > 0 && (now - lastFlushMs_) >= config::TRACK_FLUSH_INTERVAL_MS) {
        flush();
    }
}

void TrackRecorder::appendPoint(const storage::TrackPoint& point) {
    if (bufferCount_ >= config::TRACK_FLUSH_EVERY_POINTS) {
        if (!flush()) {
            // Could not write. Drop the oldest staged point rather than
            // stopping the recording: partial data beats no data, and the
            // error is surfaced in the status.
            std::memmove(&buffer_[0], &buffer_[1],
                         (config::TRACK_FLUSH_EVERY_POINTS - 1) *
                             sizeof(storage::TrackPointRecord));
            bufferCount_ = config::TRACK_FLUSH_EVERY_POINTS - 1;
            ++status_.pointsRejected;
        }
    }

    storage::encodeTrackPoint(point, buffer_[bufferCount_]);
    ++bufferCount_;
    status_.pointsBuffered = bufferCount_;

    if (bufferCount_ >= config::TRACK_FLUSH_EVERY_POINTS) {
        flush();
    }
}

void TrackRecorder::updateStatistics(const storage::TrackPoint& point) {
    speedSum_ += point.speedMs;
    ++speedSamples_;
    status_.speedAvgMs = static_cast<float>(speedSum_ / speedSamples_);
    if (point.speedMs > status_.speedMaxMs) {
        status_.speedMaxMs = point.speedMs;
    }
    status_.distanceM = static_cast<float>(totalDistanceM_);

    if (point.has(storage::kFlagFixValid)) {
        const float alt = point.altitudeGpsM;
        if (!status_.hasAltitude) {
            status_.altMinM = alt;
            status_.altMaxM = alt;
            status_.hasAltitude = true;
        } else {
            if (alt < status_.altMinM) status_.altMinM = alt;
            if (alt > status_.altMaxM) status_.altMaxM = alt;
        }

        // Ascent and descent accumulate only past a threshold, otherwise GPS
        // vertical noise alone would report hundreds of metres of climbing on
        // a flat walk.
        if (haveStatAltitude_) {
            const float delta = alt - lastStatAltitude_;
            if (delta > config::TRACK_ELEVATION_NOISE_M) {
                status_.ascentM += delta;
                lastStatAltitude_ = alt;
            } else if (delta < -config::TRACK_ELEVATION_NOISE_M) {
                status_.descentM += -delta;
                lastStatAltitude_ = alt;
            }
        } else {
            lastStatAltitude_ = alt;
            haveStatAltitude_ = true;
        }
    }

    if (status_.pointsWritten == 0 && bufferCount_ == 1) {
        header_.startLatE7 = static_cast<int32_t>(point.latitude * 1e7);
        header_.startLonE7 = static_cast<int32_t>(point.longitude * 1e7);
    }
    header_.endLatE7 = static_cast<int32_t>(point.latitude * 1e7);
    header_.endLonE7 = static_cast<int32_t>(point.longitude * 1e7);
}

bool TrackRecorder::flush() {
    if (bufferCount_ == 0) {
        return true;
    }
    if (path_[0] == '\0') {
        return false;
    }

    const size_t bytes = bufferCount_ * sizeof(storage::TrackPointRecord);
    if (!storage::TrackStorage::instance().appendPoints(path_, buffer_, bufferCount_)) {
        std::snprintf(status_.lastError, sizeof(status_.lastError), "Scrittura fallita");
        core::EventBus::instance().setAlert(core::kAlertRecordingError, true);
        return false;
    }

    // Fold the flushed bytes into the running CRC. Doing it here, once, is
    // what lets stop() finalise the file without reading it back.
    payloadCrc_ = crc::crc32Update(payloadCrc_, buffer_, bytes);

    status_.pointsWritten += bufferCount_;
    bufferCount_ = 0;
    status_.pointsBuffered = 0;
    lastFlushMs_ = millis();

    core::EventBus::instance().setAlert(core::kAlertRecordingError, false);
    status_.lastError[0] = '\0';
    return true;
}

}  // namespace nav
}  // namespace ts
