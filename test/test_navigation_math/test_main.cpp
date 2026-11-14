/**
 * @file test_main.cpp
 * @brief Unit tests for the navigation geometry, display projection,
 *        polyline simplification and the shared numeric helpers.
 *
 * These are the calculations that decide where the arrow points and where the
 * track is drawn. Every one of them runs on the host, with no hardware.
 */

#include <unity.h>

#include <cmath>
#include <initializer_list>

#include "navigation/NavigationMath.h"
#include "navigation/TrackProjection.h"
#include "navigation/TrackSimplifier.h"
#include "utils/MathUtils.h"

using namespace ts;
using namespace ts::nav;

void setUp(void) {}
void tearDown(void) {}

/// One degree of latitude on the mean sphere used by haversineDistance().
static constexpr double kMetresPerDegree = 111194.93;

static void assertDoubleWithin(double tolerance, double expected, double actual) {
    TEST_ASSERT_TRUE_MESSAGE(std::fabs(expected - actual) <= tolerance,
                             "double value outside tolerance");
}

// =============================================================================
// Angles
// =============================================================================

static void test_normalize_angle_360(void) {
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 0.0f,   normalizeAngle360(0.0f));
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 10.0f,  normalizeAngle360(370.0f));
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 350.0f, normalizeAngle360(-10.0f));
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 0.0f,   normalizeAngle360(360.0f));
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 0.0f,   normalizeAngle360(-720.0f));
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 359.0f, normalizeAngle360(-1.0f));
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 0.0f,   normalizeAngle360(NAN));

    // The result must always stay inside the half-open range.
    for (float a = -1080.0f; a <= 1080.0f; a += 0.5f) {
        const float n = normalizeAngle360(a);
        TEST_ASSERT_TRUE(n >= 0.0f && n < 360.0f);
    }
}

static void test_normalize_angle_180(void) {
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 0.0f,    normalizeAngle180(0.0f));
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, -170.0f, normalizeAngle180(190.0f));
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 170.0f,  normalizeAngle180(-190.0f));
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 180.0f,  normalizeAngle180(180.0f));
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 180.0f,  normalizeAngle180(-180.0f));
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, -90.0f,  normalizeAngle180(270.0f));

    for (float a = -1080.0f; a <= 1080.0f; a += 0.5f) {
        const float n = normalizeAngle180(a);
        TEST_ASSERT_TRUE(n > -180.0001f && n <= 180.0001f);
    }
}

/// The 359 -> 0 wrap is the classic source of a spinning compass arrow.
static void test_angle_difference_wraps_correctly(void) {
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 2.0f,   angleDifference(359.0f, 1.0f));
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, -2.0f,  angleDifference(1.0f, 359.0f));
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 90.0f,  angleDifference(0.0f, 90.0f));
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, -90.0f, angleDifference(90.0f, 0.0f));
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 10.0f,  angleDifference(355.0f, 5.0f));
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, -10.0f, angleDifference(5.0f, 355.0f));

    // Never more than half a turn in either direction.
    for (float from = 0.0f; from < 360.0f; from += 7.0f) {
        for (float to = 0.0f; to < 360.0f; to += 11.0f) {
            const float d = angleDifference(from, to);
            TEST_ASSERT_TRUE(std::fabs(d) <= 180.0001f);
            TEST_ASSERT_FLOAT_WITHIN(1e-2f, normalizeAngle360(to),
                                     normalizeAngle360(from + d));
        }
    }
}

static void test_interpolate_angle_takes_short_arc(void) {
    TEST_ASSERT_FLOAT_WITHIN(1e-2f, 0.0f,   interpolateAngle(350.0f, 10.0f, 0.5f));
    TEST_ASSERT_FLOAT_WITHIN(1e-2f, 350.0f, interpolateAngle(350.0f, 10.0f, 0.0f));
    TEST_ASSERT_FLOAT_WITHIN(1e-2f, 10.0f,  interpolateAngle(350.0f, 10.0f, 1.0f));
    TEST_ASSERT_FLOAT_WITHIN(1e-2f, 45.0f,  interpolateAngle(0.0f, 90.0f, 0.5f));
    // t outside [0,1] is clamped, not extrapolated.
    TEST_ASSERT_FLOAT_WITHIN(1e-2f, 10.0f,  interpolateAngle(350.0f, 10.0f, 5.0f));
}

