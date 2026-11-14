#include "navigation/TrackNavigator.h"

#include <Arduino.h>

#include <cmath>
#include <cstdio>
#include <cstring>

#include "Config.h"
#include "core/EventBus.h"
#include "storage/TrackStorage.h"
#include "utils/Logger.h"
#include "utils/MathUtils.h"
#include "utils/MemoryUtils.h"

namespace ts {
namespace nav {
namespace {

constexpr const char* kTag = "NAV";

/// Points held when PSRAM is absent (see TrackNavigator::begin()). 12 bytes
/// per point (Vec2 + cumulative distance), so 2048 is 24 KB - a one-time,
/// lazy allocation only made when navigation is actually opened, comfortably
/// under the low-heap warning at MemoryUtils/AppController's 25000-byte
/// threshold. The original 512 (6 KB) was chosen before PSRAM was disabled
/// board-wide and internal RAM turned out to have far more headroom than
/// that; 512 meant a long recorded track got thinned aggressively enough
/// that a short, unremarkable stretch of it (a few minutes on a road) could
/// end up represented by segments spaced far enough apart to throw off
/// progress-along-track and, with it, remaining distance and ETA. The file
/// itself is never thinned, only this in-RAM view of it.
constexpr uint16_t kCapacityWithoutPsram = 2048;

/// Records read from flash per batch while loading.
constexpr uint16_t kLoadChunk = 32;

}  // namespace

const char* navStateName(NavState state) {
    switch (state) {
        case NavState::Loading:    return "CARICAMENTO";
        case NavState::Navigating: return "IN ROTTA";
        case NavState::Arrived:    return "ARRIVATO";
        case NavState::Error:      return "ERRORE";
        case NavState::Idle:
        default:                   return "FERMO";
    }
}

const char* trackDirectionName(TrackDirection direction) {
    return (direction == TrackDirection::Reverse) ? "Ritorno" : "Andata";
}

const char* mapOrientationName(MapOrientation orientation) {
    return (orientation == MapOrientation::CourseUp) ? "Direzione su" : "Nord su";
}

TrackNavigator& TrackNavigator::instance() {
    static TrackNavigator inst;
    return inst;
}

// -----------------------------------------------------------------------------
// Allocation
// -----------------------------------------------------------------------------

bool TrackNavigator::begin() {
    if (points_ != nullptr) {
        return true;
    }

    capacity_ = mem::psramAvailable() ? config::TRACK_MAX_POINTS_IN_RAM
                                      : kCapacityWithoutPsram;

    // 8 bytes per Vec2 plus 4 per cumulative distance: 48 KB at 4096 points,
    // which belongs in PSRAM. If it lands in internal RAM instead (no PSRAM),
    // the smaller capacity keeps it to 6 KB.
    points_ = static_cast<Vec2*>(mem::alloc(sizeof(Vec2) * capacity_));
    cumulative_ = static_cast<float*>(mem::alloc(sizeof(float) * capacity_));

    if (points_ == nullptr || cumulative_ == nullptr) {
        TS_LOGE(kTag, "could not allocate %u point buffers", capacity_);
        end();
        return false;
    }

    TS_LOGI(kTag, "navigator ready: %u points in %s", capacity_,
            mem::psramAvailable() ? "PSRAM" : "internal RAM");
    return true;
}

void TrackNavigator::end() {
    mem::free(points_);
    mem::free(cumulative_);
    points_     = nullptr;
    cumulative_ = nullptr;
    capacity_   = 0;
    pointCount_ = 0;
}

// -----------------------------------------------------------------------------
// Loading
// -----------------------------------------------------------------------------

bool TrackNavigator::loadPoints(uint32_t trackId, TrackDirection direction) {
    storage::TrackInfo info;
    if (!storage::TrackStorage::instance().findTrack(trackId, info)) {
        std::snprintf(status_.message, sizeof(status_.message), "Percorso non trovato");
        return false;
    }
    if (info.pointCount < 2) {
        std::snprintf(status_.message, sizeof(status_.message), "Percorso troppo corto");
        return false;
    }

    pointCount_    = 0;
    waypointCount_ = 0;

    // Thin to the buffer capacity. A track longer than the buffer is sampled
    // evenly rather than truncated, so the whole route is still represented.
    const uint32_t wanted = (info.pointCount > capacity_)
                                ? capacity_
                                : static_cast<uint32_t>(info.pointCount);

    storage::TrackPointRecord chunk[kLoadChunk];
    const uint32_t stride =
        (info.pointCount > wanted) ? ((info.pointCount + wanted - 1) / wanted) : 1;

    // First pass: establish the projection origin from the first stored point,
    // so every later point projects into the same plane.
    if (storage::TrackStorage::instance().readPoints(info.path, 0, chunk, 1) != 1) {
        std::snprintf(status_.message, sizeof(status_.message), "Lettura fallita");
        return false;
    }
    storage::TrackPoint first;
    storage::decodeTrackPoint(chunk[0], first);
    if (!isValidCoordinate(first.latitude, first.longitude)) {
        std::snprintf(status_.message, sizeof(status_.message), "Coordinate non valide");
        return false;
    }
    projection_.setReference(first.latitude, first.longitude);

    // Second pass: project every sampled point.
    uint32_t index = 0;
    while (index < info.pointCount && pointCount_ < capacity_) {
        const uint32_t batch =
            storage::TrackStorage::instance().readPoints(info.path, index, chunk,
                                                         kLoadChunk);
        if (batch == 0) {
            break;
        }
        for (uint32_t i = 0; i < batch && pointCount_ < capacity_; ++i) {
            const uint32_t absolute = index + i;
            if (stride > 1 && (absolute % stride) != 0 &&
                absolute != info.pointCount - 1) {
                continue;
            }

            storage::TrackPoint p;
            storage::decodeTrackPoint(chunk[i], p);
            if (!isValidCoordinate(p.latitude, p.longitude)) {
                continue;   // never navigate towards a point that is not real
            }

            points_[pointCount_] = projection_.project(p.latitude, p.longitude);
            if (p.has(storage::kFlagWaypoint) && waypointCount_ < 16) {
                waypoints_[waypointCount_++] = pointCount_;
            }
            ++pointCount_;
        }
        index += batch;

        // Loading a long track takes a while; yield so the UI keeps painting
        // its progress indicator and the sensor tasks keep their deadlines.
        vTaskDelay(1);
    }

    if (pointCount_ < 2) {
        std::snprintf(status_.message, sizeof(status_.message), "Punti insufficienti");
        return false;
    }

    // Reverse once, here, so nothing downstream needs to know the direction.
    if (direction == TrackDirection::Reverse) {
        for (uint16_t i = 0, j = static_cast<uint16_t>(pointCount_ - 1); i < j; ++i, --j) {
            const Vec2 tmp = points_[i];
            points_[i] = points_[j];
            points_[j] = tmp;
        }
        for (uint8_t w = 0; w < waypointCount_; ++w) {
            waypoints_[w] = static_cast<uint16_t>(pointCount_ - 1 - waypoints_[w]);
        }
    }

    std::memcpy(status_.trackName, info.name, storage::TRACK_NAME_CAPACITY);
    status_.trackName[storage::TRACK_NAME_CAPACITY - 1] = '\0';
    status_.trackId     = info.id;
    status_.totalPoints = pointCount_;
    return true;
}

void TrackNavigator::buildCumulativeDistances() {
    if (pointCount_ == 0) {
        return;
    }
    cumulative_[0] = 0.0f;
    for (uint16_t i = 1; i < pointCount_; ++i) {
        cumulative_[i] = cumulative_[i - 1] + distance(points_[i - 1], points_[i]);
    }
}

bool TrackNavigator::requestLoad(uint32_t trackId, TrackDirection direction) {
    if (points_ == nullptr && !begin()) {
        status_.state = NavState::Error;
        return false;
    }

    status_ = NavigationStatus{};
    status_.state     = NavState::Loading;
    status_.direction = direction;

    pendingTrackId_   = trackId;
    pendingDirection_ = direction;
    pendingLoad_      = true;
    return true;
}

void TrackNavigator::processPendingLoad() {
    if (!pendingLoad_) {
        return;
    }
    pendingLoad_ = false;

    const uint32_t trackId   = pendingTrackId_;
    const TrackDirection direction = pendingDirection_;

    if (!loadPoints(trackId, direction)) {
        status_.state = NavState::Error;
        TS_LOGE(kTag, "load failed for track %lu: %s",
                static_cast<unsigned long>(trackId), status_.message);
        return;
    }

    buildCumulativeDistances();

    nearestIndex_      = 0;
    targetIndex_       = 0;
    offTrackLatched_   = false;
    announcedArrival_  = false;
    haveUserPositionFilter_ = false;
    status_.state      = NavState::Navigating;
    status_.distanceRemainingM = cumulative_[pointCount_ - 1];

    TS_LOGI(kTag, "navigating '%s' %s: %u points, %.0f m", status_.trackName,
            trackDirectionName(direction), pointCount_,
            static_cast<double>(cumulative_[pointCount_ - 1]));
    core::EventBus::instance().publish(core::EventType::NavigationStarted);
}

void TrackNavigator::stop() {
    if (status_.state == NavState::Idle) {
        return;
    }
    status_ = NavigationStatus{};
    pointCount_    = 0;
    waypointCount_ = 0;
    nearestIndex_  = 0;
    targetIndex_   = 0;
    haveUserPositionFilter_ = false;
    core::EventBus::instance().setAlert(core::kAlertOffTrack, false);
    core::EventBus::instance().publish(core::EventType::NavigationStopped);
    TS_LOGI(kTag, "navigation stopped");
}

// -----------------------------------------------------------------------------
// Solution
// -----------------------------------------------------------------------------

uint16_t TrackNavigator::findNearestIndex(Vec2 position, uint16_t hintIndex,
                                          float& outDistance, float& outCrossTrack,
                                          float& outAlongTrack) const {
    outDistance   = 1e9f;
    outCrossTrack = 0.0f;
    outAlongTrack = 0.0f;

    if (pointCount_ < 2) {
        return 0;
    }

    // Search a window around the previous match. Besides bounding the cost,
    // this is what stops a figure-of-eight track from snapping the solution to
    // the wrong crossing arm.
    const int32_t window = config::NAV_SEARCH_WINDOW_POINTS;
    int32_t from = static_cast<int32_t>(hintIndex) - window;
    int32_t to   = static_cast<int32_t>(hintIndex) + window;
    if (from < 0) {
        from = 0;
    }
    if (to > static_cast<int32_t>(pointCount_) - 2) {
        to = static_cast<int32_t>(pointCount_) - 2;
    }

    uint16_t best = hintIndex;
    for (int32_t i = from; i <= to; ++i) {
        const SegmentResult r = nearestPointOnSegment(
            position, points_[i], points_[i + 1]);
        if (r.distance < outDistance) {
            outDistance   = r.distance;
            outCrossTrack = r.crossTrack;
            outAlongTrack = r.alongTrack;
            best          = static_cast<uint16_t>(i);
        }
    }
    return best;
}

uint16_t TrackNavigator::advanceTarget(uint16_t nearestIndex, float alongTrackM) {
    // Distance already covered along the whole track, measured from the start.
    const float covered = cumulative_[nearestIndex] + alongTrackM;
    const float wanted  = covered + config::NAV_LOOKAHEAD_M;

    uint16_t candidate = nearestIndex;
    while (candidate + 1 < pointCount_ && cumulative_[candidate] < wanted) {
        ++candidate;
    }

    // Monotonic: the target never walks backwards while navigating. Without
    // this a moment of GPS wander near a bend would flip the arrow round.
    if (candidate < targetIndex_) {
        // ...unless the user has genuinely gone back a long way, which the
        // hysteresis distance distinguishes from noise.
        const float regression = cumulative_[targetIndex_] - cumulative_[candidate];
        if (regression < config::NAV_WAYPOINT_REACHED_M +
                             config::NAV_WAYPOINT_HYSTERESIS_M) {
            return targetIndex_;
        }
    }
    return candidate;
}

float TrackNavigator::remainingDistance(uint16_t nearestIndex,
                                        float alongTrackM) const {
    const float total   = cumulative_[pointCount_ - 1];
    const float covered = cumulative_[nearestIndex] + alongTrackM;
    const float left    = total - covered;
    return (left > 0.0f) ? left : 0.0f;
}

void TrackNavigator::update(const gps::GPSFix& fix,
                            const sensors::AttitudeData& attitude) {
    if (status_.state != NavState::Navigating && status_.state != NavState::Arrived) {
        return;
    }
    if (pointCount_ < 2) {
        return;
    }

    status_.headingReliable = (attitude.quality == sensors::HeadingQuality::Good ||
                               attitude.quality == sensors::HeadingQuality::Coarse);

    // A stale or rejected fix must freeze the solution rather than being used.
    // Guiding someone with a five-second-old position is worse than telling
    // them the position is old.
    if (!fix.valid) {
        status_.fixUsable = false;
        std::snprintf(status_.message, sizeof(status_.message), "Attendo fix GPS");
        return;
    }
    status_.fixUsable = true;

    // Damp raw GPS jitter before it drives segment matching, the same way
    // GPSManager already damps speed - see NAV_POSITION_FILTER_ALPHA.
    const Vec2 rawPosition = projection_.project(fix.latitude, fix.longitude);
    if (!haveUserPositionFilter_) {
        userPosition_           = rawPosition;
        haveUserPositionFilter_ = true;
    } else {
        userPosition_.x = math::lowPass(userPosition_.x, rawPosition.x,
                                        config::NAV_POSITION_FILTER_ALPHA);
        userPosition_.y = math::lowPass(userPosition_.y, rawPosition.y,
                                        config::NAV_POSITION_FILTER_ALPHA);
    }

    float nearestDistance = 0.0f;
    float crossTrack      = 0.0f;
    float alongTrack      = 0.0f;
    nearestIndex_ = findNearestIndex(userPosition_, nearestIndex_, nearestDistance,
                                     crossTrack, alongTrack);

    status_.nearestIndex = nearestIndex_;
    status_.crossTrackM  = crossTrack;

    targetIndex_ = advanceTarget(nearestIndex_, alongTrack);
    status_.targetIndex = targetIndex_;

    const Vec2 target = points_[targetIndex_];
    status_.distanceToTargetM  = distance(userPosition_, target);
    status_.bearingToTargetDeg = planarBearing(userPosition_, target);
    status_.distanceRemainingM = remainingDistance(nearestIndex_, alongTrack);

    // The arrow angle. Only meaningful with a reliable heading; the UI checks
    // headingReliable before drawing it.
    status_.relativeBearingDeg =
        angleDifference(attitude.headingDeg, status_.bearingToTargetDeg);

    status_.etaSeconds = estimateTravelSeconds(
        status_.distanceRemainingM, fix.speedMs, config::NAV_MIN_ETA_SPEED_MS);

    const float total = cumulative_[pointCount_ - 1];
    if (total > 0.1f) {
        const float covered = total - status_.distanceRemainingM;
        status_.percentComplete = static_cast<uint8_t>(
            math::clamp((covered / total) * 100.0f, 0.0f, 100.0f));
    }

    // Off-track detection with hysteresis: the warning appears at
    // OFF_TRACK_WARN_M and only clears once back inside OFF_TRACK_CLEAR_M, so
    // walking along the edge of the threshold does not flash it on and off.
    const float lateral = std::fabs(crossTrack);
    if (!offTrackLatched_ && lateral > config::NAV_OFF_TRACK_WARN_M) {
        offTrackLatched_ = true;
        core::EventBus::instance().publish(core::EventType::NavigationOffTrack);
        core::EventBus::instance().setAlert(core::kAlertOffTrack, true);
        TS_LOGW(kTag, "off track by %.0f m", static_cast<double>(lateral));
    } else if (offTrackLatched_ && lateral < config::NAV_OFF_TRACK_CLEAR_M) {
        offTrackLatched_ = false;
        core::EventBus::instance().publish(core::EventType::NavigationBackOnTrack);
        core::EventBus::instance().setAlert(core::kAlertOffTrack, false);
    }
    status_.offTrack = offTrackLatched_;

    if (offTrackLatched_) {
        // Steer back to the track itself, not onwards along it. Being explicit
        // about this is the difference between guidance and invention.
        std::snprintf(status_.message, sizeof(status_.message),
                      "Rientra: %.0f m dal percorso", static_cast<double>(lateral));
    } else {
        status_.message[0] = '\0';
    }

    // Arrival: at the final point, and actually near it.
    const float toEnd = distance(userPosition_, points_[pointCount_ - 1]);
    if (toEnd <= config::NAV_ARRIVED_M &&
        status_.distanceRemainingM <= config::NAV_ARRIVED_M) {
        status_.arrived = true;
        status_.state   = NavState::Arrived;
        if (!announcedArrival_) {
            announcedArrival_ = true;
            std::snprintf(status_.message, sizeof(status_.message), "Arrivato");
            core::EventBus::instance().publish(core::EventType::NavigationArrived);
            TS_LOGI(kTag, "arrived at the destination");
        }
    } else if (status_.state == NavState::Arrived &&
               toEnd > config::NAV_ARRIVED_M + config::NAV_WAYPOINT_HYSTERESIS_M) {
        // Moved away again: resume guidance rather than staying "arrived".
        status_.arrived   = false;
        status_.state     = NavState::Navigating;
        announcedArrival_ = false;
    }
}

}  // namespace nav
}  // namespace ts
