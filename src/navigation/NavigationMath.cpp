#include "navigation/NavigationMath.h"

#include <cmath>

#include "utils/MathUtils.h"

namespace ts {
namespace nav {
namespace {

/// Latitude/longitude within one metre of each other, used to detect the
/// degenerate "same point" case where a bearing has no meaning.
constexpr double COINCIDENT_EPS_DEG = 1e-9;

}  // namespace

// -----------------------------------------------------------------------------
// Angles
// -----------------------------------------------------------------------------

float normalizeAngle180(float deg) {
    if (!std::isfinite(deg)) {
        return 0.0f;
    }
    // Shift into (0, 360] first, then subtract 180 to land in (-180, +180].
    // The <= keeps an exact 0 (i.e. deg = +/-180) on the +180 side rather than
    // producing -180, so the range stays half-open and consistent.
    float a = std::fmod(deg + 180.0f, 360.0f);
    if (a <= 0.0f) {
        a += 360.0f;
    }
    return a - 180.0f;
}

float normalizeAngle360(float deg) {
    if (!std::isfinite(deg)) {
        return 0.0f;
    }
    float a = std::fmod(deg, 360.0f);
    if (a < 0.0f) {
        a += 360.0f;
    }
    // fmod of a tiny negative value can round to exactly 360.0f after the
    // correction above; fold it back so the range stays half-open.
    if (a >= 360.0f) {
        a = 0.0f;
    }
    return a;
}

float angleDifference(float fromDeg, float toDeg) {
    return normalizeAngle180(toDeg - fromDeg);
}

float interpolateAngle(float fromDeg, float toDeg, float t) {
    const float k = math::clamp(t, 0.0f, 1.0f);
    return normalizeAngle360(fromDeg + angleDifference(fromDeg, toDeg) * k);
}

float smoothAngleTowards(float current, float target, float dtSeconds,
                         float deadZoneDeg, float maxRateDps, float alpha) {
    const float error = angleDifference(current, target);

    // Inside the dead zone the display simply does not move. This is what
    // keeps the map still while the user stands with the device in hand.
    if (std::fabs(error) <= deadZoneDeg) {
        return normalizeAngle360(current);
    }

    // Exponential approach towards the target...
    float step = error * math::clamp(alpha, 0.0f, 1.0f);

    // ...but never faster than the slew limit, so a large correction sweeps
    // smoothly instead of snapping.
    if (dtSeconds > 0.0f && maxRateDps > 0.0f) {
        const float maxStep = maxRateDps * dtSeconds;
        step = math::clamp(step, -maxStep, maxStep);
    }
    return normalizeAngle360(current + step);
}

// -----------------------------------------------------------------------------
// Geodesy
// -----------------------------------------------------------------------------

double haversineDistance(double lat1, double lon1, double lat2, double lon2) {
    const double phi1 = degToRad(lat1);
    const double phi2 = degToRad(lat2);
    const double dPhi = degToRad(lat2 - lat1);
    const double dLam = degToRad(lon2 - lon1);

    const double sinDPhi = std::sin(dPhi * 0.5);
    const double sinDLam = std::sin(dLam * 0.5);

    double a = sinDPhi * sinDPhi +
               std::cos(phi1) * std::cos(phi2) * sinDLam * sinDLam;
    // Guard against a > 1 from accumulated rounding at antipodal points.
    if (a > 1.0) {
        a = 1.0;
    } else if (a < 0.0) {
        a = 0.0;
    }
    return 2.0 * EARTH_RADIUS_M * std::asin(std::sqrt(a));
}

double initialBearing(double lat1, double lon1, double lat2, double lon2) {
    if (std::fabs(lat1 - lat2) < COINCIDENT_EPS_DEG &&
        std::fabs(lon1 - lon2) < COINCIDENT_EPS_DEG) {
        return 0.0;  // undefined for coincident points
    }

    const double phi1 = degToRad(lat1);
    const double phi2 = degToRad(lat2);
    const double dLam = degToRad(lon2 - lon1);

    const double y = std::sin(dLam) * std::cos(phi2);
    const double x = std::cos(phi1) * std::sin(phi2) -
                     std::sin(phi1) * std::cos(phi2) * std::cos(dLam);

    double brg = radToDeg(std::atan2(y, x));
    brg = std::fmod(brg + 360.0, 360.0);
    return brg;
}

void destinationPoint(double lat, double lon, double bearingDeg, double distanceM,
                      double& outLat, double& outLon) {
    const double delta = distanceM / EARTH_RADIUS_M;
    const double theta = degToRad(bearingDeg);
    const double phi1  = degToRad(lat);
    const double lam1  = degToRad(lon);

    const double sinPhi2 = std::sin(phi1) * std::cos(delta) +
                           std::cos(phi1) * std::sin(delta) * std::cos(theta);
    const double phi2 = std::asin(math::clamp(sinPhi2, -1.0, 1.0));

    const double lam2 = lam1 + std::atan2(std::sin(theta) * std::sin(delta) * std::cos(phi1),
                                          std::cos(delta) - std::sin(phi1) * std::sin(phi2));

    outLat = radToDeg(phi2);
    // Normalise longitude into [-180, 180].
    outLon = std::fmod(radToDeg(lam2) + 540.0, 360.0) - 180.0;
}

bool isValidCoordinate(double lat, double lon) {
    if (!std::isfinite(lat) || !std::isfinite(lon)) {
        return false;
    }
    if (lat < -90.0 || lat > 90.0 || lon < -180.0 || lon > 180.0) {
        return false;
    }
    // A NEO-6M reports exactly 0/0 before it has ever had a fix. Real hiking
    // never happens in the Gulf of Guinea, so treat it as "no position".
    if (std::fabs(lat) < 1e-9 && std::fabs(lon) < 1e-9) {
        return false;
    }
    return true;
}

// -----------------------------------------------------------------------------
// Cardinal directions
// -----------------------------------------------------------------------------

uint8_t cardinalIndex(float bearingDeg) {
    const float b = normalizeAngle360(bearingDeg);
    // Each sector is 45 deg wide and centred on its label, so shift by 22.5.
    return static_cast<uint8_t>(static_cast<int>((b + 22.5f) / 45.0f) % 8);
}

const char* cardinalShort(float bearingDeg) {
    static const char* kLabels[8] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
    return kLabels[cardinalIndex(bearingDeg)];
}

const char* cardinalItalian(float bearingDeg) {
    static const char* kLabels[8] = {"Nord",   "Nord-Est", "Est",   "Sud-Est",
                                     "Sud",    "Sud-Ovest", "Ovest", "Nord-Ovest"};
    return kLabels[cardinalIndex(bearingDeg)];
}

// -----------------------------------------------------------------------------
// LocalProjection
// -----------------------------------------------------------------------------

void LocalProjection::setReference(double lat, double lon) {
    refLat_ = lat;
    refLon_ = lon;
    cosRef_ = std::cos(degToRad(lat));
    // Near the poles cos(lat) collapses and the projection would blow up the
    // longitude scale. Clamp it; the device is not designed for polar use and
    // this keeps the maths finite instead of producing NaN on screen.
    if (cosRef_ < 1e-6) {
        cosRef_ = 1e-6;
    }
    hasRef_ = true;
}

void LocalProjection::reset() {
    refLat_ = 0.0;
    refLon_ = 0.0;
    cosRef_ = 1.0;
    hasRef_ = false;
}

Vec2 LocalProjection::project(double lat, double lon) const {
    if (!hasRef_) {
        return Vec2{0.0f, 0.0f};
    }
    // Longitude difference must be wrapped so a track crossing the antimeridian
    // does not produce a 40 000 km jump.
    double dLon = lon - refLon_;
    if (dLon > 180.0) {
        dLon -= 360.0;
    } else if (dLon < -180.0) {
        dLon += 360.0;
    }

    Vec2 out;
    out.x = static_cast<float>(EARTH_RADIUS_M * degToRad(dLon) * cosRef_);
    out.y = static_cast<float>(EARTH_RADIUS_M * degToRad(lat - refLat_));
    return out;
}

void LocalProjection::unproject(Vec2 p, double& outLat, double& outLon) const {
    if (!hasRef_) {
        outLat = 0.0;
        outLon = 0.0;
        return;
    }
    outLat = refLat_ + radToDeg(static_cast<double>(p.y) / EARTH_RADIUS_M);
    outLon = refLon_ + radToDeg(static_cast<double>(p.x) / (EARTH_RADIUS_M * cosRef_));
}

// -----------------------------------------------------------------------------
// Segment geometry
// -----------------------------------------------------------------------------

SegmentResult nearestPointOnSegment(Vec2 p, Vec2 a, Vec2 b) {
    SegmentResult r;

    const float dx = b.x - a.x;
    const float dy = b.y - a.y;
    const float lenSq = dx * dx + dy * dy;

    if (lenSq < 1e-12f) {
        // Degenerate segment: both endpoints coincide.
        r.nearest    = a;
        r.t          = 0.0f;
        r.alongTrack = 0.0f;
        r.distance   = distance(p, a);
        r.crossTrack = r.distance;  // no travel direction to sign against
        return r;
    }

    const float vx = p.x - a.x;
    const float vy = p.y - a.y;

    float t = (vx * dx + vy * dy) / lenSq;
    t = math::clamp(t, 0.0f, 1.0f);

    r.t       = t;
    r.nearest = Vec2{a.x + dx * t, a.y + dy * t};

    const float ex = p.x - r.nearest.x;
    const float ey = p.y - r.nearest.y;
    r.distance = std::sqrt(ex * ex + ey * ey);

    const float len = std::sqrt(lenSq);
    r.alongTrack = t * len;

    // Signed lateral offset of p from the infinite line a->b.
    // In an east/north frame, (d x v).z > 0 means p lies to the LEFT of the
    // direction of travel, so negate it to make "positive == right".
    const float crossZ = (dx * vy - dy * vx) / len;
    r.crossTrack = -crossZ;

    return r;
}

float distancePointToSegment(Vec2 p, Vec2 a, Vec2 b) {
    return nearestPointOnSegment(p, a, b).distance;
}

float distance(Vec2 a, Vec2 b) {
    const float dx = b.x - a.x;
    const float dy = b.y - a.y;
    return std::sqrt(dx * dx + dy * dy);
}

float planarBearing(Vec2 a, Vec2 b) {
    const float dx = b.x - a.x;  // east
    const float dy = b.y - a.y;  // north
    if (std::fabs(dx) < 1e-6f && std::fabs(dy) < 1e-6f) {
        return 0.0f;
    }
    // atan2(east, north) gives the compass convention directly.
    return normalizeAngle360(static_cast<float>(radToDeg(std::atan2(dx, dy))));
}

// -----------------------------------------------------------------------------
// Trip estimates
// -----------------------------------------------------------------------------

float estimateTravelSeconds(float distanceM, float speedMs, float minSpeedMs) {
    if (!(distanceM > 0.0f) || !std::isfinite(distanceM)) {
        return 0.0f;
    }
    const float floorSpeed = (minSpeedMs > 0.0f) ? minSpeedMs : 0.1f;
    float v = speedMs;
    if (!std::isfinite(v) || v < floorSpeed) {
        v = floorSpeed;
    }
    return distanceM / v;
}

}  // namespace nav
}  // namespace ts
