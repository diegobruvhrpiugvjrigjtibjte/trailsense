/**
 * @file CalibrationScreen.h
 * @brief IMU axis verification, bias calibration and barometer reference.
 *
 * ---------------------------------------------------------------------------
 *  THE AXIS VIEW IS THE POINT
 * ---------------------------------------------------------------------------
 *  The firmware never assumes how the GY-521 is glued into the case. This
 *  screen draws the three measured axes as live bars, plus roll and pitch as
 *  an artificial horizon, so the mounting can be verified by physically
 *  tilting the device and watching which bar moves.
 *
 *  If the wrong bar moves, the axis preset is changed here and takes effect
 *  immediately - no recompile, no guessing.
 *
 *  Reference posture: device flat on a table, screen up. The accelerometer
 *  must then read approximately (0, 0, +1 g). That single check catches almost
 *  every mounting mistake.
 *
 * ---------------------------------------------------------------------------
 *  CALIBRATION
 * ---------------------------------------------------------------------------
 *  Non-blocking and motion-gated: the state machine in MPU6050Manager refuses
 *  to average a moving gyro and restarts itself if the device is disturbed, so
 *  a calibration that completes is one that is actually valid.
 */

#pragma once

#include <cstdint>

#include "ui/Screen.h"

namespace ts {
namespace ui {

class CalibrationScreen : public Screen {
public:
    ScreenId    id() const override { return ScreenId::Calibration; }
    const char* title() const override;

    void onEnter(void* arg) override;
    bool handleInput(const input::InputEvent& event) override;
    void update(uint32_t nowMs, float dtSeconds) override;
    void draw(LGFX_Sprite& g) override;

    uint16_t accentColor() const override;
    uint32_t tickIntervalMs() const override { return 100; }

private:
    enum class View : uint8_t { Axes = 0, Actions, Barometer, Count };

    enum class Action : uint8_t {
        CalibrateGyro = 0,
        CalibrateGyroAndAccel,
        AxisPreset,
        ClearCalibration,
        Count,
    };

    void drawAxes(LGFX_Sprite& g);
    void drawActions(LGFX_Sprite& g);
    void drawBarometer(LGFX_Sprite& g);
    void drawAxisBar(LGFX_Sprite& g, int16_t y, const char* label, float value,
                     float fullScale, uint16_t color);

    void runAction(Action action);

    View    view_        = View::Axes;
    uint8_t actionIndex_ = 0;
    bool    confirmClear_ = false;
    bool    confirmSelected_ = false;
    uint32_t lastPaintMs_ = 0;
};

}  // namespace ui
}  // namespace ts
