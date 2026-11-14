/**
 * @file TrackListScreen.h
 * @brief Browse the tracks stored on the device.
 *
 * Shows the name, distance and date of every .tsk file, newest first. Selecting
 * one opens TrackDetailScreen, which is where the statistics, the preview map
 * and the destructive actions live - keeping them off the list means a
 * mis-press here can never delete anything.
 *
 * The list is read from flash on entry, not cached across sessions, so it is
 * always the truth about what is actually on the device.
 */

#pragma once

#include <cstdint>

#include "Config.h"
#include "storage/TrackStorage.h"
#include "ui/Screen.h"

namespace ts {
namespace ui {

class TrackListScreen : public Screen {
public:
    ScreenId    id() const override { return ScreenId::TrackList; }
    const char* title() const override { return "PERCORSI"; }

    void onEnter(void* arg) override;
    bool handleInput(const input::InputEvent& event) override;
    void draw(LGFX_Sprite& g) override;

    uint16_t accentColor() const override;

    /// Track selected when this screen last handed off to the detail view.
    /// TrackDetailScreen reads it through its onEnter argument.
    static storage::TrackInfo* selectedTrack();

private:
    static constexpr uint8_t VISIBLE_ROWS = 7;

    void reload();

    storage::TrackInfo tracks_[config::TRACK_MAX_TRACKS];
    uint8_t            count_        = 0;
    uint8_t            selected_     = 0;
    uint8_t            firstVisible_ = 0;
    bool               loadFailed_   = false;
};

}  // namespace ui
}  // namespace ts
