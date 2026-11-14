/**
 * @file DisplayManager.h
 * @brief Owns the panel, the off-screen canvas and the backlight.
 *
 * ---------------------------------------------------------------------------
 *  WHY THE CANVAS LIVES IN INTERNAL RAM, NOT PSRAM
 * ---------------------------------------------------------------------------
 *  An 80x160 RGB565 framebuffer is 25 600 bytes - small. Two considerations
 *  make internal RAM the right home for it despite 8 MB of PSRAM being free:
 *
 *   - The SPI DMA engine cannot read from the external PSRAM address range, so
 *     a canvas in PSRAM has to be copied into a bounce buffer before every
 *     push. That costs more RAM in total and more time.
 *   - Every draw call touches the canvas. PSRAM goes through the cache, and a
 *     full-screen fill from PSRAM measurably slower than from SRAM.
 *
 *  PSRAM is used where it genuinely pays: the track point cache, the CSV export
 *  staging buffer and the environment log history. See MemoryUtils.
 *
 *  If PSRAM is absent nothing here changes; the canvas was never in it.
 *  If the 25 KB canvas itself cannot be allocated, the manager falls back to
 *  drawing straight to the panel. The result flickers, but the device works.
 *
 * ---------------------------------------------------------------------------
 *  DRAW MODEL
 * ---------------------------------------------------------------------------
 *  Screens draw into canvas(), never onto the panel. present() pushes the
 *  finished frame in one DMA transfer, so a half-drawn frame is never visible
 *  and there is no tearing. A screen that only changed one field can call
 *  presentRegion() to push just that rectangle.
 */

#pragma once

#include <cstdint>

#include "display/LGFX_Config.h"

namespace ts {
namespace display {

class DisplayManager {
public:
    static DisplayManager& instance();

    /// Initialise the panel, allocate the canvas and turn on the backlight.
    bool begin();

    bool isReady() const { return ready_; }

    /// The physical panel. Use only for setup and diagnostics; screens should
    /// draw into canvas().
    LGFX& panel() { return lcd_; }

    /**
     * @brief The off-screen buffer every screen draws into.
     *
     * When the canvas could not be allocated this returns a sprite bound to
     * nothing; use hasCanvas() to detect that and fall back to panel().
     */
    LGFX_Sprite& canvas() { return canvas_; }
    bool hasCanvas() const { return canvasReady_; }

    /// Push the whole canvas to the panel.
    void present();

    /// Push only the given rectangle. Coordinates are clipped to the screen.
    void presentRegion(int16_t x, int16_t y, int16_t w, int16_t h);

    /**
     * @brief Push the canvas shifted horizontally by @p dx pixels.
     *
     * Used for the screen slide transition: the strip the canvas no longer
     * covers is filled with the theme background in the same locked bus
     * transaction, so no partially drawn frame is ever visible.
     */
    void presentShifted(int16_t dx);

    int16_t width() const  { return width_; }
    int16_t height() const { return height_; }

    // --- Backlight ----------------------------------------------------------

    /// 0..100 percent. 0 turns the backlight off completely.
    void    setBacklight(uint8_t percent);
    uint8_t backlight() const { return backlightPercent_; }

    /// Target brightness the display returns to when it wakes.
    void    setUserBrightness(uint8_t percent);
    uint8_t userBrightness() const { return userBrightness_; }

    /**
     * @brief Reset the inactivity timer and restore full brightness.
     * Called by the input layer on every button event.
     */
    void noteActivity();

    /**
     * @brief Drive the dim/off timers. Call once per UI tick.
     * @param dimAfterMs 0 disables dimming, @p offAfterMs 0 disables blanking.
     */
    void updatePowerSaving(uint32_t dimAfterMs, uint32_t offAfterMs);

    /// True when the backlight has been blanked by the inactivity timer.
    bool isBlanked() const { return blanked_; }

    // --- Rotation -----------------------------------------------------------

    /// 0..3. 0 and 2 are portrait, 1 and 3 landscape. Reallocates canvas() to
    /// match, so every screen must be written to cope with whichever size it
    /// gets - this is the manual "Rotazione" setting in Impostazioni.
    void    setRotation(uint8_t rotation);
    uint8_t rotation() const { return rotation_; }

    // --- Diagnostics --------------------------------------------------------

    /// Frames actually pushed since boot.
    uint32_t frameCount() const { return frameCount_; }
    /// Rolling average of present() duration, microseconds.
    uint32_t lastPresentMicros() const { return lastPresentMicros_; }
    /// Bytes occupied by the canvas, 0 if there is none.
    uint32_t canvasBytes() const;

    /// Draw a colour-bar and geometry pattern. Used by the Diagnostics screen
    /// to verify wiring, offsets and colour order by eye.
    void runSelfTest();

private:
    DisplayManager() = default;

    LGFX        lcd_;
    LGFX_Sprite canvas_{&lcd_};

    bool    ready_       = false;
    bool    canvasReady_ = false;
    int16_t width_       = 80;
    int16_t height_      = 160;
    uint8_t rotation_    = 0;

    uint8_t  backlightPercent_ = 0;
    uint8_t  userBrightness_   = 70;
    bool     dimmed_           = false;
    bool     blanked_          = false;
    uint32_t lastActivityMs_   = 0;

    uint32_t frameCount_        = 0;
    uint32_t lastPresentMicros_ = 0;
};

}  // namespace display
}  // namespace ts
