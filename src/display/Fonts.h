/**
 * @file Fonts.h
 * @brief The five type sizes this UI uses, and their real capacity in
 *        characters at 80 pixels wide.
 *
 * Only LovyanGFX built-in fonts are used. They live in flash, need no
 * filesystem asset, and are always available even if LittleFS fails to mount -
 * which matters, because the error message about LittleFS failing has to be
 * legible.
 *
 * Capacity at 80 px wide, minus a 3 px margin each side (74 usable px):
 *
 *   Micro   3x5  + 1 px gap  ->  ~18 characters   dense diagnostics only
 *   Tiny    6x8  fixed       ->   12 characters   labels, status bar, lists
 *   Body    ~8x16 proportional -> ~9 characters   values
 *   Big     ~14x26 proportional-> ~5 characters   the one number that matters
 *   Huge    ~24x48 digits only ->  3 characters   speedometer
 *
 * Anything longer than the capacity must be truncated with widgets::fitText(),
 * never left to run off the edge of the panel.
 */

#pragma once

#include "display/LGFX_Config.h"

namespace ts {
namespace display {
namespace fonts {

/// 3x5 pixels. Legible only at arm's length; reserved for the diagnostics dump.
inline const lgfx::IFont* micro() { return &lgfx::fonts::TomThumb; }

/// 6x8 fixed. The workhorse: status bar, list rows, labels, units.
inline const lgfx::IFont* tiny() { return &lgfx::fonts::Font0; }

/// ~16 px tall proportional. Measured values.
inline const lgfx::IFont* body() { return &lgfx::fonts::Font2; }

/// ~26 px tall proportional. The headline figure of a screen.
inline const lgfx::IFont* big() { return &lgfx::fonts::Font4; }

/// ~48 px tall, digits and a few symbols only. Speedometer readout.
inline const lgfx::IFont* huge() { return &lgfx::fonts::Font6; }

/// Nominal line heights, for laying out rows without measuring every string.
constexpr int16_t MICRO_H = 6;
constexpr int16_t TINY_H  = 8;
constexpr int16_t BODY_H  = 16;
constexpr int16_t BIG_H   = 26;
constexpr int16_t HUGE_H  = 48;

/// Fixed advance width of the two monospaced faces.
constexpr int16_t MICRO_W = 4;
constexpr int16_t TINY_W  = 6;

}  // namespace fonts
}  // namespace display
}  // namespace ts
