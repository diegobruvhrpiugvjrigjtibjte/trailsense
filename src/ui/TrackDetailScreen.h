/**
 * @file TrackDetailScreen.h
 * @brief Statistics, preview map and actions for one stored track.
 *
 * Two views, toggled with RIGHT:
 *   Info    - a thumbnail of the whole route plus every stored statistic
 *   Actions - follow forwards, follow in reverse, rename, duplicate, verify,
 *             delete
 *
 * Deleting always goes through a confirmation dialog, and the confirm button
 * is red. Nothing here can destroy data on a single press.
 *
 * The preview map is built from a strided read: at most PREVIEW_POINTS samples
 * spread across the whole track, which is all an 74x60 pixel thumbnail can
 * resolve and a fraction of the I/O of reading every point.
 */

#pragma once

#include <cstdint>

#include "navigation/NavigationMath.h"
#include "navigation/TrackProjection.h"
#include "storage/TrackStorage.h"
#include "ui/Screen.h"

namespace ts {
namespace ui {

class TrackDetailScreen : public Screen {
public:
    ScreenId    id() const override { return ScreenId::TrackDetail; }
    const char* title() const override { return "DETTAGLI"; }

    /// @param arg Pointer to the storage::TrackInfo to display. Must remain
    ///        valid until onExit; TrackListScreen owns a static instance.
    void onEnter(void* arg) override;
    bool handleInput(const input::InputEvent& event) override;
    void draw(LGFX_Sprite& g) override;

    uint16_t accentColor() const override;

private:
    enum class View : uint8_t { Info = 0, Actions };

    enum class Action : uint8_t {
        FollowReverse = 0,
        FollowForward,
        Rename,
        Duplicate,
        Verify,
        Delete,
        Count,
    };

    static constexpr uint16_t PREVIEW_POINTS = 100;
    static constexpr uint8_t  VISIBLE_ACTIONS = 6;

    static void onRenameEntered(void* context, const char* text, bool accepted);

    void loadPreview();
    void runAction(Action action);
    void drawInfo(LGFX_Sprite& g);
    void drawActions(LGFX_Sprite& g);

    storage::TrackInfo info_{};
    bool               haveInfo_ = false;

    nav::Vec2            preview_[PREVIEW_POINTS];
    uint16_t             previewCount_ = 0;
    nav::LocalProjection projection_;
    nav::TrackProjection mapView_;

    View    view_           = View::Info;
    uint8_t actionIndex_    = 0;
    bool    confirmDelete_  = false;
    bool    confirmSelected_ = false;
    char    verifyResult_[24] = {0};
};

}  // namespace ui
}  // namespace ts