/// Inside the dead zone nothing moves; outside it the rotation is rate limited.
static void test_smooth_angle_dead_zone_and_slew_limit(void) {
    // 1 degree of error with a 2 degree dead zone: no movement at all.
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 100.0f,
                             smoothAngleTowards(100.0f, 101.0f, 0.1f, 2.0f, 120.0f, 0.25f));

    // 180 degrees of error, 0.1 s step, 120 deg/s limit -> at most 12 degrees.
    const float moved = smoothAngleTowards(0.0f, 180.0f, 0.1f, 2.0f, 120.0f, 0.5f);
    TEST_ASSERT_TRUE(moved > 0.0f);
    TEST_ASSERT_TRUE(moved <= 12.0001f);

    // Repeated application must converge, and never overshoot past the target.
    float current = 10.0f;
    for (int i = 0; i < 400; ++i) {
        current = smoothAngleTowards(current, 200.0f, 0.05f, 0.5f, 120.0f, 0.25f);
    }
    TEST_ASSERT_TRUE(std::fabs(angleDifference(current, 200.0f)) <= 1.0f);
}

// =============================================================================
// Geodesy
// =============================================================================

static void test_haversine_known_distances(void) {
    // Same point.
    assertDoubleWithin(0.001, 0.0, haversineDistance(45.0, 9.0, 45.0, 9.0));

    // One degree of latitude, anywhere.
    assertDoubleWithin(2.0, kMetresPerDegree, haversineDistance(0.0, 0.0, 1.0, 0.0));
    assertDoubleWithin(2.0, kMetresPerDegree, haversineDistance(41.0, 12.0, 42.0, 12.0));

    // One degree of longitude at the equator equals one of latitude.
    assertDoubleWithin(2.0, kMetresPerDegree, haversineDistance(0.0, 0.0, 0.0, 1.0));

    // At 60 degrees north a degree of longitude is halved (cos 60 = 0.5).
    assertDoubleWithin(60.0, kMetresPerDegree * 0.5,
                       haversineDistance(60.0, 0.0, 60.0, 1.0));

    // Symmetry.
    assertDoubleWithin(0.001, haversineDistance(41.9, 12.5, 45.4, 9.2),
                       haversineDistance(45.4, 9.2, 41.9, 12.5));
}

static void test_initial_bearing_cardinal_cases(void) {
    assertDoubleWithin(0.01, 0.0,   initialBearing(0.0, 0.0, 1.0, 0.0));    // N
    assertDoubleWithin(0.01, 90.0,  initialBearing(0.0, 0.0, 0.0, 1.0));    // E
    assertDoubleWithin(0.01, 180.0, initialBearing(0.0, 0.0, -1.0, 0.0));   // S
    assertDoubleWithin(0.01, 270.0, initialBearing(0.0, 0.0, 0.0, -1.0));   // W

    // Coincident points have no defined bearing; 0 is returned, not NaN.
    const double b = initialBearing(42.0, 13.0, 42.0, 13.0);
    TEST_ASSERT_TRUE(std::isfinite(b));
    assertDoubleWithin(0.001, 0.0, b);

    // Bearing always lands in [0, 360).
    for (double lat = -80.0; lat <= 80.0; lat += 20.0) {
        for (double d = 0.0; d < 360.0; d += 30.0) {
            double la = 0.0, lo = 0.0;
            destinationPoint(lat, 10.0, d, 500.0, la, lo);
            const double got = initialBearing(lat, 10.0, la, lo);
            TEST_ASSERT_TRUE(got >= 0.0 && got < 360.0);
        }
    }
}

/// destinationPoint is the inverse of bearing+distance; round-tripping them
/// exercises both at once.
static void test_destination_point_round_trip(void) {
    const double lat0 = 42.1234;
    const double lon0 = 13.5678;

    for (double bearing = 0.0; bearing < 360.0; bearing += 15.0) {
        for (double dist : {5.0, 100.0, 2500.0, 25000.0}) {
            double la = 0.0, lo = 0.0;
            destinationPoint(lat0, lon0, bearing, dist, la, lo);

            assertDoubleWithin(dist * 1e-6 + 0.05, dist,
                               haversineDistance(lat0, lon0, la, lo));

            const double back = initialBearing(lat0, lon0, la, lo);
            TEST_ASSERT_TRUE(std::fabs(normalizeAngle180(
                                 static_cast<float>(back - bearing))) < 0.05f);
        }
    }
}

static void test_coordinate_validation(void) {
    TEST_ASSERT_TRUE(isValidCoordinate(42.0, 13.0));
    TEST_ASSERT_TRUE(isValidCoordinate(-33.9, 151.2));
    TEST_ASSERT_TRUE(isValidCoordinate(90.0, 180.0));

    // A GPS with no fix reports exactly 0/0.
    TEST_ASSERT_FALSE(isValidCoordinate(0.0, 0.0));
    TEST_ASSERT_FALSE(isValidCoordinate(91.0, 0.0));
    TEST_ASSERT_FALSE(isValidCoordinate(-91.0, 0.0));
    TEST_ASSERT_FALSE(isValidCoordinate(0.0, 181.0));
    TEST_ASSERT_FALSE(isValidCoordinate(0.0, -181.0));
    TEST_ASSERT_FALSE(isValidCoordinate(NAN, 12.0));
    TEST_ASSERT_FALSE(isValidCoordinate(42.0, INFINITY));
}

