#include "ui/TrackListScreen.h"

#include <Arduino.h>

#include <cstdio>

#include "Config.h"
#include "display/Fonts.h"
#include "display/Theme.h"
#include "display/Widgets.h"
#include "storage/StorageManager.h"
#include "ui/ScreenManager.h"
#include "utils/TimeUtils.h"

namespace ts {
namespace ui {
namespace {

using display::layout::BODY_Y;
using display::layout::SCREEN_H;
using display::layout::SCREEN_W;

constexpr int16_t ROW_H = 16;

/// Filled in when the user opens a track, read by TrackDetailScreen.
storage::TrackInfo g_selectedTrack;

}  // namespace

storage::TrackInfo* TrackListScreen::selectedTrack() {
    return &g_selectedTrack;
}

uint16_t TrackListScreen::accentColor() const {
    return display::theme().success;
}

void TrackListScreen::onEnter(void* arg) {
    (void)arg;
    reload();
    markDirty();
}

void TrackListScreen::reload() {
    count_ = storage::TrackStorage::instance().listTracks(tracks_,
                                                          config::TRACK_MAX_TRACKS);
    loadFailed_ = !storage::StorageManager::instance().isMounted();

    if (selected_ >= count_) {
        selected_ = (count_ > 0) ? static_cast<uint8_t>(count_ - 1) : 0;
    }
    if (selected_ < firstVisible_) {
        firstVisible_ = selected_;
    } else if (count_ > VISIBLE_ROWS && selected_ >= firstVisible_ + VISIBLE_ROWS) {
        firstVisible_ = static_cast<uint8_t>(selected_ - VISIBLE_ROWS + 1);
    }
    if (count_ <= VISIBLE_ROWS) {
        firstVisible_ = 0;
    }
}

bool TrackListScreen::handleInput(const input::InputEvent& event) {
    if (!input::isActionable(event.type)) {
        return false;
    }
    if (count_ == 0) {
        return false;   // nothing to navigate; LEFT falls through to go back
    }

    switch (event.button) {
        case input::Button::Up:
            selected_ = static_cast<uint8_t>((selected_ + count_ - 1) % count_);
            break;
        case input::Button::Down:
            selected_ = static_cast<uint8_t>((selected_ + 1) % count_);
            break;
        case input::Button::Ok:
        case input::Button::Right:
            g_selectedTrack = tracks_[selected_];
            ScreenManager::instance().push(ScreenId::TrackDetail, &g_selectedTrack);
            return true;
        default:
            return false;
    }

    if (selected_ < firstVisible_) {
        firstVisible_ = selected_;
    } else if (selected_ >= firstVisible_ + VISIBLE_ROWS) {
        firstVisible_ = static_cast<uint8_t>(selected_ - VISIBLE_ROWS + 1);
    }
    markDirty();
    return true;
}

void TrackListScreen::draw(LGFX_Sprite& g) {
    const display::Palette& p = display::theme();
    display::widgets::drawTitle(g, title(), accentColor());

    if (loadFailed_) {
        display::widgets::drawEmptyState(g, BODY_Y, SCREEN_H - BODY_Y,
                                         "Memoria non", "disponibile");
        return;
    }
    if (count_ == 0) {
        display::widgets::drawEmptyState(g, BODY_Y, SCREEN_H - BODY_Y - 14,
                                         "Nessun percorso", "salvato");
        display::widgets::drawCenteredTiny(g, SCREEN_H - 12, "registrane uno",
                                           p.textDisabled);
        return;
    }

    char secondary[10];
    char nameBuf[20];

    for (uint8_t slot = 0; slot < VISIBLE_ROWS; ++slot) {
        const uint8_t index = static_cast<uint8_t>(firstVisible_ + slot);
        if (index >= count_) {
            break;
        }
        const int16_t y = static_cast<int16_t>(BODY_Y + 1 + slot * ROW_H);
        if (y + ROW_H > SCREEN_H - 12) {
            break;
        }

        const storage::TrackInfo& t = tracks_[index];

        if (t.distanceM >= 1000.0f) {
            std::snprintf(secondary, sizeof(secondary), "%.1fk",
                          static_cast<double>(t.distanceM) / 1000.0);
        } else {
            std::snprintf(secondary, sizeof(secondary), "%.0fm",
                          static_cast<double>(t.distanceM));
        }

        // A recovered track is marked, so the user knows that recording ended
        // in a power loss rather than a clean stop.
        if (t.status == storage::TrackStatus::Recovered) {
            std::snprintf(nameBuf, sizeof(nameBuf), "! %s", t.name);
        } else {
            std::snprintf(nameBuf, sizeof(nameBuf), "%s", t.name);
        }

        display::widgets::drawListRow(g, y, ROW_H - 1, nameBuf, secondary,
                                      index == selected_, accentColor());
    }

    display::widgets::drawScrollbar(g, SCREEN_W - display::layout::SCROLLBAR_W - 1,
                                    BODY_Y + 1, SCREEN_H - BODY_Y - 14, count_,
                                    VISIBLE_ROWS, firstVisible_);

    // Footer: date of the highlighted track plus the total count.
    char footer[26];
    char date[14];
    const storage::TrackInfo& sel = tracks_[selected_];
    timeutil::formatShortLocal(date, sizeof(date),
                               static_cast<time_t>(sel.startUtc));
    std::snprintf(footer, sizeof(footer), "%s  %u/%u", date,
                  static_cast<unsigned>(selected_) + 1U,
                  static_cast<unsigned>(count_));
    display::widgets::drawCenteredTiny(g, SCREEN_H - 10, footer, p.textSecondary);
}

}  // namespace ui
}  // namespace ts
