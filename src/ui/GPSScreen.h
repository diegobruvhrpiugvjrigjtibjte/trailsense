/**
 * @file GPSScreen.h
 * @brief Everything the receiver reports, across two pages.
 *
 * Two pages rather than one scrolling list: at 80x147 a page holds about
 * fourteen key/value rows, and splitting "where am I" from "how good is the
 * fix" means the answer to either question is one glance, not a scroll.
 *
 * The heading row is the one that needs care. Without a magnetometer this
 * device cannot report a direction while stationary, so below the speed
 * threshold the row says so in words instead of showing the last course, which
 * would be a stale number presented as current fact.
 */

#pragma once

#include <cstdint>

#include "ui/Screen.h"

namespace ts {
namespace ui {

class GPSScreen : public Screen {
public:
    ScreenId    id() const override { return ScreenId::Gps; }
    const char* title() const override;

    void onEnter(void* arg) override;
    bool handleInput(const input::InputEvent& event) override;
    void update(uint32_t nowMs, float dtSeconds) override;
    void draw(LGFX_Sprite& g) override;

    uint16_t accentColor() const override;
    uint32_t tickIntervalMs() const override { return 500; }

private:
    enum class Page : uint8_t { Position = 0, Quality, Count };

    void drawPosition(LGFX_Sprite& g);
    void drawQuality(LGFX_Sprite& g);

    Page     page_ = Page::Position;
    uint32_t lastFixMs_ = 0;
    uint8_t  lastSatellites_ = 0xFF;
};

}  // namespace ui
}  // namespace ts
