/**
 * @file Widgets.h
 * @brief Reusable drawing primitives shared by every screen.
 *
 * These exist so that a list row, a value line or a warning banner looks
 * identical wherever it appears, and so that the 80 pixel width constraint is
 * enforced in one place rather than rediscovered on every screen.
 *
 * All of them draw into a sprite (the DisplayManager canvas) and clip
 * themselves to the given rectangle.
 */

#pragma once

#include <cstddef>
#include <cstdint>

#include "display/LGFX_Config.h"

namespace ts {
namespace display {
namespace widgets {

/**
 * @brief Copy @p in into @p out, truncating with a trailing ellipsis if it is
 *        longer than @p maxChars.
 *
 * Used everywhere a user-supplied name is displayed. Truncating here rather
 * than letting the renderer clip means the user can see that a name continues.
 */
void fitText(char* out, size_t outSize, const char* in, size_t maxChars);

/// Width in characters that fits in @p pixels using the fixed 6x8 font.
constexpr size_t tinyCharsFor(int16_t pixels) {
    return (pixels > 0) ? static_cast<size_t>(pixels / 6) : 0;
}

// --- Structure ---------------------------------------------------------------

/// Fill the whole canvas with the theme background.
void clearBackground(LGFX_Sprite& g);

/**
 * @brief The title strip drawn immediately below the status bar.
 * @param accent Colour of the underline; usually the screen's identity colour.
 */
void drawTitle(LGFX_Sprite& g, const char* title, uint16_t accent);

/// A subdued section heading inside a scrolling body.
void drawSectionHeader(LGFX_Sprite& g, int16_t y, const char* text);

/// Rounded panel used as the background of a group of values.
void drawPanel(LGFX_Sprite& g, int16_t x, int16_t y, int16_t w, int16_t h,
               bool outlined = true);

// --- Rows and values ---------------------------------------------------------

/**
 * @brief A selectable list row.
 * @param secondary Optional right-aligned text, e.g. a value or a count.
 *        Pass nullptr for none.
 */
void drawListRow(LGFX_Sprite& g, int16_t y, int16_t h, const char* text,
                 const char* secondary, bool selected, uint16_t accent);

/// Left-aligned label with a right-aligned value on one 6x8 line.
void drawKeyValue(LGFX_Sprite& g, int16_t y, const char* label, const char* value);

/// Same, but the value is drawn in @p valueColor to carry status.
void drawKeyValueColored(LGFX_Sprite& g, int16_t y, const char* label,
                         const char* value, uint16_t valueColor);

/**
 * @brief The headline figure of a screen: big number plus a small unit.
 * @param y Top of the block.
 */
void drawBigValue(LGFX_Sprite& g, int16_t y, const char* value, const char* unit,
                  uint16_t color);

/// Centered single line of tiny text.
void drawCenteredTiny(LGFX_Sprite& g, int16_t y, const char* text, uint16_t color);

// --- Home cards --------------------------------------------------------------

/**
 * @brief One home-menu card.
 * @param iconIndex Index passed through to icons::cardIcon().
 * @param quickValue Optional live value shown under the name; may be nullptr.
 * @param selected Draws the accent border and lifts the background.
 */
void drawCard(LGFX_Sprite& g, int16_t x, int16_t y, int16_t w, int16_t h,
              uint8_t iconIndex, const char* name, const char* quickValue,
              uint16_t accent, bool selected);

// --- Indicators --------------------------------------------------------------

void drawProgressBar(LGFX_Sprite& g, int16_t x, int16_t y, int16_t w, int16_t h,
                     uint8_t percent, uint16_t color);

/// Small coloured pill with a short label, e.g. "REC" or "GPS".
void drawBadge(LGFX_Sprite& g, int16_t x, int16_t y, const char* text,
               uint16_t background, uint16_t foreground);

/// Vertical scrollbar down the right edge of a list.
void drawScrollbar(LGFX_Sprite& g, int16_t x, int16_t y, int16_t h,
                   size_t totalItems, size_t visibleItems, size_t firstVisible);

/// Rotating arc used while something is in progress. @p phase advances freely.
void drawSpinner(LGFX_Sprite& g, int16_t cx, int16_t cy, int16_t radius,
                 uint32_t phase, uint16_t color);

/// Full-width warning banner. Returns the height it occupied.
int16_t drawWarningBanner(LGFX_Sprite& g, int16_t y, const char* text,
                          uint16_t color);

/// Centered "no data" placeholder for an empty list or an empty graph.
void drawEmptyState(LGFX_Sprite& g, int16_t y, int16_t h, const char* line1,
                    const char* line2);

// --- Graphs ------------------------------------------------------------------

/**
 * @brief Line graph of a value series against its own index.
 *
 * Auto-scales to the data range. Draws a flat line through the middle when
 * every sample is identical, instead of dividing by a zero range.
 *
 * @param count Samples in @p values. 0 or 1 draws the empty state.
 */
void drawLineGraph(LGFX_Sprite& g, int16_t x, int16_t y, int16_t w, int16_t h,
                   const float* values, size_t count, uint16_t lineColor,
                   bool drawAxes);

/**
 * @brief Scatter/XY graph, used for the pressure-versus-altitude experiment.
 *
 * @param connect Also draw a line through the points in order.
 * @param fit     Optionally overlay a regression line; pass slope/intercept
 *                from math::linearRegression, or valid=false to skip it.
 */
struct GraphFit {
    bool  valid     = false;
    float slope     = 0.0f;
    float intercept = 0.0f;
};

void drawScatterGraph(LGFX_Sprite& g, int16_t x, int16_t y, int16_t w, int16_t h,
                      const float* xs, const float* ys, size_t count,
                      uint16_t pointColor, bool connect, const GraphFit& fit);

// --- Dialogs -----------------------------------------------------------------

/**
 * @brief Modal confirmation box drawn over the current screen.
 * @param destructive Colours the confirm button red; used for deletions.
 * @param confirmSelected Which of the two buttons currently has focus.
 */
void drawConfirmDialog(LGFX_Sprite& g, const char* title, const char* line1,
                       const char* line2, const char* confirmLabel,
                       const char* cancelLabel, bool confirmSelected,
                       bool destructive);

/// Non-interactive message box, e.g. "Saving...".
void drawMessageBox(LGFX_Sprite& g, const char* title, const char* line1,
                    const char* line2);

}  // namespace widgets
}  // namespace display
}  // namespace ts
