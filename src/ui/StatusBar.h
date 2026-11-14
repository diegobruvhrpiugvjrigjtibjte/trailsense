/**
 * @file StatusBar.h
 * @brief The persistent 80x13 pixel bar at the top of almost every screen.
 *
 * ---------------------------------------------------------------------------
 *  EIGHTY PIXELS
 * ---------------------------------------------------------------------------
 *  The layout below is what actually fits, measured rather than hoped for:
 *
 *      x 1..21   GPS icon + satellite count
 *      x 23..30  recording indicator (only while recording or paused)
 *      x 32..61  clock, HH:MM in the 6x8 font
 *      x 63..71  WiFi, or a warning triangle when an alert is latched
 *      x 73..79  battery
 *
 *  Everything is drawn or omitted; nothing is ever truncated mid-glyph.
 *
 * ---------------------------------------------------------------------------
 *  BATTERY
 * ---------------------------------------------------------------------------
 *  With TS_ENABLE_BATTERY_MONITOR == 0 there is no measuring circuit, so the
 *  icon is drawn as an empty outline: visibly "unknown", never a plausible
 *  looking level. The Diagnostics screen spells it out as "BAT --" in words,
 *  which is where there is room for words.
 *
 * ---------------------------------------------------------------------------
 *  DIRTY TRACKING
 * ---------------------------------------------------------------------------
 *  isDirty() compares the values it would draw against those it drew last, so
 *  a screen sitting idle for a minute repaints only when the clock ticks over
 *  or a satellite is gained.
 */

#pragma once

#include <cstdint>

#include "display/LGFX_Config.h"

namespace ts {
namespace ui {

class StatusBar {
public:
    /// Render into the top STATUS_H rows of @p g.
    static void draw(LGFX_Sprite& g);

    /// True if anything the bar shows has changed since the last draw.
    static bool isDirty();

    static void clearDirty();

    /// Force a repaint, e.g. after a theme change.
    static void invalidate();

private:
    /// Everything the bar renders, captured for change detection.
    struct Snapshot {
        uint8_t  satellites   = 0;
        uint8_t  gpsStatus    = 0;
        uint8_t  wifiBars     = 0;
        uint8_t  wifiState    = 0;
        uint8_t  recordState  = 0;
        /// Advances only while something on the bar is animating (the
        /// recording dot, the scanning WiFi arcs). Frozen otherwise, so an
        /// idle screen is not repainted twice a second for nothing.
        uint8_t  blinkPhase   = 0;
        uint16_t alerts       = 0;
        uint16_t clockMinutes = 0xFFFF;   ///< hour*60+minute, or 0xFFFF if unset
        bool     timeValid    = false;

        bool equals(const Snapshot& other) const;
    };

    static Snapshot capture();

    static Snapshot lastDrawn_;
    static bool     forceRedraw_;
};

}  // namespace ui
}  // namespace ts
