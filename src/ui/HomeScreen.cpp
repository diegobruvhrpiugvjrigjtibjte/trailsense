#include "ui/HomeScreen.h"

#include <cstdio>

#include "core/SystemState.h"
#include "display/Fonts.h"
#include "display/Icons.h"
#include "display/Theme.h"
#include "display/Widgets.h"
#include "storage/SettingsStorage.h"
#include "ui/ScreenManager.h"
#include "utils/TimeUtils.h"

namespace ts {
namespace ui {
namespace {

using display::layout::SCREEN_H;
using display::layout::SCREEN_W;
using display::layout::STATUS_H;

struct MenuEntry {
    ScreenId    target;
    uint8_t     iconIndex;
    const char* name;
    uint8_t     paletteSlot;
};

/// The functions, in reading order through the app grid (index = row * 3 +
/// col, last row partly empty - see GRID_ROWS). The index into this table
/// is also the index passed to icons::cardIcon(), so the two stay in step
/// by construction.
const MenuEntry kEntries[13] = {
    {ScreenId::PressureExperiment, 0,  "Pressione",    0},
    {ScreenId::Temperature,        1,  "Ambiente",     1},
    {ScreenId::Gps,                2,  "Posizione",    2},
    {ScreenId::Sensors,            3,  "Sensori",      3},
    {ScreenId::TrackRecord,        4,  "Registra",     4},
    {ScreenId::TrackList,          5,  "Percorsi",     5},
    {ScreenId::Navigation,         6,  "Ritorno",      6},
    {ScreenId::Speed,              7,  "Velocita",     7},
    {ScreenId::WiFi,               8,  "Wi-Fi",        2},
    {ScreenId::Settings,           9,  "Impostaz.",    3},
    {ScreenId::Calibration,        10, "Calibrazione", 1},
    {ScreenId::Diagnostics,        11, "Diagnostica",  5},
    {ScreenId::Script,             12, "Script",       6},
};

}  // namespace

uint16_t HomeScreen::accentFor(uint8_t paletteSlot) const {
    const display::Palette& p = display::theme();
    switch (paletteSlot) {
        case 0:  return p.info;
        case 1:  return p.warning;
        case 2:  return p.accent;
        case 3:  return p.graphLine;
        case 4:  return p.danger;
        case 5:  return p.success;
        case 6:  return p.marker;
        case 7:  return p.track;
        default: return p.accent;
    }
}

uint32_t HomeScreen::tickIntervalMs() const {
    // Clock mode only ever changes once a minute (plus the occasional chip
    // temperature reading); Apps mode does not change on its own at all -
    // see update(). Polling faster would only burn cycles either way.
    return 500;
}

void HomeScreen::onEnter(void* arg) {
    (void)arg;
    // Always opens on the clock, phone-style, however it was reached -
    // booting, or LEFT/long-LEFT bringing you back from somewhere deeper.
    mode_ = Mode::Clock;
    markDirty();
}

// -----------------------------------------------------------------------------
// Input
// -----------------------------------------------------------------------------

bool HomeScreen::handleInput(const input::InputEvent& event) {
    if (!input::isActionable(event.type)) {
        return false;
    }
    return (mode_ == Mode::Clock) ? handleClockInput(event) : handleAppsInput(event);
}

bool HomeScreen::handleClockInput(const input::InputEvent& event) {
    if (event.button != input::Button::Down) {
        return false;
    }
    mode_ = Mode::Apps;
    markDirty();
    return true;
}

bool HomeScreen::handleAppsInput(const input::InputEvent& event) {
    const uint8_t row = static_cast<uint8_t>(selected_ / GRID_COLS);
    const uint8_t col = static_cast<uint8_t>(selected_ % GRID_COLS);

    switch (event.button) {
        case input::Button::Up:
            if (row == 0) {
                // Spatially: the clock sits "above" row 0, so running out of
                // grid upward goes back to it - no separate back button
                // needed, and nothing to remember to press instead.
                mode_ = Mode::Clock;
            } else {
                selected_ = static_cast<uint8_t>(selected_ - GRID_COLS);
            }
            break;

        case input::Button::Down: {
            const uint8_t candidate = static_cast<uint8_t>(selected_ + GRID_COLS);
            if (candidate >= ENTRY_COUNT) {
                // Either already on the last (possibly partial) row and
                // wrapping to the top, or moving down into a column the
                // last row does not have - either way, land somewhere
                // that exists rather than an empty cell.
                selected_ = (row == GRID_ROWS - 1) ? col
                                                   : static_cast<uint8_t>(ENTRY_COUNT - 1);
            } else {
                selected_ = candidate;
            }
            break;
        }

        case input::Button::Left: {
            const uint8_t candidate =
                static_cast<uint8_t>(row * GRID_COLS + (col + GRID_COLS - 1) % GRID_COLS);
            if (candidate < ENTRY_COUNT) {
                selected_ = candidate;
            }  // else: no icon there (partial last row) - stay put
            break;
        }

        case input::Button::Right: {
            const uint8_t candidate = static_cast<uint8_t>(row * GRID_COLS + (col + 1) % GRID_COLS);
            if (candidate < ENTRY_COUNT) {
                selected_ = candidate;
            }
            break;
        }

        case input::Button::Ok:
            // push() slides the new screen in - that slide is the "opens
            // with a small animation" a phone-style app grid needs, and it
            // already existed for every screen before this file changed at
            // all, so nothing new was built to get it here.
            ScreenManager::instance().push(kEntries[selected_].target);
            return true;

        default:
            return false;
    }
    markDirty();
    return true;
}

// -----------------------------------------------------------------------------
// Live values
// -----------------------------------------------------------------------------

uint32_t HomeScreen::computeValueHash() const {
    struct tm t {};
    uint32_t minutes = 0xFFFFFFFFU;  // distinct from any real hh*60+mm
    if (timeutil::localTime(t)) {
        minutes = static_cast<uint32_t>(t.tm_hour * 60 + t.tm_min);
    }

    const core::SystemHealth h = core::SystemState::instance().health();
    const uint32_t tempWhole =
        h.chipTemperatureValid ? static_cast<uint32_t>(h.chipTemperatureC) : 0xFFU;

    return minutes * 256U + (tempWhole & 0xFFU);
}

void HomeScreen::update(uint32_t nowMs, float dtSeconds) {
    (void)nowMs;
    (void)dtSeconds;
    if (mode_ != Mode::Clock) {
        return;  // Apps mode never changes on its own - see the header comment.
    }
    const uint32_t hash = computeValueHash();
    if (hash != lastValueHash_) {
        lastValueHash_ = hash;
        markDirty();
    }
}

// -----------------------------------------------------------------------------
// Drawing
// -----------------------------------------------------------------------------

void HomeScreen::drawClock(LGFX_Sprite& g) const {
    const display::Palette& p = display::theme();
    const auto& cfg = storage::SettingsStorage::instance().settings();
    const bool timeValid = timeutil::isValid();

    g.setTextDatum(lgfx::textdatum_t::middle_center);

    char clock[10];
    timeutil::formatClock(clock, sizeof(clock), cfg.use24h != 0, true);
    g.setFont(display::fonts::big());
    g.setTextColor(timeValid ? p.textPrimary : p.textDisabled);
    g.drawString(clock, SCREEN_W / 2, 58);

    char date[16];
    timeutil::formatDate(date, sizeof(date), static_cast<timeutil::DateFormat>(cfg.dateFormat),
                         true);
    g.setFont(display::fonts::tiny());
    g.setTextColor(p.textSecondary);
    g.drawString(date, SCREEN_W / 2, 84);

    const core::SystemHealth h = core::SystemState::instance().health();
    if (h.chipTemperatureValid) {
        // Explicitly labelled "chip": it is the die, not the air - see
        // BoardDiagnostics::readChipTemperature(). Same threshold and
        // wording as the Diagnostics hardware page, so the two never
        // disagree about what counts as worth a warning colour.
        char temp[16];
        std::snprintf(temp, sizeof(temp), "chip %.0f C", static_cast<double>(h.chipTemperatureC));
        g.setTextColor((h.chipTemperatureC >= 85.0f) ? p.warning : p.textDisabled);
        g.drawString(temp, SCREEN_W / 2, 100);
    }

    g.setTextColor(p.textDisabled);
    g.drawString("GIU per le app", SCREEN_W / 2, SCREEN_H - 10);
}

void HomeScreen::drawApps(LGFX_Sprite& g) const {
    const display::Palette& p = display::theme();

    // The selection's full name, shown once above the grid rather than
    // squeezed as truncated text into every 26 px-wide cell.
    char name[20];
    display::widgets::fitText(name, sizeof(name), kEntries[selected_].name,
                              display::widgets::tinyCharsFor(SCREEN_W - 6));
    g.setFont(display::fonts::tiny());
    g.setTextDatum(lgfx::textdatum_t::top_center);
    g.setTextColor(p.textPrimary);
    g.drawString(name, SCREEN_W / 2, STATUS_H + 4);

    constexpr int16_t GRID_TOP    = STATUS_H + 2 + 14;
    constexpr int16_t GRID_BOTTOM = SCREEN_H - 3;
    constexpr int16_t ROW_H       = (GRID_BOTTOM - GRID_TOP) / GRID_ROWS;

    for (uint8_t index = 0; index < ENTRY_COUNT; ++index) {
        const uint8_t row = static_cast<uint8_t>(index / GRID_COLS);
        const uint8_t col = static_cast<uint8_t>(index % GRID_COLS);
        const int16_t cellX0 = static_cast<int16_t>(col * SCREEN_W / GRID_COLS);
        const int16_t cellX1 = static_cast<int16_t>((col + 1) * SCREEN_W / GRID_COLS);
        const int16_t cellY0 = static_cast<int16_t>(GRID_TOP + row * ROW_H);
        const bool isSelected = (index == selected_);
        const uint16_t accent = accentFor(kEntries[index].paletteSlot);

        if (isSelected) {
            g.fillRoundRect(cellX0 + 2, cellY0 + 1, cellX1 - cellX0 - 4, ROW_H - 2, 3,
                            p.surfaceAlt);
            g.drawRoundRect(cellX0 + 2, cellY0 + 1, cellX1 - cellX0 - 4, ROW_H - 2, 3, accent);
        }

        const int16_t iconX = static_cast<int16_t>((cellX0 + cellX1) / 2 -
                                                    display::icons::CARD_SIZE / 2);
        const int16_t iconY = static_cast<int16_t>(cellY0 + (ROW_H - display::icons::CARD_SIZE) / 2);
        display::icons::cardIcon(g, kEntries[index].iconIndex, iconX, iconY,
                                 isSelected ? accent : p.textSecondary);
    }
}

void HomeScreen::draw(LGFX_Sprite& g) {
    if (mode_ == Mode::Clock) {
        drawClock(g);
    } else {
        drawApps(g);
    }
}

}  // namespace ui
}  // namespace ts