static void test_cardinal_sectors(void) {
    TEST_ASSERT_EQUAL_STRING("N",  cardinalShort(0.0f));
    TEST_ASSERT_EQUAL_STRING("N",  cardinalShort(359.0f));
    TEST_ASSERT_EQUAL_STRING("N",  cardinalShort(22.0f));
    TEST_ASSERT_EQUAL_STRING("NE", cardinalShort(45.0f));
    TEST_ASSERT_EQUAL_STRING("E",  cardinalShort(90.0f));
    TEST_ASSERT_EQUAL_STRING("SE", cardinalShort(135.0f));
    TEST_ASSERT_EQUAL_STRING("S",  cardinalShort(180.0f));
    TEST_ASSERT_EQUAL_STRING("SW", cardinalShort(225.0f));
    TEST_ASSERT_EQUAL_STRING("W",  cardinalShort(270.0f));
    TEST_ASSERT_EQUAL_STRING("NW", cardinalShort(315.0f));

    TEST_ASSERT_EQUAL_STRING("Nord",       cardinalItalian(0.0f));
    TEST_ASSERT_EQUAL_STRING("Sud-Ovest",  cardinalItalian(225.0f));

    // Index must stay in range for any input, including nonsense.
    for (float a = -1000.0f; a <= 1000.0f; a += 3.0f) {
        TEST_ASSERT_TRUE(cardinalIndex(a) < 8);
    }
    TEST_ASSERT_TRUE(cardinalIndex(NAN) < 8);
}

// =============================================================================
// Local projection
// =============================================================================

static void test_local_projection(void) {
    LocalProjection proj;
    TEST_ASSERT_FALSE(proj.hasReference());

    // Without a reference everything collapses to the origin instead of
    // producing garbage.
    Vec2 nothing = proj.project(42.0, 13.0);
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 0.0f, nothing.x);
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 0.0f, nothing.y);

    proj.setReference(42.0, 13.0);
    TEST_ASSERT_TRUE(proj.hasReference());

    Vec2 origin = proj.project(42.0, 13.0);
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 0.0f, origin.x);
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 0.0f, origin.y);

    // 0.001 degrees north.
    Vec2 north = proj.project(42.001, 13.0);
    TEST_ASSERT_FLOAT_WITHIN(0.5f, 0.0f, north.x);
    TEST_ASSERT_FLOAT_WITHIN(0.5f, static_cast<float>(kMetresPerDegree * 0.001), north.y);

    // 0.001 degrees east, shrunk by cos(latitude).
    Vec2 east = proj.project(42.0, 13.001);
    TEST_ASSERT_FLOAT_WITHIN(0.5f,
        static_cast<float>(kMetresPerDegree * 0.001 * std::cos(degToRad(42.0))),
        east.x);
    TEST_ASSERT_FLOAT_WITHIN(0.5f, 0.0f, east.y);

    // The projection must agree with haversine over walking distances.
    double la = 0.0, lo = 0.0;
    destinationPoint(42.0, 13.0, 37.0, 1800.0, la, lo);
    Vec2 p = proj.project(la, lo);
    const float planar = std::sqrt(p.x * p.x + p.y * p.y);
    TEST_ASSERT_FLOAT_WITHIN(1.5f, 1800.0f, planar);
    TEST_ASSERT_FLOAT_WITHIN(0.2f, 37.0f, planarBearing(Vec2{0, 0}, p));

    // Round trip back to degrees.
    double backLat = 0.0, backLon = 0.0;
    proj.unproject(p, backLat, backLon);
    assertDoubleWithin(1e-6, la, backLat);
    assertDoubleWithin(1e-6, lo, backLon);

    proj.reset();
    TEST_ASSERT_FALSE(proj.hasReference());
}

/// A track crossing the antimeridian must not jump half the planet.
static void test_local_projection_antimeridian(void) {
    LocalProjection proj;
    proj.setReference(0.0, 179.999);
    Vec2 p = proj.project(0.0, -179.999);
    // 0.002 degrees of longitude at the equator is about 222 m.
    TEST_ASSERT_FLOAT_WITHIN(2.0f, 222.4f, p.x);
}

// =============================================================================
// Segment geometry
// =============================================================================

