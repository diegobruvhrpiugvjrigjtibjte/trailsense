#include "ui/StatusBar.h"

#include <Arduino.h>

#include <cstdio>
#include <cstring>

#include "Config.h"
#include "core/EventBus.h"
#include "core/SystemState.h"
#include "display/Fonts.h"
#include "display/Icons.h"
#include "display/Theme.h"
#include "storage/SettingsStorage.h"
#include "utils/TimeUtils.h"

namespace ts {
namespace ui {
namespace {

using display::layout::SCREEN_W;
using display::layout::STATUS_H;

// Fixed x positions, derived from the measurements in the header.
constexpr int16_t X_GPS_ICON  = 1;
constexpr int16_t X_GPS_TEXT  = 11;
constexpr int16_t X_RECORD    = 23;
constexpr int16_t X_CLOCK     = 32;
constexpr int16_t X_WIFI      = 62;
constexpr int16_t X_BATTERY   = 72;
constexpr int16_t ICON_Y      = 2;

/// Satellite count mapped to the 0..4 bars of the GPS icon.
uint8_t gpsBarsFor(const gps::GPSFix& fix) {
    if (!fix.valid) {
        return 0;
    }
    if (fix.satellites >= 9 && fix.hdop <= 1.5f) return 4;
    if (fix.satellites >= 7 && fix.hdop <= 2.5f) return 3;
    if (fix.satellites >= 5) return 2;
    return 1;
}

}  // namespace

StatusBar::Snapshot StatusBar::lastDrawn_;
bool                StatusBar::forceRedraw_ = true;

bool StatusBar::Snapshot::equals(const Snapshot& other) const {
    // Field by field rather than memcmp: the struct has alignment padding
    // whose contents are indeterminate, and comparing it would report changes
    // that never happened.
    return satellites == other.satellites && gpsStatus == other.gpsStatus &&
           wifiBars == other.wifiBars && wifiState == other.wifiState &&
           recordState == other.recordState && blinkPhase == other.blinkPhase &&
           alerts == other.alerts && clockMinutes == other.clockMinutes &&
           timeValid == other.timeValid;
}

StatusBar::Snapshot StatusBar::capture() {
    Snapshot s;
    auto& state = core::SystemState::instance();

    const gps::GPSFix fix = state.gpsFix();
    s.satellites = fix.satellites;
    s.gpsStatus  = static_cast<uint8_t>(fix.status);

    const net::WiFiStatus wifi = state.wifi();
    s.wifiBars  = wifi.bars();
    s.wifiState = static_cast<uint8_t>(wifi.state);

    const nav::RecordingStatus rec = state.recording();
    s.recordState = static_cast<uint8_t>(rec.state);
    s.alerts      = core::EventBus::instance().alerts();

    // Only let the phase move when something is actually animating, otherwise
    // every screen would be forced to repaint twice a second forever.
    const bool recordingBlinks = (rec.state == nav::RecordingState::Recording);
    const bool wifiAnimates    = (wifi.state == net::WiFiState::Connecting ||
                               wifi.state == net::WiFiState::Scanning);
    if (recordingBlinks) {
        s.blinkPhase = static_cast<uint8_t>((millis() / 500U) % 2U);
    } else if (wifiAnimates) {
        s.blinkPhase = static_cast<uint8_t>((millis() / 300U) % 4U);
    }

    struct tm t;
    if (timeutil::localTime(t)) {
        s.timeValid    = true;
        s.clockMinutes = static_cast<uint16_t>(t.tm_hour * 60 + t.tm_min);
    }
    return s;
}

bool StatusBar::isDirty() {
    if (forceRedraw_) {
        return true;
    }
    return !capture().equals(lastDrawn_);
}

void StatusBar::clearDirty() {
    lastDrawn_   = capture();
    forceRedraw_ = false;
}

void StatusBar::invalidate() {
    forceRedraw_ = true;
}

void StatusBar::draw(LGFX_Sprite& g) {
    const display::Palette& p = display::theme();
    auto& state = core::SystemState::instance();
    auto& bus   = core::EventBus::instance();

    g.fillRect(0, 0, SCREEN_W, STATUS_H, p.statusBarBg);

    // The bottom rule doubles as the alert indicator: normally the border
    // colour, amber or red when something needs attention. It costs no space,
    // which on an 80 pixel bar is the whole point.
    uint16_t ruleColor = p.border;
    if (bus.hasAlert(core::kAlertStorageError) || bus.hasAlert(core::kAlertGpsLost) ||
        bus.hasAlert(core::kAlertRecordingError)) {
        ruleColor = p.danger;
    } else if (bus.anyAlert()) {
        ruleColor = p.warning;
    }
    g.drawFastHLine(0, STATUS_H - 1, SCREEN_W, ruleColor);

    // --- GPS -----------------------------------------------------------------
    const gps::GPSFix fix = state.gpsFix();
    const uint8_t bars = gpsBarsFor(fix);
    uint16_t gpsColor = p.textDisabled;
    if (fix.valid) {
        gpsColor = (bars >= 3) ? p.success : p.warning;
    } else if (fix.status == gps::GPSStatus::Searching) {
        gpsColor = p.warning;
    } else {
        gpsColor = p.danger;
    }
    display::icons::gps(g, X_GPS_ICON, ICON_Y, gpsColor, bars);

    char buf[8];
    if (fix.satellites > 0) {
        std::snprintf(buf, sizeof(buf), "%u", fix.satellites);
    } else {
        std::snprintf(buf, sizeof(buf), "--");
    }
    g.setFont(display::fonts::tiny());
    g.setTextColor(gpsColor);
    g.setTextDatum(lgfx::textdatum_t::top_left);
    g.drawString(buf, X_GPS_TEXT, ICON_Y + 1);

    // --- Recording -----------------------------------------------------------
    const nav::RecordingStatus rec = state.recording();
    if (rec.state == nav::RecordingState::Recording) {
        // Blink at 1 Hz so it is unmistakable in peripheral vision.
        if ((millis() / 500U) % 2U == 0U) {
            display::icons::recordDot(g, X_RECORD, ICON_Y, p.danger);
        }
    } else if (rec.state == nav::RecordingState::Paused) {
        display::icons::pause(g, X_RECORD, ICON_Y, p.warning);
    } else if (rec.state == nav::RecordingState::WaitingFix) {
        display::icons::recordDot(g, X_RECORD, ICON_Y, p.textDisabled);
    }

    // --- Clock ---------------------------------------------------------------
    const auto& cfg = storage::SettingsStorage::instance().settings();
    char clock[10];
    timeutil::formatClock(clock, sizeof(clock), cfg.use24h != 0, true);
    g.setTextColor(timeutil::isValid() ? p.textPrimary : p.textDisabled);
    g.setTextDatum(lgfx::textdatum_t::top_left);
    g.drawString(clock, X_CLOCK, ICON_Y + 1);

    // --- WiFi, or the alert marker ------------------------------------------
    if (bus.anyAlert()) {
        // An active alert takes this slot: knowing something is wrong beats
        // knowing the WiFi signal strength.
        display::icons::warning(g, X_WIFI, ICON_Y, ruleColor);
    } else {
        const net::WiFiStatus wifi = state.wifi();
        switch (wifi.state) {
            case net::WiFiState::Connected:
                display::icons::wifi(g, X_WIFI, ICON_Y, p.success, wifi.bars());
                break;
            case net::WiFiState::Connecting:
            case net::WiFiState::Scanning:
                display::icons::wifi(g, X_WIFI, ICON_Y, p.warning,
                                     static_cast<uint8_t>((millis() / 300U) % 4U));
                break;
            case net::WiFiState::Failed:
                display::icons::wifiOff(g, X_WIFI, ICON_Y, p.danger);
                break;
            case net::WiFiState::Off:
            case net::WiFiState::Idle:
            default:
                // Nothing drawn: an off radio is the normal outdoor state and
                // does not deserve permanent screen space.
                break;
        }
    }

    // --- Battery -------------------------------------------------------------
#if TS_ENABLE_BATTERY_MONITOR
    // Read via SystemState, not BatteryManager directly: the reading is
    // produced on the environment task, this draws on the UI task, and that
    // is exactly the torn-read situation SystemState's mutex exists for.
    const sensors::BatteryData batt = core::SystemState::instance().battery();
    const int8_t percent = batt.valid ? batt.percent : -1;
    display::icons::battery(g, X_BATTERY, ICON_Y,
                            batt.valid ? p.textSecondary : p.textDisabled, percent);
#else
    // No measuring circuit: hollow outline only. Never an invented percentage.
    display::icons::battery(g, X_BATTERY, ICON_Y, p.textDisabled, -1);
#endif
}

}  // namespace ui
}  // namespace ts
