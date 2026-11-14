/**
 * @file TrackSimplifier.h
 * @brief Ramer-Douglas-Peucker polyline reduction for on-screen drawing.
 *
 * Pure C++: covered by test/test_navigation_math.
 *
 * A one-hour track holds a few thousand points, but the map area is at most
 * 80x140 pixels. Drawing every point would waste tens of milliseconds per
 * frame redrawing sub-pixel detail. Simplification keeps the shape and throws
 * away the points that cannot be distinguished at the current zoom.
 *
 * IMPORTANT: this is a *display* optimisation only. The stored .tsk file
 * always keeps every recorded point; nothing here ever touches user data.
 */

#pragma once

#include <cstddef>
#include <cstdint>

#include "navigation/NavigationMath.h"

namespace ts {
namespace nav {

/// Deepest subdivision the iterative implementation will follow.
constexpr size_t SIMPLIFY_MAX_STACK = 96;

/**
 * @brief Reduce a polyline, keeping every point further than @p epsilon from
 *        the simplified line.
 *
 * The first and last points are always kept, so the track never appears to
 * start or end somewhere else.
 *
 * @param points      Input polyline in local-plane metres.
 * @param count       Number of input points.
 * @param epsilon     Tolerance in metres. Values <= 0 keep everything.
 * @param keepScratch Caller-owned array of at least @p count bytes, used as
 *                    the keep/drop map. Passing scratch in rather than
 *                    allocating keeps this routine free of heap traffic on a
 *                    path that runs every frame.
 * @param outIndices  Receives the indices of the surviving points, ascending.
 * @param outCapacity Capacity of @p outIndices.
 *
 * @return Number of indices written. Never exceeds @p outCapacity; if the
 *         simplified line still has more points than that, the output is
 *         uniformly decimated to fit and the endpoints are preserved.
 *
 * If the subdivision stack would overflow (pathologically convoluted input),
 * the affected range stops subdividing and keeps only its endpoints. The
 * result stays a valid, slightly coarser polyline rather than corrupting.
 */
size_t simplifyPolyline(const Vec2* points, size_t count, float epsilon,
                        uint8_t* keepScratch, uint16_t* outIndices,
                        size_t outCapacity);

/**
 * @brief Evenly pick at most @p outCapacity indices from [0, count).
 *
 * Used as the fallback when even the simplified polyline is too long, and on
 * its own when no tolerance is meaningful (for example while zoomed far out).
 * Always includes the first and last index when capacity allows.
 */
size_t decimateUniform(size_t count, uint16_t* outIndices, size_t outCapacity);

/// Total length of a polyline in metres. Returns 0 for fewer than 2 points.
float polylineLength(const Vec2* points, size_t count);

}  // namespace nav
}  // namespace ts
