/**
 * @file NavigationMath.h
 * @brief Geodesic and planar geometry used by recording and track-back.
 *
 * Pure C++ (no Arduino / FreeRTOS) so every routine here is covered by the
 * host unit tests in test/test_navigation_math.
 *
 * Two coordinate systems are used:
 *  - Geographic: WGS84 latitude/longitude in degrees, as delivered by the GPS.
 *  - Local metric plane: metres east (x) and north (y) relative to a reference
 *    point, produced by LocalProjection. All segment geometry works here,
 *    because over the few kilometres of a walking track the distortion of a
 *    tangent-plane projection is far below GPS noise.
 */

#pragma once

#include <cstddef>
#include <cstdint>

namespace ts {
namespace nav {

/// IUGG mean Earth radius, metres.
constexpr double EARTH_RADIUS_M = 6371008.8;

constexpr double PI_D = 3.14159265358979323846;

constexpr double degToRad(double d) { return d * (PI_D / 180.0); }
constexpr double radToDeg(double r) { return r * (180.0 / PI_D); }

/// A point on the local metric plane. x is metres east, y is metres north.
struct Vec2 {
    float x = 0.0f;
    float y = 0.0f;
};

// -----------------------------------------------------------------------------
// Angles
// -----------------------------------------------------------------------------

/// Wrap to (-180, +180]. Used for signed heading errors.
float normalizeAngle180(float deg);

/// Wrap to [0, 360). Used for compass bearings.
float normalizeAngle360(float deg);

/**
 * @brief Shortest signed rotation from @p fromDeg to @p toDeg.
 * @return Value in (-180, +180]; positive means clockwise (turn right).
 *
 * This is the routine that makes the 359 deg -> 0 deg wrap behave: the
 * difference is +1, never -359.
 */
float angleDifference(float fromDeg, float toDeg);

/**
 * @brief Interpolate between two bearings along the short arc.
 * @param t Blend factor, clamped to [0,1].
 */
float interpolateAngle(float fromDeg, float toDeg, float t);

/**
 * @brief Rate-limited, dead-banded angle tracking for on-screen rotation.
 *
 * Ignores changes smaller than @p deadZoneDeg and never rotates faster than
 * @p maxRateDps. This is what stops the map and the arrow from twitching.
 *
 * @param current   Currently displayed angle, degrees.
 * @param target    Desired angle, degrees.
 * @param dtSeconds Time since the previous update.
 */
float smoothAngleTowards(float current, float target, float dtSeconds,
                         float deadZoneDeg, float maxRateDps, float alpha);

// -----------------------------------------------------------------------------
// Geodesy
// -----------------------------------------------------------------------------

/**
 * @brief Great-circle distance between two coordinates (haversine formula).
 * @return Distance in metres. Always >= 0.
 */
double haversineDistance(double lat1, double lon1, double lat2, double lon2);

/**
 * @brief Initial great-circle bearing from point 1 towards point 2.
 * @return Bearing in degrees, [0, 360), measured clockwise from true north.
 *
 * For two identical points the bearing is undefined; 0 is returned.
 */
double initialBearing(double lat1, double lon1, double lat2, double lon2);

/**
 * @brief Point reached by travelling @p distanceM along @p bearingDeg.
 *
 * Inverse of initialBearing/haversineDistance, used by the tests to build
 * synthetic tracks with known geometry.
 */
void destinationPoint(double lat, double lon, double bearingDeg, double distanceM,
                      double& outLat, double& outLon);

/// True when the coordinate pair is inside the valid WGS84 domain and is not
/// the exact (0,0) "null island" value that a GPS emits before it has a fix.
bool isValidCoordinate(double lat, double lon);

// -----------------------------------------------------------------------------
// Cardinal directions
// -----------------------------------------------------------------------------

/// Index 0..7 of the nearest 8-point compass sector (0 = North, 1 = NE, ...).
uint8_t cardinalIndex(float bearingDeg);

/// Short English label: "N", "NE", "E", ... Never returns nullptr.
const char* cardinalShort(float bearingDeg);

/// Full Italian label: "Nord", "Nord-Est", ... Never returns nullptr.
const char* cardinalItalian(float bearingDeg);

// -----------------------------------------------------------------------------
// Local tangent-plane projection
// -----------------------------------------------------------------------------

/**
 * @brief Equirectangular projection about a reference coordinate.
 *
 * x = R * dLon * cos(latRef), y = R * dLat, both in metres. Accurate to well
 * under a metre across the ~10 km span of a hiking track, and cheap enough to
 * run at every navigation tick.
 */
class LocalProjection {
public:
    LocalProjection() = default;

    /// Establish (or move) the origin of the plane.
    void setReference(double lat, double lon);

    /// Drop the reference; project() then returns the origin.
    void reset();

    bool   hasReference() const { return hasRef_; }
    double referenceLat() const { return refLat_; }
    double referenceLon() const { return refLon_; }

    /// Geographic -> local metric plane.
    Vec2 project(double lat, double lon) const;

    /// Local metric plane -> geographic.
    void unproject(Vec2 p, double& outLat, double& outLon) const;

private:
    double refLat_ = 0.0;
    double refLon_ = 0.0;
    double cosRef_ = 1.0;
    bool   hasRef_ = false;
};

// -----------------------------------------------------------------------------
// Segment geometry (local metric plane)
// -----------------------------------------------------------------------------

/// Everything the navigator needs about a point relative to one track segment.
struct SegmentResult {
    Vec2  nearest;            ///< Closest point on the segment.
    float distance   = 0.0f;  ///< Unsigned distance from p to the segment, m.
    float t          = 0.0f;  ///< Position along the segment, clamped to [0,1].
    float alongTrack = 0.0f;  ///< Distance from a to `nearest`, metres.
    float crossTrack = 0.0f;  ///< Signed lateral offset; positive = right of
                              ///< the a->b direction of travel.
};

/**
 * @brief Project a point onto the segment a-b, clamped to the segment ends.
 *
 * For a degenerate segment (a == b) the result collapses to a: distance is
 * |p - a|, t and alongTrack are 0, and crossTrack is the unsigned distance
 * because no direction of travel exists to sign it against.
 */
SegmentResult nearestPointOnSegment(Vec2 p, Vec2 a, Vec2 b);

/// Convenience wrapper returning only the unsigned distance.
float distancePointToSegment(Vec2 p, Vec2 a, Vec2 b);

/// Euclidean distance between two planar points, metres.
float distance(Vec2 a, Vec2 b);

/// Bearing of the vector a->b in the local plane, degrees [0,360) from north.
float planarBearing(Vec2 a, Vec2 b);

// -----------------------------------------------------------------------------
// Trip estimates
// -----------------------------------------------------------------------------

/**
 * @brief Seconds needed to cover @p distanceM at @p speedMs.
 *
 * Speeds below @p minSpeedMs are replaced by @p minSpeedMs so a stationary
 * user gets a large but finite estimate instead of infinity. Returns 0 for a
 * non-positive distance.
 */
float estimateTravelSeconds(float distanceM, float speedMs, float minSpeedMs);

}  // namespace nav
}  // namespace ts
