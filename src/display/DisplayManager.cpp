#include "display/DisplayManager.h"

#include <Arduino.h>

#include "Config.h"
#include "board/BoardConfig.h"
#include "display/Theme.h"
#include "utils/Logger.h"
#include "utils/MathUtils.h"

namespace ts {
namespace display {
namespace {
constexpr const char* kTag = "LCD";
}  // namespace

DisplayManager& DisplayManager::instance() {
    static DisplayManager mgr;
    return mgr;
}

bool DisplayManager::begin() {
    if (ready_) {
        return true;
    }

    if (!lcd_.init()) {
        TS_LOGE(kTag, "panel init failed");
        return false;
    }

    lcd_.setRotation(board::PANEL_DEFAULT_ROTATION);
    rotation_ = board::PANEL_DEFAULT_ROTATION;
    width_    = static_cast<int16_t>(lcd_.width());
    height_   = static_cast<int16_t>(lcd_.height());

    lcd_.fillScreen(theme().background);

    // 16 bpp canvas, allocated from internal RAM. setPsram(false) is explicit
    // rather than relying on the default, because the DMA engine cannot read
    // PSRAM and a silent move there would cost a bounce buffer per frame.
    canvas_.setPsram(false);
    canvas_.setColorDepth(16);
    canvasReady_ = (canvas_.createSprite(width_, height_) != nullptr);

    if (canvasReady_) {
        canvas_.fillSprite(theme().background);
        TS_LOGI(kTag, "canvas %dx%d, %lu bytes internal RAM", width_, height_,
                static_cast<unsigned long>(canvasBytes()));
    } else {
        // Not fatal: screens can draw straight to the panel. It flickers, but
        // an instrument that shows a flickering display beats one that shows
        // nothing at all.
        TS_LOGW(kTag, "canvas allocation failed: falling back to direct draw");
    }

    ready_           = true;
    lastActivityMs_  = millis();
    setBacklight(config::BACKLIGHT_DEFAULT_PCT);
    userBrightness_  = config::BACKLIGHT_DEFAULT_PCT;

    TS_LOGI(kTag, "display ready %dx%d rotation %u", width_, height_, rotation_);
    return true;
}

void DisplayManager::present() {
    if (!ready_) {
        return;
    }
    if (!canvasReady_) {
        return;  // screens drew straight onto the panel; nothing to push
    }

    const uint32_t start = micros();
    canvas_.pushSprite(0, 0);
    lastPresentMicros_ = micros() - start;
    ++frameCount_;
}

void DisplayManager::presentShifted(int16_t dx) {
    if (!ready_ || !canvasReady_) {
        return;
    }
    if (dx == 0) {
        present();
        return;
    }

    const uint32_t start = micros();
    lcd_.startWrite();

    // Fill whichever edge the shifted canvas leaves uncovered.
    if (dx > 0) {
        lcd_.fillRect(0, 0, dx, height_, theme().background);
    } else {
        lcd_.fillRect(width_ + dx, 0, -dx, height_, theme().background);
    }
    canvas_.pushSprite(dx, 0);

    lcd_.endWrite();
    lastPresentMicros_ = micros() - start;
    ++frameCount_;
}

void DisplayManager::presentRegion(int16_t x, int16_t y, int16_t w, int16_t h) {
    if (!ready_ || !canvasReady_) {
        return;
    }

    // Clip to the panel. Pushing a rectangle that extends past the edge would
    // make LovyanGFX write outside the frame memory window.
    if (x < 0) {
        w += x;
        x = 0;
    }
    if (y < 0) {
        h += y;
        y = 0;
    }
    if (x >= width_ || y >= height_) {
        return;
    }
    if (x + w > width_) {
        w = width_ - x;
    }
    if (y + h > height_) {
        h = height_ - y;
    }
    if (w <= 0 || h <= 0) {
        return;
    }

    const uint32_t start = micros();
    lcd_.startWrite();
    lcd_.setAddrWindow(x, y, w, h);
    for (int16_t row = 0; row < h; ++row) {
        lcd_.pushPixels(
            static_cast<const uint16_t*>(canvas_.getBuffer()) +
                static_cast<size_t>(y + row) * static_cast<size_t>(width_) + x,
            static_cast<uint32_t>(w), true);
    }
    lcd_.endWrite();
    lastPresentMicros_ = micros() - start;
    ++frameCount_;
}

uint32_t DisplayManager::canvasBytes() const {
    if (!canvasReady_) {
        return 0;
    }
    return static_cast<uint32_t>(width_) * static_cast<uint32_t>(height_) * 2U;
}

// -----------------------------------------------------------------------------
// Backlight
// -----------------------------------------------------------------------------

void DisplayManager::setBacklight(uint8_t percent) {
    const uint8_t pct = math::clamp<uint8_t>(percent, 0, 100);
    backlightPercent_ = pct;
    // LovyanGFX takes 0..255; scale rather than truncate so 100% is full on.
    lcd_.setBrightness(static_cast<uint8_t>((static_cast<uint16_t>(pct) * 255U) / 100U));
    blanked_ = (pct == 0);
}

void DisplayManager::setUserBrightness(uint8_t percent) {
    userBrightness_ = math::clamp<uint8_t>(percent, 5, 100);
    if (!dimmed_ && !blanked_) {
        setBacklight(userBrightness_);
    }
}

void DisplayManager::noteActivity() {
    lastActivityMs_ = millis();
    if (dimmed_ || blanked_) {
        dimmed_  = false;
        blanked_ = false;
        setBacklight(userBrightness_);
    }
}

void DisplayManager::updatePowerSaving(uint32_t dimAfterMs, uint32_t offAfterMs) {
    if (!ready_) {
        return;
    }
    const uint32_t idle = millis() - lastActivityMs_;

    if (offAfterMs > 0 && idle >= offAfterMs) {
        if (!blanked_) {
            blanked_ = true;
            dimmed_  = false;
            setBacklight(0);
            TS_LOGD(kTag, "backlight off after %lu ms idle",
                    static_cast<unsigned long>(idle));
        }
        return;
    }

    if (dimAfterMs > 0 && idle >= dimAfterMs) {
        if (!dimmed_ && !blanked_) {
            dimmed_ = true;
            setBacklight(math::minOf<uint8_t>(config::BACKLIGHT_DIM_PCT, userBrightness_));
        }
    }
}

void DisplayManager::setRotation(uint8_t rotation) {
    const uint8_t r = static_cast<uint8_t>(rotation & 0x03);
    if (r == rotation_ || !ready_) {
        return;
    }

    rotation_ = r;
    lcd_.setRotation(r);

    const int16_t newW = static_cast<int16_t>(lcd_.width());
    const int16_t newH = static_cast<int16_t>(lcd_.height());

    // Portrait and landscape have different dimensions, so the canvas has to be
    // rebuilt. Free first: allocating the new one before releasing the old
    // would need 51 KB simultaneously and could fail on a fragmented heap.
    if (canvasReady_) {
        canvas_.deleteSprite();
        canvasReady_ = false;
    }
    width_  = newW;
    height_ = newH;

    canvas_.setPsram(false);
    canvas_.setColorDepth(16);
    canvasReady_ = (canvas_.createSprite(width_, height_) != nullptr);
    if (canvasReady_) {
        canvas_.fillSprite(theme().background);
    } else {
        TS_LOGW(kTag, "canvas realloc failed after rotation");
    }

    lcd_.fillScreen(theme().background);
    TS_LOGI(kTag, "rotation %u, now %dx%d", r, width_, height_);
}

void DisplayManager::runSelfTest() {
    if (!ready_) {
        return;
    }

    // Solid primaries first: verifies the RGB order and that no channel is
    // stuck. If red and blue swap here, PANEL_RGB_ORDER_BGR is wrong.
    const uint16_t bars[6] = {
        rgb565(255, 0, 0),   rgb565(0, 255, 0),   rgb565(0, 0, 255),
        rgb565(255, 255, 0), rgb565(0, 255, 255), rgb565(255, 255, 255),
    };
    // vTaskDelay, not delay(): this runs on the UI task and must yield the CPU
    // to the sensor tasks rather than busy-waiting through the whole sequence.
    for (int i = 0; i < 6; ++i) {
        lcd_.fillScreen(bars[i]);
        vTaskDelay(pdMS_TO_TICKS(180));
    }

    // A one-pixel frame at the very edge plus corner markers: verifies the
    // column/row offsets. If any edge is missing or a coloured band appears,
    // PANEL_OFFSET_X / PANEL_OFFSET_Y need adjusting.
    lcd_.fillScreen(rgb565(0, 0, 0));
    lcd_.drawRect(0, 0, width_, height_, rgb565(255, 255, 255));
    lcd_.drawFastHLine(0, height_ / 2, width_, rgb565(80, 80, 80));
    lcd_.drawFastVLine(width_ / 2, 0, height_, rgb565(80, 80, 80));
    lcd_.fillRect(0, 0, 4, 4, rgb565(255, 0, 0));
    lcd_.fillRect(width_ - 4, 0, 4, 4, rgb565(0, 255, 0));
    lcd_.fillRect(0, height_ - 4, 4, 4, rgb565(0, 0, 255));
    lcd_.fillRect(width_ - 4, height_ - 4, 4, 4, rgb565(255, 255, 0));
    vTaskDelay(pdMS_TO_TICKS(1500));

    lcd_.fillScreen(theme().background);
    if (canvasReady_) {
        canvas_.fillSprite(theme().background);
    }
}

}  // namespace display
}  // namespace ts