static void test_nearest_point_on_segment(void) {
    const Vec2 a{0.0f, 0.0f};
    const Vec2 b{10.0f, 0.0f};   // due east

    // Perpendicular from above the middle.
    SegmentResult r = nearestPointOnSegment(Vec2{5.0f, 5.0f}, a, b);
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 5.0f, r.nearest.x);
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 0.0f, r.nearest.y);
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 5.0f, r.distance);
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 0.5f, r.t);
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 5.0f, r.alongTrack);
    // North of an eastward course means to the LEFT, so negative.
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, -5.0f, r.crossTrack);

    // South of the same course means to the right: positive.
    r = nearestPointOnSegment(Vec2{5.0f, -5.0f}, a, b);
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 5.0f, r.crossTrack);

    // Before the start: clamped to a.
    r = nearestPointOnSegment(Vec2{-4.0f, 3.0f}, a, b);
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 0.0f, r.t);
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 0.0f, r.alongTrack);
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 5.0f, r.distance);

    // Past the end: clamped to b.
    r = nearestPointOnSegment(Vec2{16.0f, 8.0f}, a, b);
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 1.0f, r.t);
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 10.0f, r.alongTrack);
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 10.0f, r.distance);

    // Exactly on the segment.
    r = nearestPointOnSegment(Vec2{3.0f, 0.0f}, a, b);
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 0.0f, r.distance);
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 0.0f, r.crossTrack);
}

/// A zero-length segment appears whenever the GPS repeats a position; it must
/// not divide by zero.
static void test_degenerate_segment(void) {
    const Vec2 a{7.0f, 7.0f};
    SegmentResult r = nearestPointOnSegment(Vec2{7.0f, 10.0f}, a, a);
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 3.0f, r.distance);
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 0.0f, r.t);
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 0.0f, r.alongTrack);
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 7.0f, r.nearest.x);
    TEST_ASSERT_TRUE(std::isfinite(r.crossTrack));
}

static void test_distance_and_planar_bearing(void) {
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 5.0f, distance(Vec2{0, 0}, Vec2{3, 4}));
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 0.0f, distance(Vec2{2, 2}, Vec2{2, 2}));

    TEST_ASSERT_FLOAT_WITHIN(1e-2f, 0.0f,   planarBearing(Vec2{0, 0}, Vec2{0, 1}));
    TEST_ASSERT_FLOAT_WITHIN(1e-2f, 90.0f,  planarBearing(Vec2{0, 0}, Vec2{1, 0}));
    TEST_ASSERT_FLOAT_WITHIN(1e-2f, 180.0f, planarBearing(Vec2{0, 0}, Vec2{0, -1}));
    TEST_ASSERT_FLOAT_WITHIN(1e-2f, 270.0f, planarBearing(Vec2{0, 0}, Vec2{-1, 0}));
    TEST_ASSERT_FLOAT_WITHIN(1e-2f, 45.0f,  planarBearing(Vec2{0, 0}, Vec2{1, 1}));
    // Identical points: defined, not NaN.
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 0.0f, planarBearing(Vec2{4, 4}, Vec2{4, 4}));
}

static void test_travel_time_estimate(void) {
    TEST_ASSERT_FLOAT_WITHIN(1e-2f, 50.0f, estimateTravelSeconds(100.0f, 2.0f, 0.4f));
    // Standing still uses the floor speed instead of dividing by zero.
    TEST_ASSERT_FLOAT_WITHIN(1e-2f, 250.0f, estimateTravelSeconds(100.0f, 0.0f, 0.4f));
    TEST_ASSERT_FLOAT_WITHIN(1e-2f, 250.0f, estimateTravelSeconds(100.0f, -3.0f, 0.4f));
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 0.0f, estimateTravelSeconds(0.0f, 2.0f, 0.4f));
    TEST_ASSERT_TRUE(std::isfinite(estimateTravelSeconds(100.0f, NAN, 0.4f)));
}

// =============================================================================
// Display projection
// =============================================================================

static Viewport mapViewport(void) {
    Viewport vp;
    vp.x = 0;
    vp.y = 0;
    vp.w = 80;
    vp.h = 160;
    vp.padding = 4;
    return vp;
}

static void test_projection_north_up(void) {
    TrackProjection tp;
    tp.setViewport(mapViewport());
    tp.setCenter(Vec2{0.0f, 0.0f});
    tp.setScale(1.0f);
    tp.setRotation(0.0f);

    // The centre of the world lands in the centre of the viewport.
    ScreenPoint c = tp.toScreen(Vec2{0.0f, 0.0f});
    TEST_ASSERT_EQUAL_INT(40, c.x);
    TEST_ASSERT_EQUAL_INT(80, c.y);

    // East is right.
    ScreenPoint e = tp.toScreen(Vec2{10.0f, 0.0f});
    TEST_ASSERT_EQUAL_INT(50, e.x);
    TEST_ASSERT_EQUAL_INT(80, e.y);

    // North is UP, i.e. a smaller y. Getting this sign wrong mirrors the map.
    ScreenPoint n = tp.toScreen(Vec2{0.0f, 10.0f});
    TEST_ASSERT_EQUAL_INT(40, n.x);
    TEST_ASSERT_EQUAL_INT(70, n.y);

    ScreenPoint s = tp.toScreen(Vec2{0.0f, -10.0f});
    TEST_ASSERT_EQUAL_INT(90, s.y);
}

