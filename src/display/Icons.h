/**
 * @file Icons.h
 * @brief Vector-drawn icons sized for an 80 pixel wide panel.
 *
 * Drawn with primitives rather than stored as bitmaps: at these sizes the
 * drawing code is smaller than the pixel data would be, the icons stay crisp
 * if the layout changes, and they can be recoloured per theme without a second
 * copy of every asset.
 *
 * Every function draws inside a box of the stated size with its top-left at
 * (x, y), and clips nothing - callers must keep them on screen.
 */

#pragma once

#include <cstdint>

#include "display/LGFX_Config.h"

namespace ts {
namespace display {
namespace icons {

/// Side of the square all the status-bar icons are drawn in.
constexpr int16_t STATUS_SIZE = 9;
/// Side of the square the home-screen card icons are drawn in.
constexpr int16_t CARD_SIZE = 16;

// --- Status bar icons (9x9) --------------------------------------------------

/// Satellite dish. @p bars 0..4 indicates fix quality; 0 draws it hollow.
void gps(LGFX_Sprite& g, int16_t x, int16_t y, uint16_t color, uint8_t bars);

/// Three-arc WiFi symbol. @p bars 0..3; 0 draws only the base dot.
void wifi(LGFX_Sprite& g, int16_t x, int16_t y, uint16_t color, uint8_t bars);

/// WiFi with a slash through it.
void wifiOff(LGFX_Sprite& g, int16_t x, int16_t y, uint16_t color);

/// Battery outline. @p percent < 0 draws an empty body with no fill, which is
/// what the firmware uses when no measuring circuit exists.
void battery(LGFX_Sprite& g, int16_t x, int16_t y, uint16_t color, int8_t percent);

/// Filled circle: recording in progress.
void recordDot(LGFX_Sprite& g, int16_t x, int16_t y, uint16_t color);

/// Two vertical bars: recording paused.
void pause(LGFX_Sprite& g, int16_t x, int16_t y, uint16_t color);

/// Exclamation mark in a triangle.
void warning(LGFX_Sprite& g, int16_t x, int16_t y, uint16_t color);

/// Padlock, used on secured WiFi networks.
void lock(LGFX_Sprite& g, int16_t x, int16_t y, uint16_t color);

// --- Card icons (16x16) ------------------------------------------------------

void thermometer(LGFX_Sprite& g, int16_t x, int16_t y, uint16_t color);
void barometer(LGFX_Sprite& g, int16_t x, int16_t y, uint16_t color);
void mountain(LGFX_Sprite& g, int16_t x, int16_t y, uint16_t color);
void pin(LGFX_Sprite& g, int16_t x, int16_t y, uint16_t color);
void route(LGFX_Sprite& g, int16_t x, int16_t y, uint16_t color);
void listIcon(LGFX_Sprite& g, int16_t x, int16_t y, uint16_t color);
void speedometer(LGFX_Sprite& g, int16_t x, int16_t y, uint16_t color);
void gear(LGFX_Sprite& g, int16_t x, int16_t y, uint16_t color);
void wrench(LGFX_Sprite& g, int16_t x, int16_t y, uint16_t color);
void chart(LGFX_Sprite& g, int16_t x, int16_t y, uint16_t color);
/// "</>" - two angle brackets around a short slash: code/script.
void script(LGFX_Sprite& g, int16_t x, int16_t y, uint16_t color);
void sensors(LGFX_Sprite& g, int16_t x, int16_t y, uint16_t color);
void compassRose(LGFX_Sprite& g, int16_t x, int16_t y, uint16_t color);

/// Draw the card icon identified by @p index (0..11), matching the home menu.
void cardIcon(LGFX_Sprite& g, uint8_t index, int16_t x, int16_t y, uint16_t color);

// --- Composite indicators ----------------------------------------------------

/**
 * @brief A north-pointing needle rotated to @p headingDeg.
 *
 * @param dimmed When true the needle is drawn hollow, which is how the UI shows
 *        that the heading is not currently trustworthy.
 */
void compassNeedle(LGFX_Sprite& g, int16_t cx, int16_t cy, int16_t radius,
                   float headingDeg, uint16_t color, bool dimmed);

/**
 * @brief A solid navigation arrow pointing at @p bearingDeg.
 * @param bearingDeg 0 points up the screen.
 */
void navArrow(LGFX_Sprite& g, int16_t cx, int16_t cy, int16_t radius,
              float bearingDeg, uint16_t fill, uint16_t outline);

}  // namespace icons
}  // namespace display
}  // namespace ts
