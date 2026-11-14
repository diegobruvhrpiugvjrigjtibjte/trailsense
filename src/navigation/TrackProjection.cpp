#include "navigation/TrackProjection.h"

#include <cmath>

#include "utils/MathUtils.h"

namespace ts {
namespace nav {
namespace {

/// Cohen-Sutherland region codes.
constexpr uint8_t kInside = 0;
constexpr uint8_t kLeft   = 1;
constexpr uint8_t kRight  = 2;
constexpr uint8_t kBottom = 4;
constexpr uint8_t kTop    = 8;

uint8_t regionCode(float x, float y, float xMin, float yMin, float xMax, float yMax) {
    uint8_t code = kInside;
    if (x < xMin) {
        code |= kLeft;
    } else if (x > xMax) {
        code |= kRight;
    }
    if (y < yMin) {
        code |= kTop;
    } else if (y > yMax) {
        code |= kBottom;
    }
    return code;
}

}  // namespace

// -----------------------------------------------------------------------------
// BoundingBox
// -----------------------------------------------------------------------------

void BoundingBox::add(Vec2 p) {
    if (!valid) {
        min   = p;
        max   = p;
        valid = true;
        return;
    }
    if (p.x < min.x) min.x = p.x;
    if (p.y < min.y) min.y = p.y;
    if (p.x > max.x) max.x = p.x;
    if (p.y > max.y) max.y = p.y;
}

Vec2 BoundingBox::center() const {
    if (!valid) {
        return Vec2{0.0f, 0.0f};
    }
    return Vec2{(min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f};
}

float BoundingBox::spanX() const { return valid ? (max.x - min.x) : 0.0f; }
float BoundingBox::spanY() const { return valid ? (max.y - min.y) : 0.0f; }

// -----------------------------------------------------------------------------
// TrackProjection
// -----------------------------------------------------------------------------

void TrackProjection::setRotation(float deg) {
    rotationDeg_ = normalizeAngle360(deg);
    const float r = static_cast<float>(degToRad(rotationDeg_));
    cosRot_ = std::cos(r);
    sinRot_ = std::sin(r);
}

void TrackProjection::setScale(float pixelsPerMetre) {
    if (!std::isfinite(pixelsPerMetre) || pixelsPerMetre <= 0.0f) {
        scale_ = DEFAULT_SCALE_PX_PER_M;
        return;
    }
    scale_ = math::clamp(pixelsPerMetre, MIN_SCALE_PX_PER_M, MAX_SCALE_PX_PER_M);
}

void TrackProjection::rotate(float dx, float dy, float& outX, float& outY) const {
    // Counter-clockwise rotation by the map heading, in the (east, north)
    // frame. A world bearing B ends up at screen bearing B - rotation, which
    // is exactly what course-up means.
    outX = dx * cosRot_ - dy * sinRot_;
    outY = dx * sinRot_ + dy * cosRot_;
}

void TrackProjection::unrotate(float sx, float sy, float& outX, float& outY) const {
    outX =  sx * cosRot_ + sy * sinRot_;
    outY = -sx * sinRot_ + sy * cosRot_;
}

void TrackProjection::fitPoints(const Vec2* points, size_t count) {
    if (points == nullptr || count == 0) {
        return;
    }

    // First pass: world-space bounding box, to get a provisional centre to
    // rotate about.
    BoundingBox world;
    for (size_t i = 0; i < count; ++i) {
        world.add(points[i]);
    }
    const Vec2 pivot = world.center();

    // Second pass: extent measured in the rotated (screen-aligned) frame.
    BoundingBox rotated;
    for (size_t i = 0; i < count; ++i) {
        float rx = 0.0f;
        float ry = 0.0f;
        rotate(points[i].x - pivot.x, points[i].y - pivot.y, rx, ry);
        rotated.add(Vec2{rx, ry});
    }

    // Recentre on the middle of the rotated box, expressed back in world space.
    const Vec2 rotCentre = rotated.center();
    float ox = 0.0f;
    float oy = 0.0f;
    unrotate(rotCentre.x, rotCentre.y, ox, oy);
    center_ = Vec2{pivot.x + ox, pivot.y + oy};

    const float availW = static_cast<float>(viewport_.w - 2 * viewport_.padding);
    const float availH = static_cast<float>(viewport_.h - 2 * viewport_.padding);
    if (availW <= 1.0f || availH <= 1.0f) {
        return;  // viewport too small to fit anything meaningful
    }

    const float spanX = rotated.spanX();
    const float spanY = rotated.spanY();

    // A single point (or a perfectly straight vertical/horizontal run) has zero
    // extent on at least one axis. Only constrain the axes that actually have
    // extent; if neither does, fall back to the default zoom.
    const bool hasX = spanX > 0.01f;
    const bool hasY = spanY > 0.01f;

    if (!hasX && !hasY) {
        setScale(DEFAULT_SCALE_PX_PER_M);
        return;
    }

    float s = MAX_SCALE_PX_PER_M;
    if (hasX) {
        s = math::minOf(s, availW / spanX);
    }
    if (hasY) {
        s = math::minOf(s, availH / spanY);
    }
    setScale(s);
}

void TrackProjection::fitBounds(const BoundingBox& box) {
    if (!box.valid) {
        return;
    }
    // Fit the four corners: after rotation the corners are what define the
    // extent, and fitting them is equivalent to fitting the whole box.
    const Vec2 corners[4] = {
        Vec2{box.min.x, box.min.y},
        Vec2{box.max.x, box.min.y},
        Vec2{box.min.x, box.max.y},
        Vec2{box.max.x, box.max.y},
    };
    fitPoints(corners, 4);
}

ScreenPoint TrackProjection::toScreen(Vec2 world) const {
    float rx = 0.0f;
    float ry = 0.0f;
    rotate(world.x - center_.x, world.y - center_.y, rx, ry);

    const float cx = static_cast<float>(viewport_.x) + static_cast<float>(viewport_.w) * 0.5f;
    const float cy = static_cast<float>(viewport_.y) + static_cast<float>(viewport_.h) * 0.5f;

    // Screen y grows downward, world y grows north: hence the minus.
    const float px = cx + rx * scale_;
    const float py = cy - ry * scale_;

    ScreenPoint out;
    out.x = static_cast<int16_t>(math::clamp(std::lround(px), -32000L, 32000L));
    out.y = static_cast<int16_t>(math::clamp(std::lround(py), -32000L, 32000L));
    return out;
}

Vec2 TrackProjection::toWorld(ScreenPoint screen) const {
    const float cx = static_cast<float>(viewport_.x) + static_cast<float>(viewport_.w) * 0.5f;
    const float cy = static_cast<float>(viewport_.y) + static_cast<float>(viewport_.h) * 0.5f;

    const float rx = (static_cast<float>(screen.x) - cx) / scale_;
    const float ry = (cy - static_cast<float>(screen.y)) / scale_;

    float wx = 0.0f;
    float wy = 0.0f;
    unrotate(rx, ry, wx, wy);
    return Vec2{center_.x + wx, center_.y + wy};
}

bool TrackProjection::isVisible(ScreenPoint p, int16_t margin) const {
    return p.x >= viewport_.x - margin &&
           p.y >= viewport_.y - margin &&
           p.x <= viewport_.x + viewport_.w + margin &&
           p.y <= viewport_.y + viewport_.h + margin;
}

bool TrackProjection::clipLine(ScreenPoint& a, ScreenPoint& b) const {
    const float xMin = static_cast<float>(viewport_.x);
    const float yMin = static_cast<float>(viewport_.y);
    const float xMax = static_cast<float>(viewport_.x + viewport_.w - 1);
    const float yMax = static_cast<float>(viewport_.y + viewport_.h - 1);

    float x0 = static_cast<float>(a.x);
    float y0 = static_cast<float>(a.y);
    float x1 = static_cast<float>(b.x);
    float y1 = static_cast<float>(b.y);

    uint8_t code0 = regionCode(x0, y0, xMin, yMin, xMax, yMax);
    uint8_t code1 = regionCode(x1, y1, xMin, yMin, xMax, yMax);

    // Bounded loop: each iteration moves one endpoint onto a border, and there
    // are only four borders, so eight iterations is a hard ceiling. The counter
    // guarantees termination even if rounding conspires against us.
    for (int guard = 0; guard < 8; ++guard) {
        if ((code0 | code1) == 0) {
            a.x = static_cast<int16_t>(std::lround(x0));
            a.y = static_cast<int16_t>(std::lround(y0));
            b.x = static_cast<int16_t>(std::lround(x1));
            b.y = static_cast<int16_t>(std::lround(y1));
            return true;  // fully inside
        }
        if ((code0 & code1) != 0) {
            return false;  // both outside the same border: trivially rejected
        }

        const uint8_t out = code0 ? code0 : code1;
        float nx = 0.0f;
        float ny = 0.0f;

        if (out & kTop) {
            nx = x0 + (x1 - x0) * (yMin - y0) / (y1 - y0);
            ny = yMin;
        } else if (out & kBottom) {
            nx = x0 + (x1 - x0) * (yMax - y0) / (y1 - y0);
            ny = yMax;
        } else if (out & kRight) {
            ny = y0 + (y1 - y0) * (xMax - x0) / (x1 - x0);
            nx = xMax;
        } else {  // kLeft
            ny = y0 + (y1 - y0) * (xMin - x0) / (x1 - x0);
            nx = xMin;
        }

        if (out == code0) {
            x0 = nx;
            y0 = ny;
            code0 = regionCode(x0, y0, xMin, yMin, xMax, yMax);
        } else {
            x1 = nx;
            y1 = ny;
            code1 = regionCode(x1, y1, xMin, yMin, xMax, yMax);
        }
    }
    return false;
}

void TrackProjection::scaleBar(int16_t maxPixels, float& outMetres,
                               int16_t& outPixels) const {
    outMetres = 1.0f;
    outPixels = 0;
    if (maxPixels <= 0) {
        return;
    }

    const float maxMetres = static_cast<float>(maxPixels) / scale_;

    // Walk the 1-2-5 decade ladder and keep the largest step that still fits.
    static const float kSteps[] = {1.0f,   2.0f,   5.0f,    10.0f,   20.0f,
                                   50.0f,  100.0f, 200.0f,  500.0f,  1000.0f,
                                   2000.0f, 5000.0f, 10000.0f};
    float chosen = kSteps[0];
    for (float step : kSteps) {
        if (step <= maxMetres) {
            chosen = step;
        } else {
            break;
        }
    }

    outMetres = chosen;
    outPixels = static_cast<int16_t>(math::clamp(std::lround(chosen * scale_),
                                                 0L, static_cast<long>(maxPixels)));
}

}  // namespace nav
}  // namespace ts
