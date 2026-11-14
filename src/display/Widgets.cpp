#include "display/Widgets.h"

#include <cmath>
#include <cstdio>
#include <cstring>

#include "display/Fonts.h"
#include "display/Icons.h"
#include "display/Theme.h"
#include "utils/MathUtils.h"

namespace ts {
namespace display {
namespace widgets {
namespace {

using layout::MARGIN;
using layout::SCREEN_H;
using layout::SCREEN_W;

/// Left-aligned tiny text at (x, y) with the top of the glyph at y.
void tinyText(LGFX_Sprite& g, int16_t x, int16_t y, const char* text, uint16_t color) {
    g.setFont(fonts::tiny());
    g.setTextColor(color);
    g.setTextDatum(lgfx::textdatum_t::top_left);
    g.drawString(text, x, y);
}

void tinyTextRight(LGFX_Sprite& g, int16_t x, int16_t y, const char* text,
                   uint16_t color) {
    g.setFont(fonts::tiny());
    g.setTextColor(color);
    g.setTextDatum(lgfx::textdatum_t::top_right);
    g.drawString(text, x, y);
}

}  // namespace

// -----------------------------------------------------------------------------
// Text fitting
// -----------------------------------------------------------------------------

void fitText(char* out, size_t outSize, const char* in, size_t maxChars) {
    if (out == nullptr || outSize == 0) {
        return;
    }
    out[0] = '\0';
    if (in == nullptr) {
        return;
    }

    const size_t limit = math::minOf(maxChars, outSize - 1);
    const size_t len   = std::strlen(in);

    if (len <= limit) {
        std::memcpy(out, in, len);
        out[len] = '\0';
        return;
    }

    if (limit == 0) {
        return;
    }
    if (limit <= 1) {
        out[0] = '.';
        out[1] = '\0';
        return;
    }

    // Keep limit-1 characters and mark the truncation with a single period, so
    // the user can tell the name continues.
    std::memcpy(out, in, limit - 1);
    out[limit - 1] = '.';
    out[limit]     = '\0';
}

// -----------------------------------------------------------------------------
// Structure
// -----------------------------------------------------------------------------

void clearBackground(LGFX_Sprite& g) {
    g.fillSprite(theme().background);
}

void drawTitle(LGFX_Sprite& g, const char* title, uint16_t accent) {
    const Palette& p = theme();
    const int16_t y = layout::STATUS_H;

    g.fillRect(0, y, SCREEN_W, layout::TITLE_H, p.surface);
    g.drawFastHLine(0, y + layout::TITLE_H - 1, SCREEN_W, accent);

    char buf[20];
    fitText(buf, sizeof(buf), title, tinyCharsFor(SCREEN_W - 2 * MARGIN));

    g.setFont(fonts::tiny());
    g.setTextColor(p.textPrimary);
    g.setTextDatum(lgfx::textdatum_t::middle_center);
    g.drawString(buf, SCREEN_W / 2, y + (layout::TITLE_H - 1) / 2);
}

void drawSectionHeader(LGFX_Sprite& g, int16_t y, const char* text) {
    const Palette& p = theme();
    tinyText(g, MARGIN, y, text, p.textSecondary);
    g.drawFastHLine(MARGIN, y + fonts::TINY_H + 1, SCREEN_W - 2 * MARGIN, p.border);
}

void drawPanel(LGFX_Sprite& g, int16_t x, int16_t y, int16_t w, int16_t h,
               bool outlined) {
    const Palette& p = theme();
    g.fillRoundRect(x, y, w, h, layout::CORNER, p.surface);
    if (outlined) {
        g.drawRoundRect(x, y, w, h, layout::CORNER, p.border);
    }
}

// -----------------------------------------------------------------------------
// Rows and values
// -----------------------------------------------------------------------------

void drawListRow(LGFX_Sprite& g, int16_t y, int16_t h, const char* text,
                 const char* secondary, bool selected, uint16_t accent) {
    const Palette& p = theme();

    if (selected) {
        g.fillRoundRect(MARGIN - 1, y, SCREEN_W - 2 * (MARGIN - 1), h,
                        layout::CORNER, p.surfaceAlt);
        g.drawRoundRect(MARGIN - 1, y, SCREEN_W - 2 * (MARGIN - 1), h,
                        layout::CORNER, accent);
        // Focus pip on the left edge.
        g.fillRect(MARGIN, y + h / 2 - 2, 2, 4, accent);
    }

    // Reserve room on the right for the secondary text so the two cannot
    // overlap on a narrow panel.
    int16_t secondaryW = 0;
    if (secondary != nullptr && secondary[0] != '\0') {
        secondaryW = static_cast<int16_t>(std::strlen(secondary) * fonts::TINY_W + 3);
    }

    const int16_t textX = static_cast<int16_t>(MARGIN + (selected ? 4 : 1));
    const int16_t availW = static_cast<int16_t>(SCREEN_W - textX - MARGIN - secondaryW);

    char buf[24];
    fitText(buf, sizeof(buf), text, tinyCharsFor(availW));

    g.setFont(fonts::tiny());
    g.setTextColor(selected ? p.textPrimary : p.textSecondary);
    g.setTextDatum(lgfx::textdatum_t::middle_left);
    g.drawString(buf, textX, y + h / 2);

    if (secondaryW > 0) {
        g.setTextColor(selected ? accent : p.textDisabled);
        g.setTextDatum(lgfx::textdatum_t::middle_right);
        g.drawString(secondary, SCREEN_W - MARGIN, y + h / 2);
    }
}

void drawKeyValue(LGFX_Sprite& g, int16_t y, const char* label, const char* value) {
    drawKeyValueColored(g, y, label, value, theme().textPrimary);
}

void drawKeyValueColored(LGFX_Sprite& g, int16_t y, const char* label,
                         const char* value, uint16_t valueColor) {
    const Palette& p = theme();

    const size_t valueLen = (value != nullptr) ? std::strlen(value) : 0;
    const int16_t valueW  = static_cast<int16_t>(valueLen * fonts::TINY_W);
    const int16_t labelW  = static_cast<int16_t>(SCREEN_W - 2 * MARGIN - valueW - 2);

    char buf[20];
    fitText(buf, sizeof(buf), label, tinyCharsFor(labelW));

    tinyText(g, MARGIN, y, buf, p.textSecondary);
    if (valueLen > 0) {
        tinyTextRight(g, SCREEN_W - MARGIN, y, value, valueColor);
    }
}

void drawBigValue(LGFX_Sprite& g, int16_t y, const char* value, const char* unit,
                  uint16_t color) {
    const Palette& p = theme();

    g.setFont(fonts::big());
    g.setTextColor(color);
    g.setTextDatum(lgfx::textdatum_t::top_center);
    g.drawString(value, SCREEN_W / 2, y);

    if (unit != nullptr && unit[0] != '\0') {
        g.setFont(fonts::tiny());
        g.setTextColor(p.textSecondary);
        g.setTextDatum(lgfx::textdatum_t::top_center);
        g.drawString(unit, SCREEN_W / 2, y + fonts::BIG_H);
    }
}

void drawCenteredTiny(LGFX_Sprite& g, int16_t y, const char* text, uint16_t color) {
    char buf[24];
    fitText(buf, sizeof(buf), text, tinyCharsFor(SCREEN_W - 2 * MARGIN));

    g.setFont(fonts::tiny());
    g.setTextColor(color);
    g.setTextDatum(lgfx::textdatum_t::top_center);
    g.drawString(buf, SCREEN_W / 2, y);
}

// -----------------------------------------------------------------------------
// Home cards
// -----------------------------------------------------------------------------

void drawCard(LGFX_Sprite& g, int16_t x, int16_t y, int16_t w, int16_t h,
              uint8_t iconIndex, const char* name, const char* quickValue,
              uint16_t accent, bool selected) {
    const Palette& p = theme();

    g.fillRoundRect(x, y, w, h, layout::CORNER, selected ? p.surfaceAlt : p.surface);
    g.drawRoundRect(x, y, w, h, layout::CORNER, selected ? accent : p.border);

    if (selected) {
        // Accent stripe down the left edge marks the focused card without
        // costing any of the already tight horizontal space for text.
        g.fillRect(x + 1, y + 3, 2, h - 6, accent);
    }

    const int16_t iconX = static_cast<int16_t>(x + 5);
    const int16_t iconY = static_cast<int16_t>(y + (h - icons::CARD_SIZE) / 2);
    icons::cardIcon(g, iconIndex, iconX, iconY, selected ? accent : p.textSecondary);

    const int16_t textX = static_cast<int16_t>(iconX + icons::CARD_SIZE + 4);
    const int16_t availW = static_cast<int16_t>(x + w - textX - 3);

    char buf[20];
    fitText(buf, sizeof(buf), name, tinyCharsFor(availW));

    const bool hasValue = (quickValue != nullptr && quickValue[0] != '\0');

    g.setFont(fonts::tiny());
    g.setTextColor(selected ? p.textPrimary : p.textSecondary);
    g.setTextDatum(lgfx::textdatum_t::top_left);
    g.drawString(buf, textX, hasValue ? (y + 7) : (y + (h - fonts::TINY_H) / 2));

    if (hasValue) {
        char vbuf[16];
        fitText(vbuf, sizeof(vbuf), quickValue, tinyCharsFor(availW));
        g.setTextColor(selected ? accent : p.textDisabled);
        g.drawString(vbuf, textX, y + 19);
    }
}

// -----------------------------------------------------------------------------
// Indicators
// -----------------------------------------------------------------------------

void drawProgressBar(LGFX_Sprite& g, int16_t x, int16_t y, int16_t w, int16_t h,
                     uint8_t percent, uint16_t color) {
    const Palette& p = theme();
    if (w <= 2 || h <= 1) {
        return;
    }

    g.drawRoundRect(x, y, w, h, 1, p.border);
    const int16_t inner = static_cast<int16_t>(w - 2);
    const int16_t fill =
        static_cast<int16_t>((static_cast<int32_t>(math::clamp<uint8_t>(percent, 0, 100)) *
                              inner) / 100);
    if (fill > 0) {
        g.fillRect(x + 1, y + 1, fill, h - 2, color);
    }
}

void drawBadge(LGFX_Sprite& g, int16_t x, int16_t y, const char* text,
               uint16_t background, uint16_t foreground) {
    if (text == nullptr || text[0] == '\0') {
        return;
    }
    const int16_t w =
        static_cast<int16_t>(std::strlen(text) * fonts::TINY_W + 5);
    const int16_t h = fonts::TINY_H + 4;

    g.fillRoundRect(x, y, w, h, 2, background);
    g.setFont(fonts::tiny());
    g.setTextColor(foreground);
    g.setTextDatum(lgfx::textdatum_t::middle_center);
    g.drawString(text, x + w / 2, y + h / 2);
}

void drawScrollbar(LGFX_Sprite& g, int16_t x, int16_t y, int16_t h,
                   size_t totalItems, size_t visibleItems, size_t firstVisible) {
    const Palette& p = theme();
    if (totalItems <= visibleItems || h <= 4) {
        return;   // everything fits: no scrollbar to draw
    }

    g.fillRect(x, y, layout::SCROLLBAR_W, h, p.surface);

    // Thumb length proportional to the visible fraction, with a floor so it
    // never becomes a single invisible pixel on a long list.
    int32_t thumb = (static_cast<int32_t>(visibleItems) * h) /
                    static_cast<int32_t>(totalItems);
    if (thumb < 6) {
        thumb = 6;
    }
    if (thumb > h) {
        thumb = h;
    }

    const int32_t maxFirst = static_cast<int32_t>(totalItems - visibleItems);
    const int32_t travel   = h - thumb;
    const int32_t offset =
        (maxFirst > 0) ? (static_cast<int32_t>(firstVisible) * travel) / maxFirst : 0;

    g.fillRect(x, static_cast<int16_t>(y + offset), layout::SCROLLBAR_W,
               static_cast<int16_t>(thumb), p.accent);
}

void drawSpinner(LGFX_Sprite& g, int16_t cx, int16_t cy, int16_t radius,
                 uint32_t phase, uint16_t color) {
    const Palette& p = theme();
    g.drawCircle(cx, cy, radius, p.border);

    const float start = static_cast<float>(phase % 360U);
    for (float a = 0.0f; a < 110.0f; a += 6.0f) {
        const float rad = (start + a) * 3.14159265f / 180.0f;
        g.fillCircle(static_cast<int16_t>(cx + radius * std::cos(rad)),
                     static_cast<int16_t>(cy + radius * std::sin(rad)), 1, color);
    }
}

int16_t drawWarningBanner(LGFX_Sprite& g, int16_t y, const char* text,
                          uint16_t color) {
    const Palette& p = theme();
    const int16_t h = fonts::TINY_H + 6;

    g.fillRoundRect(MARGIN - 2, y, SCREEN_W - 2 * (MARGIN - 2), h, 2, p.surface);
    g.drawRoundRect(MARGIN - 2, y, SCREEN_W - 2 * (MARGIN - 2), h, 2, color);
    icons::warning(g, MARGIN, y - 1, color);

    char buf[20];
    fitText(buf, sizeof(buf), text,
            tinyCharsFor(SCREEN_W - 2 * MARGIN - icons::STATUS_SIZE - 4));

    g.setFont(fonts::tiny());
    g.setTextColor(color);
    g.setTextDatum(lgfx::textdatum_t::middle_left);
    g.drawString(buf, MARGIN + icons::STATUS_SIZE + 2, y + h / 2);

    return h;
}

void drawEmptyState(LGFX_Sprite& g, int16_t y, int16_t h, const char* line1,
                    const char* line2) {
    const Palette& p = theme();
    const int16_t centre = static_cast<int16_t>(y + h / 2);

    if (line2 != nullptr && line2[0] != '\0') {
        drawCenteredTiny(g, centre - fonts::TINY_H - 1, line1, p.textSecondary);
        drawCenteredTiny(g, centre + 2, line2, p.textDisabled);
    } else {
        drawCenteredTiny(g, centre - fonts::TINY_H / 2, line1, p.textSecondary);
    }
}

// -----------------------------------------------------------------------------
// Graphs
// -----------------------------------------------------------------------------

void drawLineGraph(LGFX_Sprite& g, int16_t x, int16_t y, int16_t w, int16_t h,
                   const float* values, size_t count, uint16_t lineColor,
                   bool drawAxes) {
    const Palette& p = theme();
    if (w < 4 || h < 4) {
        return;
    }

    if (drawAxes) {
        g.drawRect(x, y, w, h, p.graphGrid);
        g.drawFastHLine(x + 1, y + h / 2, w - 2, p.graphGrid);
    }

    if (values == nullptr || count < 2) {
        drawEmptyState(g, y, h, "Nessun dato", nullptr);
        return;
    }

    float lo = values[0];
    float hi = values[0];
    for (size_t i = 1; i < count; ++i) {
        if (!math::isFiniteValue(values[i])) {
            continue;
        }
        if (values[i] < lo) lo = values[i];
        if (values[i] > hi) hi = values[i];
    }

    const float range = hi - lo;
    const int16_t plotY = static_cast<int16_t>(y + 1);
    const int16_t plotH = static_cast<int16_t>(h - 2);

    // A flat series has zero range: draw it down the middle rather than
    // dividing by zero and producing a NaN coordinate.
    const bool flat = (range < 1e-6f);

    int16_t prevX = 0;
    int16_t prevY = 0;
    bool    havePrev = false;

    for (size_t i = 0; i < count; ++i) {
        if (!math::isFiniteValue(values[i])) {
            havePrev = false;
            continue;
        }
        const int16_t px = static_cast<int16_t>(
            x + 1 + (static_cast<int32_t>(i) * (w - 3)) /
                        static_cast<int32_t>(count - 1));
        const float norm = flat ? 0.5f : (values[i] - lo) / range;
        const int16_t py = static_cast<int16_t>(
            plotY + plotH - 1 - std::lround(norm * static_cast<float>(plotH - 1)));

        if (havePrev) {
            g.drawLine(prevX, prevY, px, py, lineColor);
        }
        prevX = px;
        prevY = py;
        havePrev = true;
    }
}

void drawScatterGraph(LGFX_Sprite& g, int16_t x, int16_t y, int16_t w, int16_t h,
                      const float* xs, const float* ys, size_t count,
                      uint16_t pointColor, bool connect, const GraphFit& fit) {
    const Palette& p = theme();
    if (w < 6 || h < 6) {
        return;
    }

    g.drawRect(x, y, w, h, p.graphGrid);

    if (xs == nullptr || ys == nullptr || count == 0) {
        drawEmptyState(g, y, h, "Nessuna", "misura");
        return;
    }

    float xLo = xs[0], xHi = xs[0], yLo = ys[0], yHi = ys[0];
    for (size_t i = 1; i < count; ++i) {
        if (xs[i] < xLo) xLo = xs[i];
        if (xs[i] > xHi) xHi = xs[i];
        if (ys[i] < yLo) yLo = ys[i];
        if (ys[i] > yHi) yHi = ys[i];
    }

    // Pad a degenerate axis so a single point, or a set sharing one coordinate,
    // lands in the middle instead of on the border.
    if (xHi - xLo < 1e-6f) {
        xLo -= 1.0f;
        xHi += 1.0f;
    }
    if (yHi - yLo < 1e-6f) {
        yLo -= 1.0f;
        yHi += 1.0f;
    }

    const int16_t plotX = static_cast<int16_t>(x + 2);
    const int16_t plotY = static_cast<int16_t>(y + 2);
    const int16_t plotW = static_cast<int16_t>(w - 4);
    const int16_t plotH = static_cast<int16_t>(h - 4);

    auto toPixelX = [&](float v) -> int16_t {
        return static_cast<int16_t>(
            plotX + std::lround((v - xLo) / (xHi - xLo) * static_cast<float>(plotW - 1)));
    };
    auto toPixelY = [&](float v) -> int16_t {
        // Screen y grows downward, so a larger value sits higher.
        return static_cast<int16_t>(
            plotY + plotH - 1 -
            std::lround((v - yLo) / (yHi - yLo) * static_cast<float>(plotH - 1)));
    };

    if (fit.valid) {
        const int16_t x0 = toPixelX(xLo);
        const int16_t x1 = toPixelX(xHi);
        const int16_t y0 = toPixelY(fit.slope * xLo + fit.intercept);
        const int16_t y1 = toPixelY(fit.slope * xHi + fit.intercept);
        g.drawLine(x0, y0, x1, y1, p.textDisabled);
    }

    if (connect && count > 1) {
        for (size_t i = 1; i < count; ++i) {
            g.drawLine(toPixelX(xs[i - 1]), toPixelY(ys[i - 1]),
                       toPixelX(xs[i]), toPixelY(ys[i]), p.accentDim);
        }
    }

    for (size_t i = 0; i < count; ++i) {
        g.fillCircle(toPixelX(xs[i]), toPixelY(ys[i]), 1, pointColor);
    }
}

// -----------------------------------------------------------------------------
// Dialogs
// -----------------------------------------------------------------------------

void drawConfirmDialog(LGFX_Sprite& g, const char* title, const char* line1,
                       const char* line2, const char* confirmLabel,
                       const char* cancelLabel, bool confirmSelected,
                       bool destructive) {
    const Palette& p = theme();

    const int16_t boxW = SCREEN_W - 6;
    const int16_t boxH = 82;
    const int16_t boxX = 3;
    const int16_t boxY = (SCREEN_H - boxH) / 2;

    const uint16_t edge = destructive ? p.danger : p.accent;

    // Dim the screen behind the dialog so the modal state is unmistakable.
    g.fillRect(0, layout::STATUS_H, SCREEN_W, SCREEN_H - layout::STATUS_H,
               p.background);

    g.fillRoundRect(boxX, boxY, boxW, boxH, layout::CORNER, p.surface);
    g.drawRoundRect(boxX, boxY, boxW, boxH, layout::CORNER, edge);

    g.setFont(fonts::tiny());
    g.setTextDatum(lgfx::textdatum_t::top_center);
    g.setTextColor(edge);
    char buf[20];
    fitText(buf, sizeof(buf), title, tinyCharsFor(boxW - 6));
    g.drawString(buf, SCREEN_W / 2, boxY + 5);

    g.setTextColor(p.textPrimary);
    if (line1 != nullptr) {
        fitText(buf, sizeof(buf), line1, tinyCharsFor(boxW - 6));
        g.drawString(buf, SCREEN_W / 2, boxY + 19);
    }
    if (line2 != nullptr) {
        g.setTextColor(p.textSecondary);
        fitText(buf, sizeof(buf), line2, tinyCharsFor(boxW - 6));
        g.drawString(buf, SCREEN_W / 2, boxY + 30);
    }

    // Two stacked buttons: side by side would leave 4 characters each.
    const int16_t btnW = static_cast<int16_t>(boxW - 12);
    const int16_t btnH = 15;
    const int16_t btnX = static_cast<int16_t>(boxX + 6);

    const int16_t confirmY = static_cast<int16_t>(boxY + 44);
    g.fillRoundRect(btnX, confirmY, btnW, btnH, 2,
                    confirmSelected ? edge : p.surfaceAlt);
    g.setTextColor(confirmSelected ? p.background : p.textSecondary);
    g.setTextDatum(lgfx::textdatum_t::middle_center);
    g.drawString(confirmLabel, SCREEN_W / 2, confirmY + btnH / 2);

    const int16_t cancelY = static_cast<int16_t>(boxY + 62);
    g.fillRoundRect(btnX, cancelY, btnW, btnH, 2,
                    confirmSelected ? p.surfaceAlt : p.accent);
    g.setTextColor(confirmSelected ? p.textSecondary : p.background);
    g.drawString(cancelLabel, SCREEN_W / 2, cancelY + btnH / 2);
}

void drawMessageBox(LGFX_Sprite& g, const char* title, const char* line1,
                    const char* line2) {
    const Palette& p = theme();

    const int16_t boxW = SCREEN_W - 6;
    const int16_t boxH = 52;
    const int16_t boxX = 3;
    const int16_t boxY = (SCREEN_H - boxH) / 2;

    g.fillRoundRect(boxX, boxY, boxW, boxH, layout::CORNER, p.surface);
    g.drawRoundRect(boxX, boxY, boxW, boxH, layout::CORNER, p.accent);

    g.setFont(fonts::tiny());
    g.setTextDatum(lgfx::textdatum_t::top_center);

    char buf[20];
    g.setTextColor(p.accent);
    fitText(buf, sizeof(buf), title, tinyCharsFor(boxW - 6));
    g.drawString(buf, SCREEN_W / 2, boxY + 6);

    g.setTextColor(p.textPrimary);
    if (line1 != nullptr) {
        fitText(buf, sizeof(buf), line1, tinyCharsFor(boxW - 6));
        g.drawString(buf, SCREEN_W / 2, boxY + 22);
    }
    if (line2 != nullptr) {
        g.setTextColor(p.textSecondary);
        fitText(buf, sizeof(buf), line2, tinyCharsFor(boxW - 6));
        g.drawString(buf, SCREEN_W / 2, boxY + 34);
    }
}

}  // namespace widgets
}  // namespace display
}  // namespace ts
