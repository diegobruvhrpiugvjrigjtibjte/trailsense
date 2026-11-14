/**
 * @file Screen.h
 * @brief Base class every screen derives from, and the screen registry ids.
 *
 * ---------------------------------------------------------------------------
 *  DIRTY-DRIVEN RENDERING
 * ---------------------------------------------------------------------------
 *  The UI task wakes at up to 30 Hz but only repaints when the current screen
 *  says it is dirty. A static screen therefore costs one comparison per tick
 *  instead of a full 25 KB framebuffer push, which matters for both battery
 *  life and for leaving the SPI bus free.
 *
 *  Screens mark themselves dirty when their own state changes, and update()
 *  is where they compare the freshly published sensor values against what they
 *  last drew. Marking dirty unconditionally in update() would defeat the whole
 *  mechanism, so it is done field by field.
 */

#pragma once

#include <cstdint>

#include "display/LGFX_Config.h"
#include "input/InputEvent.h"

namespace ts {
namespace ui {

enum class ScreenId : uint8_t {
    None = 0,
    Home,
    PressureExperiment,
    ExperimentDetail,
    Temperature,
    Gps,
    Sensors,
    TrackRecord,
    TrackList,
    TrackDetail,
    Navigation,
    Speed,
    WiFi,
    Settings,
    Calibration,
    Diagnostics,
    Keyboard,
    Script,
    Count,
};

const char* screenName(ScreenId id);

class Screen {
public:
    virtual ~Screen() = default;

    virtual ScreenId    id() const = 0;
    /// Text for the title strip. Return nullptr to draw no title.
    virtual const char* title() const = 0;

    /// Called every time the screen becomes visible. @p arg is whatever the
    /// pusher passed; each screen documents what it expects.
    virtual void onEnter(void* arg) { (void)arg; }
    virtual void onExit() {}

    /**
     * @brief React to one input event.
     * @return true if the event was consumed. Returning false lets the
     *         ScreenManager apply the global behaviour (LEFT goes back, long
     *         LEFT goes Home).
     */
    virtual bool handleInput(const input::InputEvent& event) {
        (void)event;
        return false;
    }

    /// Called once per UI tick before drawing. Mark dirty here if anything the
    /// screen displays has actually changed.
    virtual void update(uint32_t nowMs, float dtSeconds) {
        (void)nowMs;
        (void)dtSeconds;
    }

    /// Render into the shared canvas. The status bar is drawn afterwards.
    virtual void draw(LGFX_Sprite& g) = 0;

    /// False for full-bleed screens such as the keyboard.
    virtual bool wantsStatusBar() const { return true; }
    /// False for screens that draw their own header.
    virtual bool wantsTitleBar() const { return true; }

    /// Identity colour, used for the title underline and selection highlights.
    virtual uint16_t accentColor() const;

    /**
     * @brief Preferred interval, in milliseconds, between update() calls.
     *
     * A screen showing a live speedometer wants the fast tick; a settings
     * list does not. This only throttles update() (see
     * ScreenManager::tick()) - the UI task itself always runs at UI_TICK_MS
     * regardless, so input handling and redraw/animation timing stay
     * responsive no matter which screen is active.
     */
    virtual uint32_t tickIntervalMs() const;

    void markDirty() { dirty_ = true; }
    bool isDirty() const { return dirty_; }
    void clearDirty() { dirty_ = false; }

protected:
    bool dirty_ = true;
};

}  // namespace ui
}  // namespace ts