/// In course-up the direction of travel must point up the screen.
static void test_projection_course_up(void) {
    TrackProjection tp;
    tp.setViewport(mapViewport());
    tp.setCenter(Vec2{0.0f, 0.0f});
    tp.setScale(1.0f);
    tp.setRotation(90.0f);   // heading east

    // A point due east of the user is now straight ahead: same x, smaller y.
    ScreenPoint ahead = tp.toScreen(Vec2{10.0f, 0.0f});
    TEST_ASSERT_EQUAL_INT(40, ahead.x);
    TEST_ASSERT_EQUAL_INT(70, ahead.y);

    // North is now to the left.
    ScreenPoint left = tp.toScreen(Vec2{0.0f, 10.0f});
    TEST_ASSERT_EQUAL_INT(30, left.x);
    TEST_ASSERT_EQUAL_INT(80, left.y);
}

static void test_projection_round_trip(void) {
    TrackProjection tp;
    tp.setViewport(mapViewport());
    tp.setCenter(Vec2{123.0f, -45.0f});
    tp.setScale(2.0f);

    for (float rot : {0.0f, 37.0f, 90.0f, 180.0f, 271.5f}) {
        tp.setRotation(rot);
        for (int16_t px = 0; px < 80; px += 13) {
            for (int16_t py = 0; py < 160; py += 17) {
                ScreenPoint sp{px, py};
                Vec2 world = tp.toWorld(sp);
                ScreenPoint back = tp.toScreen(world);
                TEST_ASSERT_INT_WITHIN(1, px, back.x);
                TEST_ASSERT_INT_WITHIN(1, py, back.y);
            }
        }
    }
}

/// Auto-fit must use the whole viewport without letting anything escape it,
/// and must keep the aspect ratio so a square loop stays square.
static void test_projection_fit_points(void) {
    TrackProjection tp;
    tp.setViewport(mapViewport());
    tp.setRotation(0.0f);

    // A purely vertical 100 m run.
    const Vec2 line[2] = {Vec2{0.0f, 0.0f}, Vec2{0.0f, 100.0f}};
    tp.fitPoints(line, 2);

    ScreenPoint bottom = tp.toScreen(line[0]);
    ScreenPoint top    = tp.toScreen(line[1]);
    TEST_ASSERT_EQUAL_INT(156, bottom.y);   // 160 - padding
    TEST_ASSERT_EQUAL_INT(4, top.y);        // padding
    TEST_ASSERT_EQUAL_INT(40, bottom.x);
    TEST_ASSERT_EQUAL_INT(40, top.x);

    // A square: the narrow axis (80 px) must be the binding constraint, and
    // both axes must share the same scale.
    const Vec2 square[4] = {Vec2{0, 0}, Vec2{100, 0}, Vec2{100, 100}, Vec2{0, 100}};
    tp.fitPoints(square, 4);
    ScreenPoint sw = tp.toScreen(square[0]);
    ScreenPoint se = tp.toScreen(square[1]);
    ScreenPoint nw = tp.toScreen(square[3]);
    TEST_ASSERT_EQUAL_INT(4, sw.x);
    TEST_ASSERT_EQUAL_INT(76, se.x);
    TEST_ASSERT_EQUAL_INT(72, se.x - sw.x);
    TEST_ASSERT_EQUAL_INT(72, sw.y - nw.y);   // identical extent: square kept

    // Everything must land inside the viewport.
    for (const Vec2& p : square) {
        ScreenPoint sp = tp.toScreen(p);
        TEST_ASSERT_TRUE(tp.isVisible(sp, 0));
    }
}

/// A single point has no extent; the fit must not divide by zero.
static void test_projection_fit_degenerate(void) {
    TrackProjection tp;
    tp.setViewport(mapViewport());

    const Vec2 single[1] = {Vec2{500.0f, -300.0f}};
    tp.fitPoints(single, 1);
    TEST_ASSERT_TRUE(std::isfinite(tp.scale()));
    TEST_ASSERT_TRUE(tp.scale() > 0.0f);

    ScreenPoint sp = tp.toScreen(single[0]);
    TEST_ASSERT_EQUAL_INT(40, sp.x);
    TEST_ASSERT_EQUAL_INT(80, sp.y);

    // Empty input must be a no-op, not a crash.
    const float before = tp.scale();
    tp.fitPoints(nullptr, 0);
    tp.fitPoints(single, 0);
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, before, tp.scale());
}

