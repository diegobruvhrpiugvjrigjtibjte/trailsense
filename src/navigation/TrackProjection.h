/**
 * @file TrackProjection.h
 * @brief Maps local-plane metres onto the 80x160 display, with auto-fit,
 *        aspect preservation, optional map rotation and line clipping.
 *
 * Pure C++: covered by test/test_navigation_math.
 *
 * The transform is deliberately split from LocalProjection: that one turns
 * degrees into metres, this one turns metres into pixels. Keeping them apart
 * means the map can be panned, zoomed and rotated without ever touching the
 * geodesy, and the on-screen result can be unit tested with plain numbers.
 *
 * Screen convention: x grows right, y grows DOWN (as in every framebuffer),
 * while the world plane has y growing north. The sign flip lives in exactly
 * one place, toScreen().
 */

#pragma once

#include <cstddef>
#include <cstdint>

#include "navigation/NavigationMath.h"

namespace ts {
namespace nav {

/// Integer pixel position.
struct ScreenPoint {
    int16_t x = 0;
    int16_t y = 0;
};

/// Rectangular drawing area inside the framebuffer.
struct Viewport {
    int16_t x       = 0;
    int16_t y       = 0;
    int16_t w       = 80;
    int16_t h       = 160;
    int16_t padding = 4;  ///< Inset kept free so the track never touches the edge.
};

/// Running axis-aligned bounding box of a set of world points.
struct BoundingBox {
    Vec2 min{0.0f, 0.0f};
    Vec2 max{0.0f, 0.0f};
    bool valid = false;

    void reset() { valid = false; }
    void add(Vec2 p);
    Vec2  center() const;
    float spanX() const;
    float spanY() const;
};

/**
 * @brief World metres -> screen pixels.
 *
 * Scale is isotropic (one number for both axes), which is what keeps a square
 * loop square instead of stretching it to fill the tall 80x160 panel.
 */
class TrackProjection {
public:
    /// Lower bound on the scale, i.e. the most zoomed-out view: 1 px = 200 m.
    static constexpr float MIN_SCALE_PX_PER_M = 0.005f;
    /// Upper bound, i.e. the most zoomed-in view: 1 px = 5 cm.
    static constexpr float MAX_SCALE_PX_PER_M = 20.0f;
    /// Scale used when the data has no extent at all (a single point).
    static constexpr float DEFAULT_SCALE_PX_PER_M = 0.5f;

    TrackProjection() = default;

    void setViewport(const Viewport& vp) { viewport_ = vp; }
    const Viewport& viewport() const { return viewport_; }

    /// Map rotation in degrees. 0 = north up. In course-up mode this is the
    /// current heading, so the direction of travel points up the screen.
    void  setRotation(float deg);
    float rotation() const { return rotationDeg_; }

    void setCenter(Vec2 worldCenter) { center_ = worldCenter; }
    Vec2 center() const { return center_; }

    /// Set the zoom directly; clamped to [MIN_SCALE_PX_PER_M, MAX_SCALE_PX_PER_M].
    void  setScale(float pixelsPerMetre);
    float scale() const { return scale_; }
    float metresPerPixel() const { return 1.0f / scale_; }

    /**
     * @brief Choose centre and scale so that every point fits in the viewport.
     *
     * Honours the current rotation: the bounding box is measured in the
     * rotated frame, so a diagonal track uses the whole screen instead of
     * being fitted to its unrotated extent.
     *
     * A null or empty array leaves the projection untouched. A degenerate
     * extent (all points identical) falls back to DEFAULT_SCALE_PX_PER_M
     * centred on that point, rather than dividing by zero.
     */
    void fitPoints(const Vec2* points, size_t count);

    /// Same, from a precomputed bounding box (rotation still honoured).
    void fitBounds(const BoundingBox& box);

    /// World metres -> pixels. Values outside the viewport are returned as-is;
    /// use isVisible() or clipLine() before drawing.
    ScreenPoint toScreen(Vec2 world) const;

    /// Pixels -> world metres. Exact inverse of toScreen() up to rounding.
    Vec2 toWorld(ScreenPoint screen) const;

    /// True if @p p lies inside the viewport expanded by @p margin pixels.
    bool isVisible(ScreenPoint p, int16_t margin = 0) const;

    /**
     * @brief Clip a line segment to the viewport (Cohen-Sutherland).
     *
     * @return false if the segment is entirely outside, in which case the
     *         endpoints are left unmodified and nothing should be drawn.
     *         Otherwise the endpoints are moved onto the viewport border.
     */
    bool clipLine(ScreenPoint& a, ScreenPoint& b) const;

    /**
     * @brief Pick a round number of metres for the scale bar, and the pixel
     *        length that represents it.
     *
     * @param maxPixels Longest bar the layout can afford.
     * @param outMetres Receives the chosen distance (1, 2, 5, 10, 20, ... m).
     * @param outPixels Receives its length in pixels.
     */
    void scaleBar(int16_t maxPixels, float& outMetres, int16_t& outPixels) const;

private:
    /// Rotate a world-relative offset into the screen-aligned frame.
    void rotate(float dx, float dy, float& outX, float& outY) const;
    /// Inverse of rotate().
    void unrotate(float sx, float sy, float& outX, float& outY) const;

    Viewport viewport_{};
    Vec2     center_{0.0f, 0.0f};
    float    scale_       = DEFAULT_SCALE_PX_PER_M;
    float    rotationDeg_ = 0.0f;
    float    cosRot_      = 1.0f;
    float    sinRot_      = 0.0f;
};

}  // namespace nav
}  // namespace ts
