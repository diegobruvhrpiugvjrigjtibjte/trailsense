/**
 * @file TrackNavigator.h
 * @brief Track-back guidance along a previously recorded track.
 *
 * ---------------------------------------------------------------------------
 *  WHAT THIS IS AND IS NOT
 * ---------------------------------------------------------------------------
 *  There is no map, no road network and no routing. The device guides the user
 *  along a line THEY walked, either forwards or backwards. If they leave that
 *  line it tells them so and points at the nearest part of it - it never
 *  invents a shortcut across terrain nobody has walked.
 *
 * ---------------------------------------------------------------------------
 *  HOW THE TARGET IS CHOSEN
 * ---------------------------------------------------------------------------
 *  1. The track is loaded into a flat array in travel order. A reverse
 *     journey is handled by reversing the array once at load time, so every
 *     calculation downstream is direction-agnostic.
 *  2. Each update finds the nearest segment, searching only a window around
 *     the previous match. That bounds the cost on a 4000 point track and,
 *     more importantly, stops the navigator from teleporting to a different
 *     part of a track that crosses itself.
 *  3. The target is not the nearest point but one LOOKAHEAD metres further
 *     along, so the arrow leads the user instead of pointing at their feet.
 *  4. A waypoint counts as reached inside REACHED_M and must be left by more
 *     than HYSTERESIS before the target could ever move back. The target index
 *     is also monotonic: it never decreases while navigating. Together these
 *     stop the "next target" flicking back and forth when the user pauses.
 *
 * ---------------------------------------------------------------------------
 *  WHEN THE HEADING IS UNRELIABLE
 * ---------------------------------------------------------------------------
 *  The relative bearing that drives the on-screen arrow needs to know which
 *  way the user is facing, and this device only knows that while they are
 *  moving (see SensorFusion). When the heading is not reliable the navigator
 *  still reports a correct absolute bearing and distance; the UI shows a
 *  cardinal direction and asks the user to walk a few metres rather than
 *  drawing an arrow that would be wrong.
 */

#pragma once

#include <cstddef>
#include <cstdint>

#include "gps/GPSFix.h"
#include "navigation/NavigationMath.h"
#include "navigation/NavigationTypes.h"
#include "sensors/SensorSnapshot.h"
#include "storage/TrackFormat.h"

namespace ts {
namespace nav {

class TrackNavigator {
public:
    static TrackNavigator& instance();

    /// Allocate the point buffers. Uses PSRAM when available.
    bool begin();

    /// Release the buffers. Called only at shutdown.
    void end();

    // --- Session ------------------------------------------------------------

    /**
     * @brief Ask for a stored track to be loaded, returning immediately.
     *
     * Loading a long track means hundreds of chunked flash reads under
     * StorageManager's lock - seconds of work. This used to run inline, on
     * whichever task called it (the UI task, from a button press), which
     * froze the screen and swallowed input for the whole load. Now it just
     * records the request and flips the status to Loading; the actual read
     * happens in processPendingLoad(), called once per tick from the
     * navigation task, so the UI task stays free to paint that Loading
     * state and respond to a cancel.
     *
     * @param direction Forward replays the walk; Reverse is the way home.
     * @return false only if the point buffers could not be allocated at
     *         all; a missing/unreadable track is instead reported later,
     *         through status().state == NavState::Error.
     */
    bool requestLoad(uint32_t trackId, TrackDirection direction);

    /// Does the actual load if one is pending. Call once per tick from the
    /// navigation task - never from the UI task, see requestLoad().
    void processPendingLoad();

    /// Stop guiding and free the session state (the buffers stay allocated).
    void stop();

    bool isActive() const { return status_.isActive(); }

    /// Recompute the solution. Call at the navigation task rate.
    void update(const gps::GPSFix& fix, const sensors::AttitudeData& attitude);

    NavigationStatus status() const { return status_; }

    // --- Drawing support ----------------------------------------------------

    /// Track points projected into the local metric plane, in travel order.
    const Vec2* points() const { return points_; }
    uint16_t    pointCount() const { return pointCount_; }

    /// Cumulative distance from the start of travel to each point, metres.
    const float* cumulativeDistance() const { return cumulative_; }

    /// The projection the points were produced with; needed to place the user.
    const LocalProjection& projection() const { return projection_; }

    /// The user's current position in the same plane. Only valid when
    /// status().fixUsable is true.
    Vec2 userPosition() const { return userPosition_; }

    /// Index of the point currently being steered towards.
    uint16_t targetIndex() const { return targetIndex_; }

    /// Indices of stored waypoints, for drawing markers.
    const uint16_t* waypointIndices() const { return waypoints_; }
    uint8_t         waypointCount() const { return waypointCount_; }

    /// Buffer capacity, which depends on whether PSRAM was found.
    uint16_t capacity() const { return capacity_; }

private:
    TrackNavigator() = default;

    bool  loadPoints(uint32_t trackId, TrackDirection direction);
    void  buildCumulativeDistances();
    /// Locate the user on the track, searching a window around @p hintIndex.
    uint16_t findNearestIndex(Vec2 position, uint16_t hintIndex, float& outDistance,
                              float& outCrossTrack, float& outAlongTrack) const;
    uint16_t advanceTarget(uint16_t nearestIndex, float alongTrackM);
    float    remainingDistance(uint16_t nearestIndex, float alongTrackM) const;

    Vec2*    points_     = nullptr;
    float*   cumulative_ = nullptr;
    uint16_t capacity_   = 0;
    uint16_t pointCount_ = 0;

    uint16_t waypoints_[16] = {0};
    uint8_t  waypointCount_ = 0;

    LocalProjection projection_;
    Vec2            userPosition_{};
    bool            haveUserPositionFilter_ = false;

    uint16_t nearestIndex_ = 0;
    uint16_t targetIndex_  = 0;
    bool     offTrackLatched_ = false;
    bool     announcedArrival_ = false;

    bool           pendingLoad_      = false;
    uint32_t       pendingTrackId_   = 0;
    TrackDirection pendingDirection_ = TrackDirection::Forward;

    NavigationStatus status_{};
};

}  // namespace nav
}  // namespace ts