static void test_projection_scale_is_clamped(void) {
    TrackProjection tp;
    tp.setViewport(mapViewport());

    tp.setScale(1e9f);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, TrackProjection::MAX_SCALE_PX_PER_M, tp.scale());

    tp.setScale(1e-9f);
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, TrackProjection::MIN_SCALE_PX_PER_M, tp.scale());

    tp.setScale(0.0f);
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, TrackProjection::DEFAULT_SCALE_PX_PER_M, tp.scale());

    tp.setScale(NAN);
    TEST_ASSERT_TRUE(std::isfinite(tp.scale()));
}

static void test_line_clipping(void) {
    TrackProjection tp;
    tp.setViewport(mapViewport());

    // Wholly inside: unchanged.
    ScreenPoint a{10, 10};
    ScreenPoint b{70, 150};
    TEST_ASSERT_TRUE(tp.clipLine(a, b));
    TEST_ASSERT_EQUAL_INT(10, a.x);
    TEST_ASSERT_EQUAL_INT(150, b.y);

    // Wholly outside on the same side: rejected.
    a = ScreenPoint{-50, 10};
    b = ScreenPoint{-10, 20};
    TEST_ASSERT_FALSE(tp.clipLine(a, b));

    a = ScreenPoint{10, 200};
    b = ScreenPoint{20, 300};
    TEST_ASSERT_FALSE(tp.clipLine(a, b));

    // Crossing the left border: the outside endpoint moves onto x = 0.
    a = ScreenPoint{-20, 80};
    b = ScreenPoint{40, 80};
    TEST_ASSERT_TRUE(tp.clipLine(a, b));
    TEST_ASSERT_EQUAL_INT(0, a.x);
    TEST_ASSERT_EQUAL_INT(80, a.y);
    TEST_ASSERT_EQUAL_INT(40, b.x);

    // Crossing both borders: both endpoints pulled in, and the result must
    // lie inside the viewport.
    a = ScreenPoint{-100, 80};
    b = ScreenPoint{300, 80};
    TEST_ASSERT_TRUE(tp.clipLine(a, b));
    TEST_ASSERT_TRUE(tp.isVisible(a, 0));
    TEST_ASSERT_TRUE(tp.isVisible(b, 0));
}

static void test_scale_bar_picks_round_numbers(void) {
    TrackProjection tp;
    tp.setViewport(mapViewport());

    tp.setScale(1.0f);            // 1 px = 1 m
    float metres = 0.0f;
    int16_t pixels = 0;
    tp.scaleBar(40, metres, pixels);
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 20.0f, metres);
    TEST_ASSERT_EQUAL_INT(20, pixels);
    TEST_ASSERT_TRUE(pixels <= 40);

    tp.setScale(0.1f);            // 1 px = 10 m
    tp.scaleBar(40, metres, pixels);
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 200.0f, metres);
    TEST_ASSERT_EQUAL_INT(20, pixels);

    // Degenerate request must not produce garbage.
    tp.scaleBar(0, metres, pixels);
    TEST_ASSERT_EQUAL_INT(0, pixels);
}

// =============================================================================
// Simplification
// =============================================================================

static void test_simplify_collinear_points(void) {
    const Vec2 line[5] = {{0, 0}, {1, 0}, {2, 0}, {3, 0}, {4, 0}};
    uint8_t scratch[5];
    uint16_t out[5];

    const size_t n = simplifyPolyline(line, 5, 0.5f, scratch, out, 5);
    TEST_ASSERT_EQUAL_UINT32(2u, static_cast<uint32_t>(n));
    TEST_ASSERT_EQUAL_UINT16(0, out[0]);
    TEST_ASSERT_EQUAL_UINT16(4, out[1]);
}

static void test_simplify_keeps_significant_corner(void) {
    const Vec2 spike[5] = {{0, 0}, {1, 0}, {2, 5}, {3, 0}, {4, 0}};
    uint8_t scratch[5];
    uint16_t out[5];

    // Tolerance 1.0 m: the apex is 5 m off the chord so it survives, while the
    // shoulders at (1,0) and (3,0) sit 0.93 m from their own sub-chords and are
    // correctly discarded. A tolerance below 0.93 would legitimately keep all
    // five points - that is Douglas-Peucker working, not a bug.
    const size_t n = simplifyPolyline(spike, 5, 1.0f, scratch, out, 5);
    TEST_ASSERT_EQUAL_UINT32(3u, static_cast<uint32_t>(n));
    TEST_ASSERT_EQUAL_UINT16(0, out[0]);
    TEST_ASSERT_EQUAL_UINT16(2, out[1]);
    TEST_ASSERT_EQUAL_UINT16(4, out[2]);

    // A tolerance larger than the spike flattens it away.
    const size_t coarse = simplifyPolyline(spike, 5, 10.0f, scratch, out, 5);
    TEST_ASSERT_EQUAL_UINT32(2u, static_cast<uint32_t>(coarse));
}

