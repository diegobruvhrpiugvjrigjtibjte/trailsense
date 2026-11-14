/**
 * @file NavigationTypes.h
 * @brief Status structures published by the recorder and the navigator.
 *
 * Kept in their own header so SystemState can hold them without including the
 * modules that produce them, which would create a dependency cycle.
 */

#pragma once

#include <cstdint>

#include "storage/TrackFormat.h"

namespace ts {
namespace nav {

// -----------------------------------------------------------------------------
// Recording
// -----------------------------------------------------------------------------

enum class RecordingState : uint8_t {
    Idle = 0,
    WaitingFix,   ///< Armed, waiting for a GPS fix good enough to start from.
    Recording,
    Paused,
    Stopping,     ///< Final flush and header rewrite in progress.
    Error,
};

const char* recordingStateName(RecordingState state);

struct RecordingStatus {
    RecordingState state   = RecordingState::Idle;
    char           name[storage::TRACK_NAME_CAPACITY] = {0};
    uint32_t       trackId = 0;

    uint32_t pointsWritten  = 0;   ///< Already on flash.
    uint32_t pointsBuffered = 0;   ///< In RAM, not yet flushed.
    uint32_t waypointCount  = 0;
    uint32_t pointsRejected = 0;   ///< Failed the GPS validity gates.

    float    distanceM   = 0.0f;
    uint32_t durationSec = 0;
    uint32_t movingSec   = 0;

    float speedAvgMs = 0.0f;
    float speedMaxMs = 0.0f;
    float altMinM    = 0.0f;
    float altMaxM    = 0.0f;
    float ascentM    = 0.0f;
    float descentM   = 0.0f;

    uint32_t startUtc      = 0;
    uint32_t lastPointMs   = 0;
    bool     storageLow    = false;
    bool     hasAltitude   = false;
    char     lastError[40] = {0};

    bool isActive() const {
        return state == RecordingState::Recording || state == RecordingState::Paused ||
               state == RecordingState::WaitingFix;
    }
};

// -----------------------------------------------------------------------------
// Track-back navigation
// -----------------------------------------------------------------------------

enum class NavState : uint8_t {
    Idle = 0,
    Loading,
    Navigating,
    Arrived,
    Error,
};

const char* navStateName(NavState state);

/// Which way along the stored track the user is being guided.
enum class TrackDirection : uint8_t {
    Forward = 0,  ///< Start to end, as recorded.
    Reverse,      ///< End to start: the way home.
};

const char* trackDirectionName(TrackDirection direction);

struct NavigationStatus {
    NavState       state     = NavState::Idle;
    TrackDirection direction = TrackDirection::Reverse;

    char     trackName[storage::TRACK_NAME_CAPACITY] = {0};
    uint32_t trackId     = 0;
    uint32_t totalPoints = 0;

    /// Index into the track of the point currently being steered towards.
    uint32_t targetIndex = 0;
    /// Index of the track point nearest the user, used for the progress figure.
    uint32_t nearestIndex = 0;

    float distanceToTargetM   = 0.0f;
    float distanceRemainingM  = 0.0f;
    /// Signed distance from the track line; positive means right of course.
    float crossTrackM         = 0.0f;
    /// Absolute bearing from the user to the target, 0..360 from true north.
    float bearingToTargetDeg  = 0.0f;
    /**
     * Bearing to the target relative to the user's own heading, -180..180.
     * This is the angle the on-screen arrow points at. It is only meaningful
     * when headingReliable is true; otherwise the UI shows the absolute
     * bearing and a cardinal name instead of an arrow.
     */
    float relativeBearingDeg  = 0.0f;

    float    etaSeconds     = 0.0f;
    uint8_t  percentComplete = 0;

    bool offTrack        = false;
    bool arrived         = false;
    bool headingReliable = false;
    bool fixUsable       = false;

    char message[40] = {0};

    bool isActive() const {
        return state == NavState::Navigating || state == NavState::Arrived;
    }
};

/// How the map is oriented on screen.
enum class MapOrientation : uint8_t {
    NorthUp = 0,  ///< Default. Needs no heading and is always correct.
    CourseUp,     ///< Direction of travel points up; needs a reliable heading.
};

const char* mapOrientationName(MapOrientation orientation);

}  // namespace nav
}  // namespace ts
