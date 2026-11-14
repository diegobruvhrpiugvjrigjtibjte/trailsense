/**
 * @file HomeScreen.h
 * @brief The phone-style home screen every other screen is reached from.
 *
 * Two modes, switched with Down/Up rather than any separate screen (Home
 * stays a single ScreenId, kSelected_/mode_ are just state on it):
 *
 *  - Clock: the default. A big HH:MM, the date, and the chip temperature -
 *    the "what's happening right now" glance a phone's lock screen gives
 *    you, at 80x160 there is only room for a few of those, and everything
 *    else (GPS, WiFi, battery, recording) already lives in the persistent
 *    status bar every screen shows, so it is not repeated here.
 *  - Apps: Down from Clock reveals the twelve functions as a 3x4 icon
 *    grid - one icon per function, no inline text (a name would need
 *    truncating past illegibility at a 26 px cell width) - the currently
 *    selected one's full name is shown above the grid instead. Up from the
 *    top row returns to Clock; OK opens the selection the same way the old
 *    single-column list did, via ScreenManager::push(), which is also
 *    where the "opens with a small animation" the grid needs comes from -
 *    push() already slides every screen in, nothing new was built for it.
 */

#pragma once

#include <cstddef>
#include <cstdint>

#include "ui/Screen.h"

namespace ts {
namespace ui {

class HomeScreen : public Screen {
public:
    ScreenId    id() const override { return ScreenId::Home; }
    const char* title() const override { return nullptr; }
    bool        wantsTitleBar() const override { return false; }

    void onEnter(void* arg) override;
    bool handleInput(const input::InputEvent& event) override;
    void update(uint32_t nowMs, float dtSeconds) override;
    void draw(LGFX_Sprite& g) override;

    uint32_t tickIntervalMs() const override;

private:
    static constexpr uint8_t ENTRY_COUNT = 13;
    static constexpr uint8_t GRID_COLS   = 3;
    /// Rounded up: 13 does not divide evenly by 3, so the last row has one
    /// icon and two empty cells - handleAppsInput()/drawApps() both know
    /// how to skip those rather than assume every row is full.
    static constexpr uint8_t GRID_ROWS = (ENTRY_COUNT + GRID_COLS - 1) / GRID_COLS;

    enum class Mode : uint8_t { Clock, Apps };

    void drawClock(LGFX_Sprite& g) const;
    void drawApps(LGFX_Sprite& g) const;
    bool handleClockInput(const input::InputEvent& event);
    bool handleAppsInput(const input::InputEvent& event);
    uint16_t accentFor(uint8_t paletteSlot) const;

    Mode    mode_     = Mode::Clock;
    uint8_t selected_ = 0;

    /// Compared each tick so a screen with nothing new to show is not
    /// repainted. Only Clock mode has anything that changes on its own
    /// (the minute, the chip temperature) - Apps mode is static until
    /// input changes it, which already calls markDirty() directly.
    uint32_t lastValueHash_ = 0;
    uint32_t computeValueHash() const;
};

}  // namespace ui
}  // namespace ts