static void test_simplify_edge_cases(void) {
    const Vec2 pts[3] = {{0, 0}, {1, 1}, {2, 2}};
    uint8_t scratch[3];
    uint16_t out[3];

    // Zero tolerance keeps everything.
    TEST_ASSERT_EQUAL_UINT32(3u, static_cast<uint32_t>(
        simplifyPolyline(pts, 3, 0.0f, scratch, out, 3)));

    // Single point.
    TEST_ASSERT_EQUAL_UINT32(1u, static_cast<uint32_t>(
        simplifyPolyline(pts, 1, 1.0f, scratch, out, 3)));

    // Null and empty inputs.
    TEST_ASSERT_EQUAL_UINT32(0u, static_cast<uint32_t>(
        simplifyPolyline(nullptr, 5, 1.0f, scratch, out, 3)));
    TEST_ASSERT_EQUAL_UINT32(0u, static_cast<uint32_t>(
        simplifyPolyline(pts, 0, 1.0f, scratch, out, 3)));
    TEST_ASSERT_EQUAL_UINT32(0u, static_cast<uint32_t>(
        simplifyPolyline(pts, 3, 1.0f, scratch, out, 0)));
}

/// The output must never overrun the caller's buffer, and must still start and
/// end at the true endpoints.
static void test_simplify_respects_capacity(void) {
    constexpr size_t kN = 200;
    Vec2 zigzag[kN];
    uint8_t scratch[kN];
    uint16_t out[8];

    for (size_t i = 0; i < kN; ++i) {
        zigzag[i].x = static_cast<float>(i);
        zigzag[i].y = (i % 2 == 0) ? 0.0f : 20.0f;   // every point is significant
    }

    const size_t n = simplifyPolyline(zigzag, kN, 0.1f, scratch, out, 8);
    TEST_ASSERT_TRUE(n <= 8);
    TEST_ASSERT_TRUE(n >= 2);
    TEST_ASSERT_EQUAL_UINT16(0, out[0]);
    TEST_ASSERT_EQUAL_UINT16(kN - 1, out[n - 1]);
    for (size_t i = 1; i < n; ++i) {
        TEST_ASSERT_TRUE(out[i] > out[i - 1]);   // strictly ascending
    }
}

static void test_decimate_uniform(void) {
    uint16_t out[5];

    // Fewer points than capacity: identity.
    TEST_ASSERT_EQUAL_UINT32(3u, static_cast<uint32_t>(decimateUniform(3, out, 5)));
    TEST_ASSERT_EQUAL_UINT16(0, out[0]);
    TEST_ASSERT_EQUAL_UINT16(2, out[2]);

    // 10 points into 3 slots: first, middle, last.
    TEST_ASSERT_EQUAL_UINT32(3u, static_cast<uint32_t>(decimateUniform(10, out, 3)));
    TEST_ASSERT_EQUAL_UINT16(0, out[0]);
    TEST_ASSERT_EQUAL_UINT16(4, out[1]);
    TEST_ASSERT_EQUAL_UINT16(9, out[2]);

    TEST_ASSERT_EQUAL_UINT32(1u, static_cast<uint32_t>(decimateUniform(100, out, 1)));
    TEST_ASSERT_EQUAL_UINT32(0u, static_cast<uint32_t>(decimateUniform(0, out, 5)));
    TEST_ASSERT_EQUAL_UINT32(0u, static_cast<uint32_t>(decimateUniform(5, nullptr, 5)));
}

static void test_polyline_length(void) {
    const Vec2 pts[4] = {{0, 0}, {3, 4}, {3, 4}, {6, 8}};
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 10.0f, polylineLength(pts, 4));
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 0.0f, polylineLength(pts, 1));
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 0.0f, polylineLength(nullptr, 4));
}

// =============================================================================
// Numeric helpers
// =============================================================================

static void test_math_statistics(void) {
    const float v[5] = {2.0f, 4.0f, 4.0f, 4.0f, 6.0f};
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 4.0f, math::mean(v, 5));
    // Sample standard deviation (n-1): sqrt(8/4) = 1.4142
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 1.41421f, math::standardDeviation(v, 5));

    // Degenerate inputs return 0 rather than NaN.
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 0.0f, math::mean(nullptr, 5));
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 0.0f, math::mean(v, 0));
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 0.0f, math::standardDeviation(v, 1));
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 0.0f, math::standardDeviation(v, 0));
}

