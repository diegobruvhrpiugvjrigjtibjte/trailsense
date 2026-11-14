/**
 * @file SpeedScreen.h
 * @brief Speedometer with trip statistics.
 *
 * The headline is the instantaneous speed in km/h. Average, maximum, distance
 * and elapsed time accumulate for the session and are reset with a long OK.
 *
 * Speed comes from the GPS Doppler solution, not from differentiating
 * position, which is why it stays usable at walking pace. It is still only as
 * good as the fix, so the GPS quality is shown alongside rather than left for
 * the user to guess at.
 *
 * RIGHT (long press) toggles a phone-visible speedometer: the device becomes
 * a WiFi hotspot serving a page that mirrors this reading. See
 * web/LocalWebServer.h. Switched off again on leaving this screen, the same
 * as the trip statistics are not: unlike those, a live radio has a real
 * battery cost, so it never outlives the screen that turned it on.
 */

#pragma once

#include <cstdint>

#include "ui/Screen.h"

namespace ts {
namespace ui {

class SpeedScreen : public Screen {
public:
    ScreenId    id() const override { return ScreenId::Speed; }
    const char* title() const override { return "VELOCITA"; }

    void onEnter(void* arg) override;
    void onExit() override;
    bool handleInput(const input::InputEvent& event) override;
    void update(uint32_t nowMs, float dtSeconds) override;
    void draw(LGFX_Sprite& g) override;

    uint16_t accentColor() const override;
    /// The one screen that genuinely benefits from a fast tick.
    uint32_t tickIntervalMs() const override { return 200; }

private:
    void resetTrip();
    void toggleWebSpeedometer();

    bool     tripActive_   = false;
    /// Distinguishes "never started" (onEnter() should reset) from "started,
    /// currently paused" (onEnter() must not reset just because tripActive_
    /// happens to be false too) - see onEnter().
    bool     everStarted_  = false;
    uint32_t tripStartMs_  = 0;
    uint32_t lastUpdateMs_ = 0;

    double   distanceM_  = 0.0;
    double   speedSum_   = 0.0;
    uint32_t speedCount_ = 0;
    float    speedMaxMs_ = 0.0f;

    double lastLat_ = 0.0;
    double lastLon_ = 0.0;
    bool   havePrevious_ = false;

    /// Displayed speed, low-passed so the big digits do not flicker between
    /// two values on every fix.
    float displaySpeedMs_ = 0.0f;
    uint32_t lastFixMs_ = 0;
};

}  // namespace ui
}  // namespace ts
