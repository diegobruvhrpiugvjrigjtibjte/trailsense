#include "ui/GPSScreen.h"

#include <Arduino.h>

#include <cmath>
#include <cstdio>

#include "Config.h"
#include "core/SystemState.h"
#include "display/Fonts.h"
#include "display/Theme.h"
#include "display/Widgets.h"
#include "navigation/NavigationMath.h"
#include "storage/SettingsStorage.h"
#include "utils/MathUtils.h"
#include "utils/TimeUtils.h"

namespace ts {
namespace ui {
namespace {

using display::layout::BODY_Y;
using display::layout::SCREEN_H;
using display::layout::SCREEN_W;

constexpr int16_t ROW_H = 10;

}  // namespace

const char* GPSScreen::title() const {
    return (page_ == Page::Position) ? "POSIZIONE" : "QUALITA GPS";
}

uint16_t GPSScreen::accentColor() const {
    return display::theme().accent;
}

void GPSScreen::onEnter(void* arg) {
    (void)arg;
    markDirty();
}

bool GPSScreen::handleInput(const input::InputEvent& event) {
    if (!input::isActionable(event.type)) {
        return false;
    }
    switch (event.button) {
        case input::Button::Up:
        case input::Button::Down:
        case input::Button::Right:
            page_ = static_cast<Page>((static_cast<uint8_t>(page_) + 1) %
                                      static_cast<uint8_t>(Page::Count));
            markDirty();
            return true;
        default:
            return false;
    }
}

void GPSScreen::update(uint32_t nowMs, float dtSeconds) {
    (void)dtSeconds;
    const gps::GPSFix fix = core::SystemState::instance().gpsFix();

    // Repaint on a new fix, on a satellite count change, or once a second so
    // the fix age keeps counting up while searching.
    if (fix.timestampMs != lastFixMs_ || fix.satellites != lastSatellites_) {
        lastFixMs_      = fix.timestampMs;
        lastSatellites_ = fix.satellites;
        markDirty();
    } else if ((nowMs / 1000U) != ((nowMs - 500U) / 1000U)) {
        markDirty();
    }
}

// -----------------------------------------------------------------------------
// Page 1: position
// -----------------------------------------------------------------------------

void GPSScreen::drawPosition(LGFX_Sprite& g) {
    const display::Palette& p = display::theme();
    const gps::GPSFix fix = core::SystemState::instance().gpsFix();
    const gps::GPSFix raw = core::SystemState::instance().gpsFix();

    int16_t y = BODY_Y + 2;
    char buf[20];

    if (!fix.hasPosition) {
        display::widgets::drawEmptyState(g, BODY_Y, 60, "Nessuna posizione",
                                         gps::gpsStatusName(fix.status));
        y = BODY_Y + 62;
        std::snprintf(buf, sizeof(buf), "%u", fix.satellites);
        display::widgets::drawKeyValue(g, y, "Satelliti", buf);
        return;
    }

    // Coordinates get their own full-width rows: 11 characters of decimal
    // degrees will not share a line with a label at this width.
    g.setFont(display::fonts::tiny());
    g.setTextDatum(lgfx::textdatum_t::top_left);

    g.setTextColor(p.textSecondary);
    g.drawString("LAT", 3, y);
    g.setTextColor(fix.valid ? p.textPrimary : p.warning);
    std::snprintf(buf, sizeof(buf), "%.6f", fix.latitude);
    g.drawString(buf, 22, y);
    y += ROW_H;

    g.setTextColor(p.textSecondary);
    g.drawString("LON", 3, y);
    g.setTextColor(fix.valid ? p.textPrimary : p.warning);
    std::snprintf(buf, sizeof(buf), "%.6f", fix.longitude);
    g.drawString(buf, 22, y);
    y += ROW_H + 2;

    if (fix.hasAltitude) {
        std::snprintf(buf, sizeof(buf), "%.0f m", static_cast<double>(fix.altitudeM));
    } else {
        std::snprintf(buf, sizeof(buf), "--");
    }
    display::widgets::drawKeyValue(g, y, "Quota GPS", buf);
    y += ROW_H;

    std::snprintf(buf, sizeof(buf), "%.1f km/h", static_cast<double>(fix.speedMs) * 3.6);
    display::widgets::drawKeyValue(g, y, "Velocita", buf);
    y += ROW_H;

    std::snprintf(buf, sizeof(buf), "%.2f m/s", static_cast<double>(fix.speedMs));
    display::widgets::drawKeyValue(g, y, "", buf);
    y += ROW_H;

    // --- Direction ----------------------------------------------------------
    // The honest part. Course over ground only means anything while moving,
    // and there is no magnetometer to fall back on.
    if (fix.courseValid) {
        std::snprintf(buf, sizeof(buf), "%.0f deg", static_cast<double>(fix.courseDeg));
        display::widgets::drawKeyValueColored(g, y, "Direzione", buf, p.success);
        y += ROW_H;
        display::widgets::drawKeyValueColored(
            g, y, "", nav::cardinalItalian(fix.courseDeg), p.success);
        y += ROW_H;
    } else {
        display::widgets::drawKeyValueColored(g, y, "Direzione", "N/D", p.warning);
        y += ROW_H;
        g.setTextColor(p.textDisabled);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.setFont(display::fonts::tiny());
        g.drawString("muoviti per", 3, y);
        y += 8;
        g.drawString("qualche metro", 3, y);
        y += 10;
    }

    std::snprintf(buf, sizeof(buf), "%u", fix.satellites);
    display::widgets::drawKeyValueColored(
        g, y, "Satelliti", buf,
        (fix.satellites >= config::GPS_MIN_SATELLITES) ? p.success : p.warning);
    y += ROW_H;

    (void)raw;
}

// -----------------------------------------------------------------------------
// Page 2: fix quality and time
// -----------------------------------------------------------------------------

void GPSScreen::drawQuality(LGFX_Sprite& g) {
    const display::Palette& p = display::theme();
    auto& state = core::SystemState::instance();
    const gps::GPSFix fix = state.gpsFix();
    const gps::GPSStats stats = state.gpsStats();
    const auto& cfg = storage::SettingsStorage::instance().settings();

    int16_t y = BODY_Y + 2;
    char buf[20];

    display::widgets::drawKeyValueColored(
        g, y, "Stato", gps::gpsStatusName(fix.status),
        fix.valid ? p.success : p.warning);
    y += ROW_H;

    display::widgets::drawKeyValueColored(g, y, "Valido", fix.valid ? "SI" : "NO",
                                          fix.valid ? p.success : p.danger);
    y += ROW_H;

    std::snprintf(buf, sizeof(buf), "%.1f", static_cast<double>(fix.hdop));
    display::widgets::drawKeyValueColored(
        g, y, "HDOP", buf, (fix.hdop <= cfg.gpsMaxHdop) ? p.success : p.warning);
    y += ROW_H;

    std::snprintf(buf, sizeof(buf), "%u", fix.fixQuality);
    display::widgets::drawKeyValue(g, y, "Qualita", buf);
    y += ROW_H;

    std::snprintf(buf, sizeof(buf), "%s", (fix.fixType >= 3) ? "3D" : "2D");
    display::widgets::drawKeyValue(g, y, "Tipo fix", buf);
    y += ROW_H;

    if (fix.ageMs == 0 && !fix.hasPosition) {
        std::snprintf(buf, sizeof(buf), "--");
    } else {
        std::snprintf(buf, sizeof(buf), "%.1f s",
                      static_cast<double>(fix.ageMs) / 1000.0);
    }
    display::widgets::drawKeyValueColored(
        g, y, "Eta fix", buf,
        (fix.ageMs <= config::GPS_FIX_MAX_AGE_MS) ? p.textPrimary : p.warning);
    y += ROW_H + 2;

    // --- Time ----------------------------------------------------------------
    // 24 bytes: tm_year is an int, so a corrupted struct could in principle
    // print more than four digits. The buffer is sized so snprintf never has
    // to truncate rather than relying on the year being sane.
    char timeBuf[24];
    char dateBuf[24];

    if (fix.hasTime && fix.utc > 0) {
        struct tm t;
        const time_t utc = fix.utc;
        if (gmtime_r(&utc, &t) != nullptr) {
            // Clamp the broken-down fields before formatting. gmtime_r cannot
            // really return a five-digit year here, but bounding them makes
            // the width of every conversion provable rather than assumed.
            const int year  = math::clamp(t.tm_year + 1900, 0, 9999);
            const int month = math::clamp(t.tm_mon + 1, 1, 12);
            const int day   = math::clamp(t.tm_mday, 1, 31);
            std::snprintf(dateBuf, sizeof(dateBuf), "%02d/%02d/%04d", day, month, year);
            std::snprintf(timeBuf, sizeof(timeBuf), "%02d:%02d:%02d", t.tm_hour,
                          t.tm_min, t.tm_sec);
        } else {
            std::snprintf(dateBuf, sizeof(dateBuf), "--");
            std::snprintf(timeBuf, sizeof(timeBuf), "--");
        }
    } else {
        std::snprintf(dateBuf, sizeof(dateBuf), "--");
        std::snprintf(timeBuf, sizeof(timeBuf), "--");
    }

    display::widgets::drawKeyValue(g, y, "Data UTC", dateBuf);
    y += ROW_H;
    display::widgets::drawKeyValue(g, y, "Ora UTC", timeBuf);
    y += ROW_H;

    timeutil::formatClockSeconds(timeBuf, sizeof(timeBuf), cfg.use24h != 0, true);
    display::widgets::drawKeyValue(g, y, "Ora loc.", timeBuf);
    y += ROW_H;

    display::widgets::drawKeyValue(g, y, "Sorgente",
                                   timeutil::sourceName(timeutil::status().source));
    y += ROW_H + 2;

    // --- Receiver counters ---------------------------------------------------
    std::snprintf(buf, sizeof(buf), "%lu",
                  static_cast<unsigned long>(stats.fixesAccepted));
    display::widgets::drawKeyValue(g, y, "Fix ok", buf);
    y += ROW_H;

    std::snprintf(buf, sizeof(buf), "%lu",
                  static_cast<unsigned long>(stats.fixesRejected));
    display::widgets::drawKeyValueColored(
        g, y, "Scartati", buf, (stats.fixesRejected > 0) ? p.warning : p.textPrimary);
    y += ROW_H;

    std::snprintf(buf, sizeof(buf), "%lu",
                  static_cast<unsigned long>(stats.checksumErrors));
    display::widgets::drawKeyValue(g, y, "Err. NMEA", buf);
}

void GPSScreen::draw(LGFX_Sprite& g) {
    display::widgets::drawTitle(g, title(), accentColor());

    if (page_ == Page::Position) {
        drawPosition(g);
    } else {
        drawQuality(g);
    }

    // Page indicator: two dots at the bottom.
    const display::Palette& p = display::theme();
    const int16_t cx = SCREEN_W / 2;
    for (uint8_t i = 0; i < static_cast<uint8_t>(Page::Count); ++i) {
        const int16_t x = static_cast<int16_t>(cx - 5 + i * 10);
        const bool active = (i == static_cast<uint8_t>(page_));
        g.fillCircle(x, SCREEN_H - 5, 2, active ? p.accent : p.textDisabled);
    }
}

}  // namespace ui
}  // namespace ts