static void test_math_linear_regression(void) {
    // Perfect line y = 2x + 1.
    const float x[4] = {0.0f, 1.0f, 2.0f, 3.0f};
    const float y[4] = {1.0f, 3.0f, 5.0f, 7.0f};
    math::LinearFit fit = math::linearRegression(x, y, 4);
    TEST_ASSERT_TRUE(fit.valid);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 2.0f, fit.slope);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 1.0f, fit.intercept);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 1.0f, fit.r);

    // Perfectly anti-correlated.
    const float yDown[4] = {7.0f, 5.0f, 3.0f, 1.0f};
    fit = math::linearRegression(x, yDown, 4);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, -1.0f, fit.r);

    // Vertical data: no line can be fitted.
    const float xFlat[3] = {5.0f, 5.0f, 5.0f};
    const float yAny[3]  = {1.0f, 2.0f, 3.0f};
    fit = math::linearRegression(xFlat, yAny, 3);
    TEST_ASSERT_FALSE(fit.valid);

    fit = math::linearRegression(x, y, 1);
    TEST_ASSERT_FALSE(fit.valid);
    fit = math::linearRegression(nullptr, nullptr, 4);
    TEST_ASSERT_FALSE(fit.valid);
}

static void test_math_helpers(void) {
    TEST_ASSERT_EQUAL_INT(5, math::clamp(9, 0, 5));
    TEST_ASSERT_EQUAL_INT(0, math::clamp(-3, 0, 5));
    TEST_ASSERT_EQUAL_INT(3, math::clamp(3, 0, 5));

    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 5.0f, math::lerp(0.0f, 10.0f, 0.5f));

    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 50.0f, math::mapRange(5.0f, 0.0f, 10.0f, 0.0f, 100.0f));
    // Degenerate source range returns the low output instead of dividing by 0.
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 7.0f, math::mapRange(5.0f, 3.0f, 3.0f, 7.0f, 99.0f));

    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 2.5f, math::lowPass(0.0f, 10.0f, 0.25f));
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.0f, math::lowPass(0.0f, 10.0f, -1.0f));
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 10.0f, math::lowPass(0.0f, 10.0f, 5.0f));

    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 3.14f, math::roundTo(3.14159f, 2));
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 3.0f, math::roundTo(3.14159f, 0));
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, -2.72f, math::roundTo(-2.71828f, 2));

    TEST_ASSERT_TRUE(math::isFiniteValue(1.0f));
    TEST_ASSERT_FALSE(math::isFiniteValue(NAN));
    TEST_ASSERT_FALSE(math::isFiniteValue(INFINITY));
}

int main(int, char**) {
    UNITY_BEGIN();

    RUN_TEST(test_normalize_angle_360);
    RUN_TEST(test_normalize_angle_180);
    RUN_TEST(test_angle_difference_wraps_correctly);
    RUN_TEST(test_interpolate_angle_takes_short_arc);
    RUN_TEST(test_smooth_angle_dead_zone_and_slew_limit);

    RUN_TEST(test_haversine_known_distances);
    RUN_TEST(test_initial_bearing_cardinal_cases);
    RUN_TEST(test_destination_point_round_trip);
    RUN_TEST(test_coordinate_validation);
    RUN_TEST(test_cardinal_sectors);

    RUN_TEST(test_local_projection);
    RUN_TEST(test_local_projection_antimeridian);

    RUN_TEST(test_nearest_point_on_segment);
    RUN_TEST(test_degenerate_segment);
    RUN_TEST(test_distance_and_planar_bearing);
    RUN_TEST(test_travel_time_estimate);

    RUN_TEST(test_projection_north_up);
    RUN_TEST(test_projection_course_up);
    RUN_TEST(test_projection_round_trip);
    RUN_TEST(test_projection_fit_points);
    RUN_TEST(test_projection_fit_degenerate);
    RUN_TEST(test_projection_scale_is_clamped);
    RUN_TEST(test_line_clipping);
    RUN_TEST(test_scale_bar_picks_round_numbers);

    RUN_TEST(test_simplify_collinear_points);
    RUN_TEST(test_simplify_keeps_significant_corner);
    RUN_TEST(test_simplify_edge_cases);
    RUN_TEST(test_simplify_respects_capacity);
    RUN_TEST(test_decimate_uniform);
    RUN_TEST(test_polyline_length);

    RUN_TEST(test_math_statistics);
    RUN_TEST(test_math_linear_regression);
    RUN_TEST(test_math_helpers);

    return UNITY_END();
}
