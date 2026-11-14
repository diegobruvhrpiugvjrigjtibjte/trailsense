/**
 * @file NavigationScreen.h
 * @brief Track-back guidance: map, direction arrow and the numbers that matter.
 *
 * ---------------------------------------------------------------------------
 *  THE ARROW IS CONDITIONAL, AND THAT IS THE POINT
 * ---------------------------------------------------------------------------
 *  A "turn that way" arrow requires knowing which way the user is facing. This
 *  device only knows that while they are moving (see SensorFusion). So:
 *
 *    heading reliable   -> a solid arrow showing the relative bearing, which
 *                          is what to physically turn towards;
 *    heading unreliable -> NO arrow. Instead the absolute bearing and its
 *                          cardinal name are shown, with an instruction to
 *                          walk a few metres. An arrow drawn from an unknown
 *                          heading would point somewhere confidently wrong,
 *                          which in a wood at dusk is worse than no arrow.
 *
 * ---------------------------------------------------------------------------
 *  MAP ORIENTATION
 * ---------------------------------------------------------------------------
 *  Course-up is the factory default (Settings::mapOrientation) and North-up
 *  is always available as the fallback: course-up reverts to it automatically
 *  - with a visible label - the moment the heading cannot be trusted. The
 *  rotation is fed through SensorFusion::updateDisplayHeading, so it is
 *  dead-banded and rate limited and the map never twitches.
 *
 * ---------------------------------------------------------------------------
 *  FOLLOW VS OVERVIEW
 * ---------------------------------------------------------------------------
 *  Day to day the map follows the walker at a constant zoom (see
 *  RETURN_MAP_SCALE_PX_PER_M in the .cpp), like a turn-by-turn app: the arrow
 *  and the distance/bearing readout, not the on-screen shape, are what guide
 *  you when the target is further than the screen can show. OK (short press,
 *  only while a track is active) toggles a one-off overview that re-fits the
 *  whole route so far plus the current position, then keeps refitting as long
 *  as the mode stays on. It exists because the 5 physical buttons on this
 *  board have no room for a dedicated "zoom out" key.
 */

#pragma once

#include <cstdint>

#include "navigation/NavigationTypes.h"
#include "navigation/TrackProjection.h"
#include "ui/Screen.h"

namespace ts {
namespace ui {

class NavigationScreen : public Screen {
public:
    ScreenId    id() const override { return ScreenId::Navigation; }
    const char* title() const override;

    void onEnter(void* arg) override;
    bool handleInput(const input::InputEvent& event) override;
    void update(uint32_t nowMs, float dtSeconds) override;
    void draw(LGFX_Sprite& g) override;

    uint16_t accentColor() const override;
    uint32_t tickIntervalMs() const override { return 200; }

private:
    enum class View : uint8_t { Map = 0, Data, Count };

    void drawMap(LGFX_Sprite& g);
    void drawData(LGFX_Sprite& g);
    void drawArrowPanel(LGFX_Sprite& g, int16_t y, int16_t h);
    void drawNoTrack(LGFX_Sprite& g);

    nav::TrackProjection mapView_;
    View                 view_ = View::Map;

    /// User-selected orientation. Falls back to north-up automatically when
    /// the heading cannot be trusted.
    nav::MapOrientation orientation_ = nav::MapOrientation::NorthUp;
    bool                orientationDowngraded_ = false;

    /// OK (short press) toggle: false = follow at constant zoom, true =
    /// overview fitted to the whole route. Always starts false on entry.
    bool     overviewMode_     = false;

    bool     confirmStop_     = false;
    bool     confirmSelected_ = false;
    uint32_t lastPaintMs_     = 0;
};

}  // namespace ui
}  // namespace ts
