/**
 * @file TrackRecorderScreen.h
 * @brief Start, monitor and stop a track recording, with a live map.
 *
 * ---------------------------------------------------------------------------
 *  WHY THIS SCREEN KEEPS ITS OWN COPY OF THE TRACK
 * ---------------------------------------------------------------------------
 *  TrackRecorder streams points to flash and keeps only a small write buffer;
 *  it deliberately does not hold the whole track in RAM. But the map has to
 *  draw the shape of the walk so far, so this screen accumulates its own ring
 *  of projected positions as fixes arrive.
 *
 *  That ring is a display artefact and nothing else: it is capped, it is
 *  thinned, and it is thrown away when the screen is left. The file on flash
 *  always holds every recorded point at full resolution.
 *
 * ---------------------------------------------------------------------------
 *  CONTROLS
 * ---------------------------------------------------------------------------
 *      OK          start / pause / resume
 *      OK long     stop and save (asks for confirmation)
 *      RIGHT       mark a waypoint while recording
 *      UP/DOWN     switch between the map view and the statistics view
 *      LEFT        back (refused while recording, to avoid losing the screen
 *                  by accident - stop it first)
 */

#pragma once

#include <cstddef>
#include <cstdint>

#include "navigation/NavigationMath.h"
#include "navigation/TrackProjection.h"
#include "ui/Screen.h"

namespace ts {
namespace ui {

class TrackRecorderScreen : public Screen {
public:
    ScreenId    id() const override { return ScreenId::TrackRecord; }
    const char* title() const override;

    void onEnter(void* arg) override;
    void onExit() override;
    bool handleInput(const input::InputEvent& event) override;
    void update(uint32_t nowMs, float dtSeconds) override;
    void draw(LGFX_Sprite& g) override;

    uint16_t accentColor() const override;
    uint32_t tickIntervalMs() const override { return 250; }

private:
    enum class View : uint8_t { Map = 0, Stats, Count };

    /// Modal states this screen can be in.
    enum class Modal : uint8_t { None = 0, ConfirmStop, ConfirmCancel };

    /// Positions kept for the live map. 200 points at the display's ~1 point
    /// per 3 m gives roughly 600 m of visible history before thinning.
    static constexpr uint16_t TRACE_CAPACITY = 200;

    static void onNameEntered(void* context, const char* text, bool accepted);
    void        startNaming();
    void        beginRecording(const char* name);

    void appendTrace(double latitude, double longitude);
    void resetTrace();
    void drawMap(LGFX_Sprite& g);
    void drawStats(LGFX_Sprite& g);

    View  view_  = View::Map;
    Modal modal_ = Modal::None;
    bool  modalConfirmSelected_ = false;

    nav::Vec2            trace_[TRACE_CAPACITY];
    uint16_t             traceCount_ = 0;
    nav::LocalProjection projection_;
    nav::TrackProjection mapView_;

    uint32_t lastFixMs_         = 0;
    uint32_t lastPointCount_    = 0;
    uint32_t lastSecondPainted_ = 0;
    char     pendingName_[32] = {0};
};

}  // namespace ui
}  // namespace ts
