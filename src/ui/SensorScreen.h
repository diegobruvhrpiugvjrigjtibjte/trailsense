/**
 * @file SensorScreen.h
 * @brief Live view of every sensor and of the system itself, in four pages.
 *
 *   1. Environment - BME280/BMP280 readings, I2C address, status
 *   2. IMU         - raw axes, fused attitude, heading quality, calibration
 *   3. GPS         - fix, quality, counters
 *   4. System      - RAM, PSRAM, flash, tasks, uptime, FPS
 *
 * This is the screen for answering "is the hardware actually working?" without
 * a computer attached. Everything shown is a real measurement; where a value
 * is unavailable it says so rather than showing a zero.
 */

#pragma once

#include <cstdint>

#include "ui/Screen.h"

namespace ts {
namespace ui {

class SensorScreen : public Screen {
public:
    ScreenId    id() const override { return ScreenId::Sensors; }
    const char* title() const override;

    void onEnter(void* arg) override;
    bool handleInput(const input::InputEvent& event) override;
    void update(uint32_t nowMs, float dtSeconds) override;
    void draw(LGFX_Sprite& g) override;

    uint16_t accentColor() const override;
    uint32_t tickIntervalMs() const override { return 250; }

private:
    enum class Page : uint8_t { Environment = 0, Imu, Gps, System, Count };

    void drawEnvironment(LGFX_Sprite& g);
    void drawImu(LGFX_Sprite& g);
    void drawGps(LGFX_Sprite& g);
    void drawSystem(LGFX_Sprite& g);
    void drawPageDots(LGFX_Sprite& g);

    Page     page_       = Page::Environment;
    uint32_t lastPaintMs_ = 0;
};

}  // namespace ui
}  // namespace ts
