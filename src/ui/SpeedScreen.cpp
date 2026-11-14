#include "ui/SpeedScreen.h"

#include <Arduino.h>

#include <cstdio>

#include "Config.h"
#include "core/SystemState.h"
#include "display/Fonts.h"
#include "display/Theme.h"
#include "display/Widgets.h"
#include "navigation/NavigationMath.h"
#include "ui/ScreenManager.h"
#include "utils/MathUtils.h"
#include "utils/TimeUtils.h"
#include "web/LocalWebServer.h"

namespace ts {
namespace ui {
namespace {

using display::layout::BODY_Y;
using display::layout::SCREEN_H;
using display::layout::SCREEN_W;

constexpr int16_t ROW_H = 10;

/// A second, gentler smoothing layer on top of what GPSManager already does
/// to fix.speedMs itself (see GPS_SPEED_FILTER_ALPHA in Config.h) - that one
/// is a noise floor every screen and the recorded track shares, this one is
/// just for how the big digits here move from frame to frame.
constexpr float DISPLAY_SMOOTH_ALPHA = 0.35f;

}  // namespace

uint16_t SpeedScreen::accentColor() const {
    return display::theme().track;
}

void SpeedScreen::onEnter(void* arg) {
    (void)arg;
    // tripActive_ alone cannot tell "never started" apart from "started,
    // then paused with a short OK" - both leave it false. Re-entering after
    // OK/pause/LEFT/back used to hit the same branch as a genuine first
    // entry and silently zero everything mid-trip. everStarted_ is only
    // cleared by resetTrip() (a real reset: long-OK, or this true first
    // entry), never by pausing.
    if (!everStarted_) {
        resetTrip();
        everStarted_ = true;
        tripActive_  = true;
        tripStartMs_ = millis();
    }
    markDirty();
}

void SpeedScreen::onExit() {
    // Only tear down a hotspot this screen actually owns: harmless either
    // way, but this stays correct even if that assumption ever changes.
    if (web::LocalWebServer::instance().mode() == web::WebMode::Speed) {
        web::LocalWebServer::instance().deactivate();
    }
}

void SpeedScreen::toggleWebSpeedometer() {
    auto& webServer = web::LocalWebServer::instance();
    if (webServer.mode() == web::WebMode::Speed) {
        webServer.deactivate();
        ScreenManager::instance().showToast("Tachimetro web disattivato",
                                            display::theme().info, 1500);
    } else if (webServer.activate(web::WebMode::Speed)) {
        char msg[48];
        std::snprintf(msg, sizeof(msg), "%s / %s", config::WEB_AP_SSID,
                      config::WEB_AP_URL);
        ScreenManager::instance().showToast(msg, display::theme().accent, 3500);
    } else {
        ScreenManager::instance().showToast("Hotspot non avviato",
                                            display::theme().danger, 2000);
    }
    markDirty();
}

void SpeedScreen::resetTrip() {
    distanceM_    = 0.0;
    speedSum_     = 0.0;
    speedCount_   = 0;
    speedMaxMs_   = 0.0f;
    havePrevious_ = false;
    tripStartMs_  = millis();
    displaySpeedMs_ = 0.0f;
}

bool SpeedScreen::handleInput(const input::InputEvent& event) {
    if (!input::isActionable(event.type)) {
        return false;
    }
    if (event.button == input::Button::Ok) {
        if (event.type == input::EventType::LongPress) {
            resetTrip();
            ScreenManager::instance().showToast("Statistiche azzerate",
                                                display::theme().info);
        } else {
            tripActive_ = !tripActive_;
            ScreenManager::instance().showToast(
                tripActive_ ? "Conteggio attivo" : "Conteggio in pausa",
                tripActive_ ? display::theme().success : display::theme().warning);
        }
        markDirty();
        return true;
    }
    if (event.button == input::Button::Right &&
        event.type == input::EventType::LongPress) {
        toggleWebSpeedometer();
        return true;
    }
    return false;
}

void SpeedScreen::update(uint32_t nowMs, float dtSeconds) {
    (void)dtSeconds;
    const gps::GPSFix fix = core::SystemState::instance().gpsFix();

    const float target = fix.valid ? fix.speedMs : 0.0f;
    const float before = displaySpeedMs_;
    displaySpeedMs_ = math::lowPass(displaySpeedMs_, target, DISPLAY_SMOOTH_ALPHA);

    if (web::LocalWebServer::instance().mode() == web::WebMode::Speed) {
        web::LocalWebServer::instance().publishSpeed(displaySpeedMs_, fix.courseDeg,
                                                      fix.courseValid, fix.valid);
    }

    // Repaint when the displayed figure would actually change, or once a
    // second for the elapsed time.
    if (static_cast<int>(before * 36.0f) != static_cast<int>(displaySpeedMs_ * 36.0f)) {
        markDirty();
    }
    if (nowMs - lastUpdateMs_ >= 1000U) {
        lastUpdateMs_ = nowMs;
        markDirty();
    }

    if (!fix.valid || !tripActive_) {
        return;
    }
    if (fix.timestampMs == lastFixMs_) {
        return;   // same fix as last tick: do not double count it
    }
    lastFixMs_ = fix.timestampMs;

    speedSum_ += fix.speedMs;
    ++speedCount_;
    if (fix.speedMs > speedMaxMs_) {
        speedMaxMs_ = fix.speedMs;
    }

    if (havePrevious_) {
        const double step =
            nav::haversineDistance(lastLat_, lastLon_, fix.latitude, fix.longitude);
        // Ignore steps below the noise floor: accumulating GPS wander would
        // report kilometres walked by someone sitting on a bench.
        if (step >= 1.0) {
            distanceM_ += step;
            lastLat_ = fix.latitude;
            lastLon_ = fix.longitude;
        }
    } else {
        lastLat_ = fix.latitude;
        lastLon_ = fix.longitude;
        havePrevious_ = true;
    }
}

void SpeedScreen::draw(LGFX_Sprite& g) {
    const display::Palette& p = display::theme();
    const gps::GPSFix fix = core::SystemState::instance().gpsFix();

    display::widgets::drawTitle(g, title(), accentColor());

    // --- Headline ------------------------------------------------------------
    char value[10];
    if (fix.valid) {
        const float kmh = displaySpeedMs_ * 3.6f;
        if (kmh < 10.0f) {
            std::snprintf(value, sizeof(value), "%.1f", static_cast<double>(kmh));
        } else {
            std::snprintf(value, sizeof(value), "%.0f", static_cast<double>(kmh));
        }
    } else {
        std::snprintf(value, sizeof(value), "--");
    }
    display::widgets::drawBigValue(g, BODY_Y + 2, value, "km/h",
                                   fix.valid ? p.textPrimary : p.textDisabled);

    int16_t y = BODY_Y + 40;
    char buf[18];

    std::snprintf(buf, sizeof(buf), "%.2f m/s", static_cast<double>(displaySpeedMs_));
    display::widgets::drawKeyValue(g, y, "", buf);
    y += ROW_H + 3;

    // --- Trip statistics -----------------------------------------------------
    const float avg = (speedCount_ > 0)
                          ? static_cast<float>(speedSum_ / speedCount_)
                          : 0.0f;
    std::snprintf(buf, sizeof(buf), "%.1f km/h", static_cast<double>(avg) * 3.6);
    display::widgets::drawKeyValue(g, y, "Media", buf);
    y += ROW_H;

    std::snprintf(buf, sizeof(buf), "%.1f km/h", static_cast<double>(speedMaxMs_) * 3.6);
    display::widgets::drawKeyValue(g, y, "Massima", buf);
    y += ROW_H;

    if (distanceM_ >= 1000.0) {
        std::snprintf(buf, sizeof(buf), "%.2f km", distanceM_ / 1000.0);
    } else {
        std::snprintf(buf, sizeof(buf), "%.0f m", distanceM_);
    }
    display::widgets::drawKeyValue(g, y, "Distanza", buf);
    y += ROW_H;

    char duration[12];
    const uint32_t elapsed = (millis() - tripStartMs_) / 1000U;
    timeutil::formatDurationClock(duration, sizeof(duration), elapsed);
    display::widgets::drawKeyValue(g, y, "Durata", duration);
    y += ROW_H + 3;

    // --- Direction -----------------------------------------------------------
    if (fix.courseValid) {
        std::snprintf(buf, sizeof(buf), "%s %.0f", nav::cardinalShort(fix.courseDeg),
                      static_cast<double>(fix.courseDeg));
        display::widgets::drawKeyValueColored(g, y, "Direz.", buf, p.success);
    } else {
        display::widgets::drawKeyValueColored(g, y, "Direz.", "N/D", p.textDisabled);
    }
    y += ROW_H;

    // --- GPS quality ---------------------------------------------------------
    std::snprintf(buf, sizeof(buf), "%u sat %.1f", fix.satellites,
                  static_cast<double>(fix.hdop));
    display::widgets::drawKeyValueColored(g, y, "GPS", buf,
                                          fix.valid ? p.success : p.warning);

    // --- Footer --------------------------------------------------------------
    display::widgets::drawCenteredTiny(
        g, SCREEN_H - 10, tripActive_ ? "OK pausa / lungo zero" : "IN PAUSA",
        tripActive_ ? p.textDisabled : p.warning);
}

}  // namespace ui
}  // namespace ts
