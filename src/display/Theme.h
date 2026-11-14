/**
 * @file Theme.h
 * @brief Colour palette and layout metrics for an 80x160 pixel display.
 *
 * Everything is designed for this panel specifically, not scaled down from a
 * larger layout. At 80 pixels wide there is room for roughly 13 characters of
 * the 6x8 font or 6 characters of the large font, and that constraint drives
 * every decision below.
 *
 * The palette is dark-first: an outdoor instrument is read in daylight where a
 * bright background washes out, and at night where it destroys night vision.
 * Accent colours carry meaning consistently across every screen - green means
 * good, amber means degraded, red means unusable - so the user learns one code.
 */

#pragma once

#include <cstdint>

namespace ts {
namespace display {

/// RGB565 helper. Constexpr so the palette costs no run-time work.
constexpr uint16_t rgb565(uint8_t r, uint8_t g, uint8_t b) {
    return static_cast<uint16_t>(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}

/// Selectable visual themes.
enum class ThemeMode : uint8_t {
    Dark = 0,   ///< Default: near-black background, saturated accents.
    Night,      ///< Red-dominant, minimum blue: preserves dark adaptation.
    HighContrast,
};

/// One complete colour set.
struct Palette {
    uint16_t background;
    uint16_t surface;        ///< Card and panel fill.
    uint16_t surfaceAlt;     ///< Alternating list rows.
    uint16_t border;
    uint16_t textPrimary;
    uint16_t textSecondary;
    uint16_t textDisabled;
    uint16_t accent;         ///< Selection, focus, primary action.
    uint16_t accentDim;
    uint16_t success;
    uint16_t warning;
    uint16_t danger;
    uint16_t info;
    uint16_t track;          ///< Recorded track polyline.
    uint16_t trackFuture;    ///< Part of the track still to walk.
    uint16_t marker;         ///< Start point, waypoints.
    uint16_t cursor;         ///< Current position dot.
    uint16_t graphLine;
    uint16_t graphGrid;
    uint16_t statusBarBg;
};

/// Active palette for @p mode. Never returns null.
const Palette& palette(ThemeMode mode);

/// Palette currently selected by the user.
const Palette& theme();
void           setThemeMode(ThemeMode mode);
ThemeMode      themeMode();

const char* themeModeName(ThemeMode mode);

// -----------------------------------------------------------------------------
// Layout metrics, in pixels, for the 80x160 portrait panel
// -----------------------------------------------------------------------------
namespace layout {

constexpr int16_t SCREEN_W = 80;
constexpr int16_t SCREEN_H = 160;

constexpr int16_t STATUS_H = 13;    ///< Height of the persistent top bar.
constexpr int16_t TITLE_H  = 14;    ///< Screen title strip below the status bar.

/// Y coordinate where a screen's own content may start.
constexpr int16_t CONTENT_Y = STATUS_H;
constexpr int16_t CONTENT_H = SCREEN_H - STATUS_H;

/// Content area below a title strip.
constexpr int16_t BODY_Y = STATUS_H + TITLE_H;
constexpr int16_t BODY_H = SCREEN_H - BODY_Y;

constexpr int16_t MARGIN      = 3;
constexpr int16_t PADDING     = 2;
constexpr int16_t CORNER      = 3;   ///< Rounded-rectangle radius.
constexpr int16_t ROW_H       = 15;  ///< One list row.
constexpr int16_t CARD_H      = 34;  ///< One home-screen card.
constexpr int16_t SCROLLBAR_W = 2;

}  // namespace layout

}  // namespace display
}  // namespace ts
