#include "ui/TrackDetailScreen.h"

#include <Arduino.h>

#include <cstdio>
#include <cstring>

#include "Config.h"
#include "display/Fonts.h"
#include "display/Theme.h"
#include "display/Widgets.h"
#include "navigation/TrackNavigator.h"
#include "navigation/TrackRecorder.h"
#include "storage/StorageManager.h"
#include "ui/KeyboardScreen.h"
#include "ui/ScreenManager.h"
#include "utils/TimeUtils.h"

namespace ts {
namespace ui {
namespace {

using display::layout::BODY_Y;
using display::layout::SCREEN_H;
using display::layout::SCREEN_W;

constexpr int16_t ROW_H     = 9;
constexpr int16_t PREVIEW_H = 52;
constexpr int16_t ACTION_H  = 15;

const char* actionLabel(uint8_t index) {
    switch (index) {
        case 0:  return "Segui al contrario";
        case 1:  return "Segui in avanti";
        case 2:  return "Rinomina";
        case 3:  return "Duplica";
        case 4:  return "Verifica integrita";
        case 5:  return "Elimina";
        default: return "-";
    }
}

}  // namespace

uint16_t TrackDetailScreen::accentColor() const {
    return display::theme().success;
}

void TrackDetailScreen::onEnter(void* arg) {
    if (arg != nullptr) {
        info_     = *static_cast<storage::TrackInfo*>(arg);
        haveInfo_ = info_.valid;
    }
    // Re-read from flash: the name or point count may have changed since the
    // list was built, for example after a rename.
    if (haveInfo_) {
        storage::TrackInfo fresh;
        if (storage::TrackStorage::instance().findTrack(info_.id, fresh)) {
            info_ = fresh;
        }
    }

    nav::Viewport vp;
    vp.x = 3;
    vp.y = BODY_Y + 1;
    vp.w = SCREEN_W - 6;
    vp.h = PREVIEW_H;
    vp.padding = 3;
    mapView_.setViewport(vp);
    mapView_.setRotation(0.0f);   // preview is always north-up

    view_          = View::Info;
    actionIndex_   = 0;
    confirmDelete_ = false;
    verifyResult_[0] = '\0';

    loadPreview();
    markDirty();
}

void TrackDetailScreen::loadPreview() {
    previewCount_ = 0;
    projection_.reset();

    if (!haveInfo_ || info_.pointCount == 0) {
        return;
    }

    storage::TrackPointRecord records[PREVIEW_POINTS];
    const uint32_t read = storage::TrackStorage::instance().readPointsStrided(
        info_.path, records, PREVIEW_POINTS, info_.pointCount);

    for (uint32_t i = 0; i < read && previewCount_ < PREVIEW_POINTS; ++i) {
        storage::TrackPoint p;
        storage::decodeTrackPoint(records[i], p);
        if (!nav::isValidCoordinate(p.latitude, p.longitude)) {
            continue;
        }
        if (!projection_.hasReference()) {
            projection_.setReference(p.latitude, p.longitude);
        }
        preview_[previewCount_++] = projection_.project(p.latitude, p.longitude);
    }

    if (previewCount_ > 1) {
        mapView_.fitPoints(preview_, previewCount_);
    }
}

// -----------------------------------------------------------------------------
// Actions
// -----------------------------------------------------------------------------

void TrackDetailScreen::onRenameEntered(void* context, const char* text,
                                        bool accepted) {
    auto* self = static_cast<TrackDetailScreen*>(context);
    if (self == nullptr || !accepted || text == nullptr || text[0] == '\0') {
        return;
    }
    if (storage::TrackStorage::instance().renameTrack(self->info_.id, text)) {
        // Re-read so the screen shows the truncated-and-stored name rather
        // than what the user typed, which may have been longer.
        storage::TrackInfo fresh;
        if (storage::TrackStorage::instance().findTrack(self->info_.id, fresh)) {
            self->info_ = fresh;
        }
        ScreenManager::instance().showToast("Rinominato", display::theme().success);
    } else {
        ScreenManager::instance().showToast("Rinomina fallita",
                                            display::theme().danger, 3000);
    }
    self->markDirty();
}

void TrackDetailScreen::runAction(Action action) {
    auto& screens = ScreenManager::instance();
    const display::Palette& p = display::theme();

    // Deleting, renaming or duplicating the exact file a recording is still
    // appending to (or CRC-verifying it mid-write, which would just report a
    // false "File danneggiato") is the on-screen equivalent of the format-
    // while-recording hazard fixed alongside this one - the recording keeps
    // writing to this path for its whole session regardless of what else
    // happens to the file, so nothing here would otherwise notice the ground
    // shifting under it. Following it (Action::Follow*, which never touches
    // the file's bytes) stays allowed - NavigationScreen already handles
    // "also recording" explicitly when guidance is stopped.
    const bool targetsActiveRecording =
        nav::TrackRecorder::instance().isActive() &&
        nav::TrackRecorder::instance().status().trackId == info_.id;
    if (targetsActiveRecording &&
        (action == Action::Delete || action == Action::Rename ||
         action == Action::Duplicate || action == Action::Verify)) {
        screens.showToast("Percorso in registrazione", p.danger, 2500);
        return;
    }

    switch (action) {
        case Action::FollowReverse:
        case Action::FollowForward: {
            const nav::TrackDirection direction =
                (action == Action::FollowReverse) ? nav::TrackDirection::Reverse
                                                  : nav::TrackDirection::Forward;
            if (nav::TrackNavigator::instance().requestLoad(info_.id, direction)) {
                screens.push(ScreenId::Navigation);
            } else {
                const nav::NavigationStatus st =
                    nav::TrackNavigator::instance().status();
                screens.showToast(
                    (st.message[0] != '\0') ? st.message : "Caricamento fallito",
                    p.danger, 3000);
            }
            break;
        }

        case Action::Rename: {
            KeyboardRequest request;
            request.title     = "RINOMINA";
            request.initial   = info_.name;
            request.maxLength = storage::TRACK_NAME_MAX_CHARS;
            request.callback  = &TrackDetailScreen::onRenameEntered;
            request.context   = this;
            KeyboardScreen::configure(request);
            screens.push(ScreenId::Keyboard);
            break;
        }

        case Action::Duplicate: {
            // Shorten the base name, then append the suffix by hand. Letting
            // snprintf truncate would silently drop the " c" that makes the
            // copy distinguishable from the original - exactly the part that
            // must survive.
            char newName[storage::TRACK_NAME_CAPACITY];
            display::widgets::fitText(newName, sizeof(newName), info_.name,
                                      storage::TRACK_NAME_MAX_CHARS - 2);
            const size_t baseLen = std::strlen(newName);
            if (baseLen + 2 < sizeof(newName)) {
                newName[baseLen]     = ' ';
                newName[baseLen + 1] = 'c';
                newName[baseLen + 2] = '\0';
            }
            uint32_t newId = 0;
            if (storage::TrackStorage::instance().duplicateTrack(info_.id, newName,
                                                                 newId)) {
                screens.showToast("Duplicato", p.success);
            } else {
                screens.showToast("Duplicazione fallita", p.danger, 3000);
            }
            break;
        }

        case Action::Verify: {
            const bool ok = storage::TrackStorage::instance().verifyTrack(info_.path);
            std::snprintf(verifyResult_, sizeof(verifyResult_), "%s",
                          ok ? "Integrita OK" : "File danneggiato");
            screens.showToast(verifyResult_, ok ? p.success : p.danger, 3000);
            break;
        }

        case Action::Delete:
            confirmDelete_   = true;
            confirmSelected_ = false;   // default to Cancel on a destructive action
            break;

        default:
            break;
    }
    markDirty();
}

// -----------------------------------------------------------------------------
// Input
// -----------------------------------------------------------------------------

bool TrackDetailScreen::handleInput(const input::InputEvent& event) {
    if (!input::isActionable(event.type)) {
        return false;
    }

    if (confirmDelete_) {
        switch (event.button) {
            case input::Button::Up:
            case input::Button::Down:
                confirmSelected_ = !confirmSelected_;
                break;
            case input::Button::Ok:
                if (confirmSelected_) {
                    if (storage::TrackStorage::instance().deleteTrack(info_.id)) {
                        ScreenManager::instance().showToast("Percorso eliminato",
                                                            display::theme().warning);
                        confirmDelete_ = false;
                        ScreenManager::instance().pop();
                        return true;
                    }
                    ScreenManager::instance().showToast("Eliminazione fallita",
                                                        display::theme().danger, 3000);
                }
                confirmDelete_ = false;
                break;
            case input::Button::Left:
                confirmDelete_ = false;
                break;
            default:
                break;
        }
        markDirty();
        return true;
    }

    switch (event.button) {
        case input::Button::Right:
            view_ = (view_ == View::Info) ? View::Actions : View::Info;
            markDirty();
            return true;

        case input::Button::Up:
            if (view_ == View::Actions) {
                actionIndex_ = static_cast<uint8_t>(
                    (actionIndex_ + static_cast<uint8_t>(Action::Count) - 1) %
                    static_cast<uint8_t>(Action::Count));
                markDirty();
                return true;
            }
            return false;

        case input::Button::Down:
            if (view_ == View::Actions) {
                actionIndex_ = static_cast<uint8_t>(
                    (actionIndex_ + 1) % static_cast<uint8_t>(Action::Count));
                markDirty();
                return true;
            }
            return false;

        case input::Button::Ok:
            if (view_ == View::Info) {
                view_ = View::Actions;
            } else {
                runAction(static_cast<Action>(actionIndex_));
            }
            markDirty();
            return true;

        default:
            return false;
    }
}

// -----------------------------------------------------------------------------
// Drawing
// -----------------------------------------------------------------------------

void TrackDetailScreen::drawInfo(LGFX_Sprite& g) {
    const display::Palette& p = display::theme();
    const nav::Viewport& vp = mapView_.viewport();

    // --- Preview map ---------------------------------------------------------
    g.drawRect(vp.x, vp.y, vp.w, vp.h, p.graphGrid);
    if (previewCount_ < 2) {
        display::widgets::drawEmptyState(g, vp.y, vp.h, "Nessun tracciato", nullptr);
    } else {
        for (uint16_t i = 1; i < previewCount_; ++i) {
            nav::ScreenPoint a = mapView_.toScreen(preview_[i - 1]);
            nav::ScreenPoint b = mapView_.toScreen(preview_[i]);
            if (mapView_.clipLine(a, b)) {
                g.drawLine(a.x, a.y, b.x, b.y, p.track);
            }
        }
        const nav::ScreenPoint start = mapView_.toScreen(preview_[0]);
        const nav::ScreenPoint end   = mapView_.toScreen(preview_[previewCount_ - 1]);
        if (mapView_.isVisible(start, 2)) {
            g.fillCircle(start.x, start.y, 2, p.success);
        }
        if (mapView_.isVisible(end, 2)) {
            g.fillCircle(end.x, end.y, 2, p.danger);
        }
    }

    // --- Statistics ----------------------------------------------------------
    int16_t y = static_cast<int16_t>(vp.y + vp.h + 3);
    char buf[20];

    char nameBuf[20];
    display::widgets::fitText(nameBuf, sizeof(nameBuf), info_.name, 13);
    display::widgets::drawCenteredTiny(g, y, nameBuf, p.textPrimary);
    y += ROW_H + 1;

    if (info_.distanceM >= 1000.0f) {
        std::snprintf(buf, sizeof(buf), "%.2f km",
                      static_cast<double>(info_.distanceM) / 1000.0);
    } else {
        std::snprintf(buf, sizeof(buf), "%.0f m", static_cast<double>(info_.distanceM));
    }
    display::widgets::drawKeyValue(g, y, "Distanza", buf);
    y += ROW_H;

    char duration[12];
    timeutil::formatDurationClock(duration, sizeof(duration), info_.durationSec);
    display::widgets::drawKeyValue(g, y, "Durata", duration);
    y += ROW_H;

    std::snprintf(buf, sizeof(buf), "%lu", static_cast<unsigned long>(info_.pointCount));
    display::widgets::drawKeyValue(g, y, "Punti", buf);
    y += ROW_H;

    std::snprintf(buf, sizeof(buf), "%.0f/%.0f", static_cast<double>(info_.altMinM),
                  static_cast<double>(info_.altMaxM));
    display::widgets::drawKeyValue(g, y, "Quota", buf);
    y += ROW_H;

    std::snprintf(buf, sizeof(buf), "%.1f/%.1f", static_cast<double>(info_.speedAvgMs) * 3.6,
                  static_cast<double>(info_.speedMaxMs) * 3.6);
    display::widgets::drawKeyValue(g, y, "V med/max", buf);
    y += ROW_H;

    timeutil::formatShortLocal(buf, sizeof(buf), static_cast<time_t>(info_.startUtc));
    display::widgets::drawKeyValue(g, y, "Data", buf);
    y += ROW_H;

    const char* statusText = "completo";
    uint16_t statusColor = p.success;
    if (info_.status == storage::TrackStatus::Recovered) {
        statusText  = "recuperato";
        statusColor = p.warning;
    } else if (info_.status == storage::TrackStatus::Incomplete) {
        statusText  = "incompleto";
        statusColor = p.danger;
    }
    display::widgets::drawKeyValueColored(g, y, "Stato", statusText, statusColor);
    y += ROW_H;

    std::snprintf(buf, sizeof(buf), "%lu B", static_cast<unsigned long>(info_.fileSize));
    display::widgets::drawKeyValue(g, y, "File", buf);

    display::widgets::drawCenteredTiny(g, SCREEN_H - 10, "DESTRA per le azioni",
                                       p.textDisabled);
}

void TrackDetailScreen::drawActions(LGFX_Sprite& g) {
    const display::Palette& p = display::theme();

    int16_t y = BODY_Y + 3;
    for (uint8_t i = 0; i < static_cast<uint8_t>(Action::Count); ++i) {
        const bool selected = (i == actionIndex_);
        const bool destructive = (i == static_cast<uint8_t>(Action::Delete));
        display::widgets::drawListRow(g, y, ACTION_H - 1, actionLabel(i), nullptr,
                                      selected,
                                      destructive ? p.danger : accentColor());
        y += ACTION_H;
    }

    if (verifyResult_[0] != '\0') {
        display::widgets::drawCenteredTiny(g, SCREEN_H - 20, verifyResult_,
                                           p.textSecondary);
    }
    display::widgets::drawCenteredTiny(g, SCREEN_H - 10, "OK per eseguire",
                                       p.textDisabled);
}

void TrackDetailScreen::draw(LGFX_Sprite& g) {
    display::widgets::drawTitle(g, title(), accentColor());

    if (!haveInfo_) {
        display::widgets::drawEmptyState(g, BODY_Y, SCREEN_H - BODY_Y,
                                         "Percorso non", "disponibile");
        return;
    }

    if (view_ == View::Info) {
        drawInfo(g);
    } else {
        drawActions(g);
    }

    if (confirmDelete_) {
        char line[24];
        display::widgets::fitText(line, sizeof(line), info_.name, 13);
        display::widgets::drawConfirmDialog(g, "ELIMINARE?", line,
                                            "non recuperabile", "ELIMINA", "ANNULLA",
                                            confirmSelected_, true);
    }
}

}  // namespace ui
}  // namespace ts
