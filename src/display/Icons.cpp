#include "display/Icons.h"

#include <cmath>

#include "navigation/NavigationMath.h"
#include "utils/MathUtils.h"

namespace ts {
namespace display {
namespace icons {
namespace {

/// Rotate (dx, dy) by a compass bearing and offset from a centre.
/// Screen y grows downward, so the north component is subtracted.
void rotatedPoint(int16_t cx, int16_t cy, float bearingDeg, float forward,
                  float right, int16_t& outX, int16_t& outY) {
    const float rad = static_cast<float>(nav::degToRad(bearingDeg));
    const float s = std::sin(rad);
    const float c = std::cos(rad);
    outX = static_cast<int16_t>(std::lround(cx + forward * s + right * c));
    outY = static_cast<int16_t>(std::lround(cy - forward * c + right * s));
}

}  // namespace

// -----------------------------------------------------------------------------
// Status bar icons, 9x9
// -----------------------------------------------------------------------------

void gps(LGFX_Sprite& g, int16_t x, int16_t y, uint16_t color, uint8_t bars) {
    // Dish: a small parabola made of two lines plus a stem.
    g.drawLine(x, y + 5, x + 4, y + 1, color);
    g.drawLine(x + 4, y + 1, x + 6, y + 3, color);
    g.drawLine(x, y + 5, x + 2, y + 7, color);
    g.drawLine(x + 2, y + 7, x + 6, y + 3, color);

    if (bars == 0) {
        return;
    }
    // Signal arcs to the upper right, one per quality step.
    const uint8_t n = math::minOf<uint8_t>(bars, 4);
    for (uint8_t i = 0; i < n; ++i) {
        const int16_t r = static_cast<int16_t>(2 + i * 2);
        g.drawCircle(x + 7, y + 7, r, color);
    }
}

void wifi(LGFX_Sprite& g, int16_t x, int16_t y, uint16_t color, uint8_t bars) {
    const int16_t cx = x + 4;
    const int16_t cy = y + 8;

    g.fillRect(cx - 1, cy - 1, 2, 2, color);   // base dot, always drawn
    const uint8_t n = math::minOf<uint8_t>(bars, 3);
    for (uint8_t i = 0; i < n; ++i) {
        const int16_t r = static_cast<int16_t>(2 + i * 2);
        // Upper half arc only.
        for (int16_t dx = -r; dx <= r; ++dx) {
            const int16_t dy = static_cast<int16_t>(
                std::lround(std::sqrt(static_cast<float>(r * r - dx * dx))));
            g.drawPixel(cx + dx, cy - dy, color);
        }
    }
}

void wifiOff(LGFX_Sprite& g, int16_t x, int16_t y, uint16_t color) {
    wifi(g, x, y, color, 1);
    g.drawLine(x, y, x + 8, y + 8, color);
}

void battery(LGFX_Sprite& g, int16_t x, int16_t y, uint16_t color, int8_t percent) {
    // Body 11x7 plus a 1x3 terminal nub. Wider than the other icons because a
    // battery that reads as a battery needs the aspect ratio.
    g.drawRect(x, y + 1, 11, 7, color);
    g.fillRect(x + 11, y + 3, 1, 3, color);

    if (percent < 0) {
        return;   // no measuring circuit: outline only, never a fake level
    }
    const int16_t fill = static_cast<int16_t>(
        (static_cast<int32_t>(math::clamp<int8_t>(percent, 0, 100)) * 9) / 100);
    if (fill > 0) {
        g.fillRect(x + 1, y + 2, fill, 5, color);
    }
}

void recordDot(LGFX_Sprite& g, int16_t x, int16_t y, uint16_t color) {
    g.fillCircle(x + 4, y + 4, 3, color);
}

void pause(LGFX_Sprite& g, int16_t x, int16_t y, uint16_t color) {
    g.fillRect(x + 1, y + 1, 2, 7, color);
    g.fillRect(x + 5, y + 1, 2, 7, color);
}

void warning(LGFX_Sprite& g, int16_t x, int16_t y, uint16_t color) {
    g.drawTriangle(x + 4, y, x, y + 8, x + 8, y + 8, color);
    g.drawFastVLine(x + 4, y + 3, 3, color);
    g.drawPixel(x + 4, y + 7, color);
}

void lock(LGFX_Sprite& g, int16_t x, int16_t y, uint16_t color) {
    g.drawRect(x + 1, y + 4, 7, 5, color);
    // Shackle.
    g.drawLine(x + 2, y + 4, x + 2, y + 2, color);
    g.drawLine(x + 2, y + 2, x + 6, y + 2, color);
    g.drawLine(x + 6, y + 2, x + 6, y + 4, color);
}

// -----------------------------------------------------------------------------
// Card icons, 16x16
// -----------------------------------------------------------------------------

void thermometer(LGFX_Sprite& g, int16_t x, int16_t y, uint16_t color) {
    g.drawRoundRect(x + 6, y + 1, 4, 10, 2, color);
    g.fillCircle(x + 8, y + 12, 3, color);
    g.fillRect(x + 7, y + 6, 2, 6, color);
    g.drawFastHLine(x + 11, y + 3, 3, color);
    g.drawFastHLine(x + 11, y + 6, 2, color);
    g.drawFastHLine(x + 11, y + 9, 3, color);
}

void barometer(LGFX_Sprite& g, int16_t x, int16_t y, uint16_t color) {
    g.drawCircle(x + 8, y + 8, 7, color);
    g.drawCircle(x + 8, y + 8, 1, color);
    // Needle pointing to roughly two o'clock.
    g.drawLine(x + 8, y + 8, x + 12, y + 4, color);
    g.drawPixel(x + 8, y + 2, color);
    g.drawPixel(x + 14, y + 8, color);
    g.drawPixel(x + 8, y + 14, color);
    g.drawPixel(x + 2, y + 8, color);
}

void mountain(LGFX_Sprite& g, int16_t x, int16_t y, uint16_t color) {
    g.fillTriangle(x + 5, y + 3, x, y + 13, x + 10, y + 13, color);
    g.drawTriangle(x + 11, y + 6, x + 6, y + 13, x + 15, y + 13, color);
    g.drawFastHLine(x, y + 14, 16, color);
}

void pin(LGFX_Sprite& g, int16_t x, int16_t y, uint16_t color) {
    g.drawCircle(x + 8, y + 6, 5, color);
    g.drawCircle(x + 8, y + 6, 2, color);
    g.drawLine(x + 4, y + 9, x + 8, y + 15, color);
    g.drawLine(x + 12, y + 9, x + 8, y + 15, color);
}

void route(LGFX_Sprite& g, int16_t x, int16_t y, uint16_t color) {
    // A meandering path with a marker at each end.
    g.drawLine(x + 2, y + 13, x + 5, y + 9, color);
    g.drawLine(x + 5, y + 9, x + 3, y + 6, color);
    g.drawLine(x + 3, y + 6, x + 8, y + 4, color);
    g.drawLine(x + 8, y + 4, x + 13, y + 3, color);
    g.fillCircle(x + 2, y + 13, 2, color);
    g.drawCircle(x + 13, y + 3, 2, color);
}

void listIcon(LGFX_Sprite& g, int16_t x, int16_t y, uint16_t color) {
    for (int16_t i = 0; i < 4; ++i) {
        const int16_t row = static_cast<int16_t>(y + 2 + i * 4);
        g.fillRect(x + 1, row, 2, 2, color);
        g.drawFastHLine(x + 5, row + 1, 10, color);
    }
}

void speedometer(LGFX_Sprite& g, int16_t x, int16_t y, uint16_t color) {
    // Half-circle dial with a needle.
    for (int16_t a = 180; a <= 360; a += 10) {
        const float rad = static_cast<float>(nav::degToRad(a));
        g.drawPixel(static_cast<int16_t>(x + 8 + 7 * std::cos(rad)),
                    static_cast<int16_t>(y + 11 + 7 * std::sin(rad)), color);
    }
    g.drawLine(x + 8, y + 11, x + 12, y + 6, color);
    g.fillCircle(x + 8, y + 11, 1, color);
}

void gear(LGFX_Sprite& g, int16_t x, int16_t y, uint16_t color) {
    g.drawCircle(x + 8, y + 8, 5, color);
    g.drawCircle(x + 8, y + 8, 2, color);
    for (int16_t a = 0; a < 360; a += 45) {
        const float rad = static_cast<float>(nav::degToRad(a));
        const int16_t x0 = static_cast<int16_t>(x + 8 + 5 * std::cos(rad));
        const int16_t y0 = static_cast<int16_t>(y + 8 + 5 * std::sin(rad));
        const int16_t x1 = static_cast<int16_t>(x + 8 + 7 * std::cos(rad));
        const int16_t y1 = static_cast<int16_t>(y + 8 + 7 * std::sin(rad));
        g.drawLine(x0, y0, x1, y1, color);
    }
}

void wrench(LGFX_Sprite& g, int16_t x, int16_t y, uint16_t color) {
    // Open-ended head: three quarters of a ring, leaving a gap at the top left
    // so it reads as a spanner rather than a lollipop.
    for (int16_t a = 300; a <= 570; a += 15) {
        const float rad = static_cast<float>(nav::degToRad(a));
        g.drawPixel(static_cast<int16_t>(x + 4 + 3 * std::cos(rad)),
                    static_cast<int16_t>(y + 4 + 3 * std::sin(rad)), color);
    }
    g.drawLine(x + 6, y + 6, x + 13, y + 13, color);
    g.drawLine(x + 7, y + 5, x + 14, y + 12, color);
}

void chart(LGFX_Sprite& g, int16_t x, int16_t y, uint16_t color) {
    g.drawFastVLine(x + 2, y + 2, 12, color);
    g.drawFastHLine(x + 2, y + 13, 12, color);
    g.drawLine(x + 4, y + 11, x + 7, y + 7, color);
    g.drawLine(x + 7, y + 7, x + 10, y + 9, color);
    g.drawLine(x + 10, y + 9, x + 13, y + 3, color);
}

void script(LGFX_Sprite& g, int16_t x, int16_t y, uint16_t color) {
    g.drawLine(x + 4, y + 4, x + 1, y + 8, color);
    g.drawLine(x + 1, y + 8, x + 4, y + 12, color);
    g.drawLine(x + 12, y + 4, x + 15, y + 8, color);
    g.drawLine(x + 15, y + 8, x + 12, y + 12, color);
    g.drawLine(x + 9, y + 3, x + 7, y + 13, color);
}

void sensors(LGFX_Sprite& g, int16_t x, int16_t y, uint16_t color) {
    // A chip with legs.
    g.drawRect(x + 4, y + 4, 8, 8, color);
    g.fillRect(x + 6, y + 6, 4, 4, color);
    for (int16_t i = 0; i < 3; ++i) {
        const int16_t o = static_cast<int16_t>(5 + i * 3);
        g.drawFastHLine(x + 1, y + o, 3, color);
        g.drawFastHLine(x + 12, y + o, 3, color);
        g.drawFastVLine(x + o, y + 1, 3, color);
        g.drawFastVLine(x + o, y + 12, 3, color);
    }
}

void compassRose(LGFX_Sprite& g, int16_t x, int16_t y, uint16_t color) {
    g.drawCircle(x + 8, y + 8, 7, color);
    g.fillTriangle(x + 8, y + 2, x + 6, y + 9, x + 10, y + 9, color);
    g.drawTriangle(x + 8, y + 14, x + 6, y + 7, x + 10, y + 7, color);
}

void cardIcon(LGFX_Sprite& g, uint8_t index, int16_t x, int16_t y, uint16_t color) {
    switch (index) {
        case 0:  barometer(g, x, y, color);   break;
        case 1:  thermometer(g, x, y, color); break;
        case 2:  pin(g, x, y, color);         break;
        case 3:  sensors(g, x, y, color);     break;
        case 4:  route(g, x, y, color);       break;
        case 5:  listIcon(g, x, y, color);    break;
        case 6:  compassRose(g, x, y, color); break;
        case 7:  speedometer(g, x, y, color); break;
        case 8:  wifi(g, x + 3, y + 3, color, 3); break;
        case 9:  gear(g, x, y, color);        break;
        case 10: mountain(g, x, y, color);    break;
        case 11: wrench(g, x, y, color);      break;
        case 12: script(g, x, y, color);      break;
        default: chart(g, x, y, color);       break;
    }
}

// -----------------------------------------------------------------------------
// Composite indicators
// -----------------------------------------------------------------------------

void compassNeedle(LGFX_Sprite& g, int16_t cx, int16_t cy, int16_t radius,
                   float headingDeg, uint16_t color, bool dimmed) {
    // The rose rotates opposite to the heading so that north stays north.
    const float rose = -headingDeg;

    int16_t nx = 0, ny = 0, lx = 0, ly = 0, rx = 0, ry = 0, tx = 0, ty = 0;
    rotatedPoint(cx, cy, rose, static_cast<float>(radius), 0.0f, nx, ny);
    rotatedPoint(cx, cy, rose, -static_cast<float>(radius), 0.0f, tx, ty);
    rotatedPoint(cx, cy, rose, 0.0f, -static_cast<float>(radius) * 0.35f, lx, ly);
    rotatedPoint(cx, cy, rose, 0.0f, static_cast<float>(radius) * 0.35f, rx, ry);

    g.drawCircle(cx, cy, radius, color);
    if (dimmed) {
        g.drawTriangle(nx, ny, lx, ly, rx, ry, color);
    } else {
        g.fillTriangle(nx, ny, lx, ly, rx, ry, color);
    }
    g.drawTriangle(tx, ty, lx, ly, rx, ry, color);
}

void navArrow(LGFX_Sprite& g, int16_t cx, int16_t cy, int16_t radius,
              float bearingDeg, uint16_t fill, uint16_t outline) {
    const float r = static_cast<float>(radius);

    int16_t tipX = 0, tipY = 0;
    int16_t leftX = 0, leftY = 0;
    int16_t rightX = 0, rightY = 0;
    int16_t tailX = 0, tailY = 0;

    rotatedPoint(cx, cy, bearingDeg, r, 0.0f, tipX, tipY);
    rotatedPoint(cx, cy, bearingDeg, -r * 0.7f, -r * 0.65f, leftX, leftY);
    rotatedPoint(cx, cy, bearingDeg, -r * 0.7f, r * 0.65f, rightX, rightY);
    rotatedPoint(cx, cy, bearingDeg, -r * 0.25f, 0.0f, tailX, tailY);

    // Drawn as two triangles so the arrow has a concave tail rather than
    // looking like a plain wedge.
    g.fillTriangle(tipX, tipY, leftX, leftY, tailX, tailY, fill);
    g.fillTriangle(tipX, tipY, rightX, rightY, tailX, tailY, fill);
    g.drawLine(tipX, tipY, leftX, leftY, outline);
    g.drawLine(tipX, tipY, rightX, rightY, outline);
    g.drawLine(leftX, leftY, tailX, tailY, outline);
    g.drawLine(rightX, rightY, tailX, tailY, outline);
}

}  // namespace icons
}  // namespace display
}  // namespace ts
