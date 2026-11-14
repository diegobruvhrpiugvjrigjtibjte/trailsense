#include "ui/NavigationScreen.h"

#include <Arduino.h>

#include <cmath>
#include <cstdio>

#include "Config.h"
#include "core/SystemState.h"
#include "display/Fonts.h"
#include "display/Icons.h"
#include "display/Theme.h"
#include "display/Widgets.h"
#include "navigation/NavigationMath.h"
#include "navigation/TrackNavigator.h"
#include "navigation/TrackRecorder.h"
#include "storage/SettingsStorage.h"
#include "ui/ScreenManager.h"
#include "utils/TimeUtils.h"

namespace ts {
namespace ui {
namespace {

using display::layout::BODY_Y;
using display::layout::SCREEN_H;
using display::layout::SCREEN_W;

constexpr int16_t ROW_H  = 9;
constexpr int16_t MAP_H  = 74;
constexpr int16_t ARROW_H = 44;

/// Fixed zoom for the return map: 1 px = 1.7 m, roughly 125x125 m in view.
/// The map follows the walker at this constant scale instead of re-fitting
/// the whole route (see NavigationScreen::update()): the arrow and the
/// distance/bearing readout, not the on-screen shape, are what guide you
/// back once the target is further away than the screen can show.
constexpr float RETURN_MAP_SCALE_PX_PER_M = 0.6f;

}  // namespace

const char* NavigationScreen::title() const {
    return "RITORNO";
}

uint16_t NavigationScreen::accentColor() const {
    return display::theme().marker;
}

void NavigationScreen::onEnter(void* arg) {
    (void)arg;

    nav::Viewport vp;
    vp.x = 2;
    vp.y = BODY_Y + 1;
    vp.w = SCREEN_W - 4;
    vp.h = MAP_H;
    vp.padding = 4;
    mapView_.setViewport(vp);
    // Fixed zoom, not fit-to-track: see RETURN_MAP_SCALE_PX_PER_M.
    mapView_.setScale(RETURN_MAP_SCALE_PX_PER_M);

    const auto& cfg = storage::SettingsStorage::instance().settings();
    orientation_ = static_cast<nav::MapOrientation>(cfg.mapOrientation);

    confirmStop_  = false;
    overviewMode_ = false;
    markDirty();
}

// -----------------------------------------------------------------------------
// Input
// -----------------------------------------------------------------------------

bool NavigationScreen::handleInput(const input::InputEvent& event) {
    if (!input::isActionable(event.type)) {
        return false;
    }

    auto& navigator = nav::TrackNavigator::instance();

    if (confirmStop_) {
        switch (event.button) {
            case input::Button::Up:
            case input::Button::Down:
                confirmSelected_ = !confirmSelected_;
                break;
            case input::Button::Ok:
                if (confirmSelected_) {
                    navigator.stop();
                    // A recording started separately (e.g. tracing the way
                    // back while following the outbound route home) has no
                    // other control reachable from this screen - "I'm done"
                    // here should mean done with both, not leave one running
                    // invisibly. See TrackRecorderScreen for the case where
                    // only the recording, not navigation, needs stopping.
                    if (nav::TrackRecorder::instance().isActive()) {
                        nav::TrackRecorder::instance().stop();
                        ScreenManager::instance().showToast("Percorso salvato",
                                                            display::theme().success);
                    }
                    confirmStop_ = false;
                    ScreenManager::instance().pop();
                    return true;
                }
                confirmStop_ = false;
                break;
            case input::Button::Left:
                confirmStop_ = false;
                break;
            default:
                break;
        }
        markDirty();
        return true;
    }

    if (!navigator.isActive()) {
        return false;   // nothing to control; LEFT falls through to go back
    }

    switch (event.button) {
        case input::Button::Up:
        case input::Button::Down:
            view_ = static_cast<View>((static_cast<uint8_t>(view_) + 1) %
                                      static_cast<uint8_t>(View::Count));
            markDirty();
            return true;

        case input::Button::Right: {
            // Toggle the orientation, but refuse Course-Up without a heading:
            // silently doing nothing would look like a broken button, so say
            // why.
            const sensors::AttitudeData att = core::SystemState::instance().attitude();
            const bool headingOk = (att.quality == sensors::HeadingQuality::Good ||
                                    att.quality == sensors::HeadingQuality::Coarse);
            if (orientation_ == nav::MapOrientation::NorthUp) {
                if (!headingOk) {
                    ScreenManager::instance().showToast("Serve direzione affidabile",
                                                        display::theme().warning, 2500);
                } else {
                    orientation_ = nav::MapOrientation::CourseUp;
                }
            } else {
                orientation_ = nav::MapOrientation::NorthUp;
            }
            markDirty();
            return true;
        }

        case input::Button::Ok:
            if (event.type == input::EventType::LongPress) {
                confirmStop_     = true;
                confirmSelected_ = true;
            } else if (event.type == input::EventType::ShortPress) {
                // The "sixth button": this board has no spare key for a
                // dedicated zoom-out, so the one click OK had nothing bound to
                // (only its long-press did, to stop) now drives the overview
                // toggle instead.
                overviewMode_ = !overviewMode_;
                ScreenManager::instance().showToast(
                    overviewMode_ ? "Panoramica" : "Segui",
                    display::theme().accent, 1200);
            }
            markDirty();
            return true;

        default:
            return false;
    }
}

// -----------------------------------------------------------------------------
// Update
// -----------------------------------------------------------------------------

void NavigationScreen::update(uint32_t nowMs, float dtSeconds) {
    auto& navigator = nav::TrackNavigator::instance();
    if (!navigator.isActive()) {
        if (nowMs - lastPaintMs_ >= 500U) {
            lastPaintMs_ = nowMs;
            markDirty();
        }
        return;
    }

    const sensors::AttitudeData att = core::SystemState::instance().attitude();
    const bool headingOk = (att.quality == sensors::HeadingQuality::Good ||
                            att.quality == sensors::HeadingQuality::Coarse);

    // Course-up needs a heading. Dropping back to north-up automatically is
    // correct; doing it silently would not be, hence the flag the drawing code
    // turns into a visible label.
    float rotation = 0.0f;
    if (orientation_ == nav::MapOrientation::CourseUp && headingOk) {
        // The already dead-banded and rate-limited display heading, so the map
        // eases round instead of snapping.
        rotation = att.headingDeg;
        orientationDowngraded_ = false;
    } else {
        orientationDowngraded_ =
            (orientation_ == nav::MapOrientation::CourseUp) && !headingOk;
    }
    mapView_.setRotation(rotation);

    const nav::NavigationStatus st = navigator.status();
    if (overviewMode_) {
        // OK was pressed: show the whole route plus where you are on it,
        // refitted every tick so it keeps up while you keep walking.
        if (navigator.pointCount() > 1) {
            mapView_.fitPoints(navigator.points(), navigator.pointCount());
        }
    } else {
        // Default: follow the walker at a constant zoom, like a turn-by-turn
        // app, instead of re-fitting the whole route on every fix. The scale
        // is reasserted every tick because overview mode leaves it wherever
        // fitPoints() last set it.
        mapView_.setScale(RETURN_MAP_SCALE_PX_PER_M);
        if (st.fixUsable) {
            mapView_.setCenter(navigator.userPosition());
        }
    }

    (void)dtSeconds;
    if (nowMs - lastPaintMs_ >= tickIntervalMs()) {
        lastPaintMs_ = nowMs;
        markDirty();
    }
}

// -----------------------------------------------------------------------------
// Drawing
// -----------------------------------------------------------------------------

void NavigationScreen::drawNoTrack(LGFX_Sprite& g) {
    const display::Palette& p = display::theme();
    display::widgets::drawEmptyState(g, BODY_Y, SCREEN_H - BODY_Y - 20,
                                     "Nessun percorso", "in navigazione");
    display::widgets::drawCenteredTiny(g, SCREEN_H - 24, "apri Percorsi", p.textDisabled);
    display::widgets::drawCenteredTiny(g, SCREEN_H - 12, "e scegli Segui", p.textDisabled);
}

void NavigationScreen::drawMap(LGFX_Sprite& g) {
    const display::Palette& p = display::theme();
    auto& navigator = nav::TrackNavigator::instance();
    const nav::NavigationStatus st = navigator.status();
    const nav::Viewport& vp = mapView_.viewport();

    g.drawRect(vp.x, vp.y, vp.w, vp.h, p.graphGrid);

    const nav::Vec2* points = navigator.points();
    const uint16_t count = navigator.pointCount();
    const uint16_t target = navigator.targetIndex();

    // The part already walked is drawn dim, the part still to walk bright, so
    // the direction of travel is readable without any arrow.
    for (uint16_t i = 1; i < count; ++i) {
        nav::ScreenPoint a = mapView_.toScreen(points[i - 1]);
        nav::ScreenPoint b = mapView_.toScreen(points[i]);
        if (!mapView_.clipLine(a, b)) {
            continue;
        }
        const uint16_t color = (i <= st.nearestIndex) ? p.trackFuture : p.track;
        g.drawLine(a.x, a.y, b.x, b.y, color);
    }

    // Destination marker.
    if (count > 0) {
        const nav::ScreenPoint end = mapView_.toScreen(points[count - 1]);
        if (mapView_.isVisible(end, 3)) {
            g.drawCircle(end.x, end.y, 3, p.marker);
            g.fillCircle(end.x, end.y, 1, p.marker);
        }
    }

    // Stored waypoints.
    const uint16_t* waypoints = navigator.waypointIndices();
    for (uint8_t w = 0; w < navigator.waypointCount(); ++w) {
        const uint16_t index = waypoints[w];
        if (index >= count) {
            continue;
        }
        const nav::ScreenPoint wp = mapView_.toScreen(points[index]);
        if (mapView_.isVisible(wp, 2)) {
            g.drawPixel(wp.x, wp.y - 2, p.marker);
            g.drawPixel(wp.x, wp.y + 2, p.marker);
            g.drawPixel(wp.x - 2, wp.y, p.marker);
            g.drawPixel(wp.x + 2, wp.y, p.marker);
        }
    }

    // Current target.
    if (target < count) {
        const nav::ScreenPoint tp = mapView_.toScreen(points[target]);
        if (mapView_.isVisible(tp, 3)) {
            g.drawCircle(tp.x, tp.y, 2, p.accent);
        }
    }

    // The user.
    if (st.fixUsable) {
        const nav::ScreenPoint me = mapView_.toScreen(navigator.userPosition());
        if (mapView_.isVisible(me, 3)) {
            g.fillCircle(me.x, me.y, 2, p.cursor);
            g.drawCircle(me.x, me.y, 4, st.offTrack ? p.danger : p.success);
        }
    }

    // Orientation label. Course-up that has silently become north-up would be
    // actively misleading, so the downgrade is spelled out.
    g.setFont(display::fonts::tiny());
    g.setTextDatum(lgfx::textdatum_t::top_left);
    if (orientationDowngraded_) {
        g.setTextColor(p.warning);
        g.drawString("N-UP!", vp.x + 2, vp.y + 2);
    } else {
        g.setTextColor(p.textDisabled);
        g.drawString((orientation_ == nav::MapOrientation::CourseUp) ? "DIR" : "N",
                     vp.x + 2, vp.y + 2);
    }

    // Scale bar.
    float metres = 0.0f;
    int16_t pixels = 0;
    mapView_.scaleBar(26, metres, pixels);
    if (pixels > 2) {
        const int16_t barY = static_cast<int16_t>(vp.y + vp.h - 4);
        const int16_t barX = static_cast<int16_t>(vp.x + vp.w - pixels - 3);
        g.drawFastHLine(barX, barY, pixels, p.textSecondary);
        char label[10];
        if (metres >= 1000.0f) {
            std::snprintf(label, sizeof(label), "%.0fk",
                          static_cast<double>(metres) / 1000.0);
        } else {
            std::snprintf(label, sizeof(label), "%.0fm", static_cast<double>(metres));
        }
        g.setTextDatum(lgfx::textdatum_t::bottom_right);
        g.setTextColor(p.textSecondary);
        g.drawString(label, vp.x + vp.w - 3, barY - 1);
    }
}

void NavigationScreen::drawArrowPanel(LGFX_Sprite& g, int16_t y, int16_t h) {
    const display::Palette& p = display::theme();
    const nav::NavigationStatus st = nav::TrackNavigator::instance().status();

    const int16_t cx = 20;
    const int16_t cy = static_cast<int16_t>(y + h / 2);

    if (st.headingReliable) {
        // There is no magnetometer on this board - heading is gyro yaw,
        // periodically disciplined by GPS course while walking, and it
        // drifts a few degrees a minute the rest of the time. Good and
        // Coarse both count as "reliable enough to steer by" (see
        // headingReliable), but Coarse can be up to 25 s stale; drawing it
        // in the same confident green as a freshly-disciplined Good reading
        // is what made a drifting arrow look "molto impreciso" instead of
        // "walk a few steps to refresh it" - the muted grey below is the
        // same ageing cue the Data view already gives this exact value
        // (see drawData()), just applied to the arrow instead of text.
        const sensors::AttitudeData att = core::SystemState::instance().attitude();
        const bool fresh = (att.quality == sensors::HeadingQuality::Good);
        const uint16_t arrowColor = st.offTrack ? p.warning
                                                : (fresh ? p.success : p.textSecondary);
        display::icons::navArrow(g, cx, cy, 14, st.relativeBearingDeg, arrowColor,
                                 p.background);
    } else {
        // No arrow. A hollow compass rose plus the absolute bearing, and an
        // instruction that makes the arrow possible.
        display::icons::compassNeedle(g, cx, cy, 13, 0.0f, p.textDisabled, true);
        g.setFont(display::fonts::tiny());
        g.setTextDatum(lgfx::textdatum_t::middle_center);
        g.setTextColor(p.warning);
        g.drawString("?", cx, cy);
    }

    // Numbers to the right of the arrow.
    char buf[16];
    int16_t ty = static_cast<int16_t>(y + 2);

    g.setFont(display::fonts::tiny());
    g.setTextDatum(lgfx::textdatum_t::top_left);

    if (st.distanceToTargetM >= 1000.0f) {
        std::snprintf(buf, sizeof(buf), "%.2fkm",
                      static_cast<double>(st.distanceToTargetM) / 1000.0);
    } else {
        std::snprintf(buf, sizeof(buf), "%.0f m",
                      static_cast<double>(st.distanceToTargetM));
    }
    g.setTextColor(p.textPrimary);
    g.drawString(buf, 40, ty);
    ty += 9;

    std::snprintf(buf, sizeof(buf), "%s %.0f",
                  nav::cardinalShort(st.bearingToTargetDeg),
                  static_cast<double>(st.bearingToTargetDeg));
    g.setTextColor(p.textSecondary);
    g.drawString(buf, 40, ty);
    ty += 9;

    if (!st.headingReliable) {
        g.setTextColor(p.warning);
        g.drawString("cammina", 40, ty);
        ty += 8;
        g.drawString("qualche m", 40, ty);
    } else {
        std::snprintf(buf, sizeof(buf), "%u%%", st.percentComplete);
        g.setTextColor(p.accent);
        g.drawString(buf, 40, ty);
    }
}

void NavigationScreen::drawData(LGFX_Sprite& g) {
    const display::Palette& p = display::theme();
    auto& state = core::SystemState::instance();
    const nav::NavigationStatus st = nav::TrackNavigator::instance().status();
    const gps::GPSFix fix = state.gpsFix();
    const sensors::AttitudeData att = state.attitude();

    int16_t y = BODY_Y + 2;
    char buf[20];

    char nameBuf[20];
    display::widgets::fitText(nameBuf, sizeof(nameBuf), st.trackName, 13);
    display::widgets::drawCenteredTiny(g, y, nameBuf, p.textPrimary);
    y += ROW_H + 1;

    display::widgets::drawKeyValue(g, y, "Verso",
                                   nav::trackDirectionName(st.direction));
    y += ROW_H;

    if (st.distanceToTargetM >= 1000.0f) {
        std::snprintf(buf, sizeof(buf), "%.2f km",
                      static_cast<double>(st.distanceToTargetM) / 1000.0);
    } else {
        std::snprintf(buf, sizeof(buf), "%.0f m",
                      static_cast<double>(st.distanceToTargetM));
    }
    display::widgets::drawKeyValue(g, y, "Al target", buf);
    y += ROW_H;

    if (st.distanceRemainingM >= 1000.0f) {
        std::snprintf(buf, sizeof(buf), "%.2f km",
                      static_cast<double>(st.distanceRemainingM) / 1000.0);
    } else {
        std::snprintf(buf, sizeof(buf), "%.0f m",
                      static_cast<double>(st.distanceRemainingM));
    }
    display::widgets::drawKeyValue(g, y, "Rimane", buf);
    y += ROW_H;

    std::snprintf(buf, sizeof(buf), "%.0f m", static_cast<double>(std::fabs(st.crossTrackM)));
    display::widgets::drawKeyValueColored(g, y, "Fuori", buf,
                                          st.offTrack ? p.danger : p.textPrimary);
    y += ROW_H;

    std::snprintf(buf, sizeof(buf), "%s %.0f", nav::cardinalShort(st.bearingToTargetDeg),
                  static_cast<double>(st.bearingToTargetDeg));
    display::widgets::drawKeyValue(g, y, "Direz.", buf);
    y += ROW_H;

    std::snprintf(buf, sizeof(buf), "%.1f km/h", static_cast<double>(fix.speedMs) * 3.6);
    display::widgets::drawKeyValue(g, y, "Velocita", buf);
    y += ROW_H;

    char eta[12];
    timeutil::formatDuration(eta, sizeof(eta), static_cast<uint32_t>(st.etaSeconds));
    display::widgets::drawKeyValue(g, y, "Stima", eta);
    y += ROW_H;

    std::snprintf(buf, sizeof(buf), "%u %%", st.percentComplete);
    display::widgets::drawKeyValue(g, y, "Completo", buf);
    y += ROW_H;

    std::snprintf(buf, sizeof(buf), "%u sat %.1f", fix.satellites,
                  static_cast<double>(fix.hdop));
    display::widgets::drawKeyValueColored(g, y, "GPS", buf,
                                          fix.valid ? p.success : p.warning);
    y += ROW_H;

    std::snprintf(buf, sizeof(buf), "%.0f m", static_cast<double>(fix.altitudeM));
    display::widgets::drawKeyValue(g, y, "Quota", buf);
    y += ROW_H;

    uint16_t headingColor = p.danger;
    if (att.quality == sensors::HeadingQuality::Good) {
        headingColor = p.success;
    } else if (att.quality == sensors::HeadingQuality::Coarse) {
        headingColor = p.warning;
    }
    display::widgets::drawKeyValueColored(
        g, y, "Direz.st", sensors::headingQualityName(att.quality), headingColor);
    y += ROW_H;

    display::widgets::drawProgressBar(g, 3, SCREEN_H - 12, SCREEN_W - 6, 6,
                                      st.percentComplete, p.accent);
}

void NavigationScreen::draw(LGFX_Sprite& g) {
    const display::Palette& p = display::theme();
    const nav::NavigationStatus st = nav::TrackNavigator::instance().status();

    display::widgets::drawTitle(g, title(), accentColor());

    if (st.state == nav::NavState::Loading) {
        // The load itself now runs on the navigation task (see
        // TrackNavigator::processPendingLoad()), so this can actually be
        // seen and stay responsive - previously the load blocked this same
        // draw from ever running, which looked like a full freeze.
        display::widgets::drawEmptyState(g, BODY_Y, SCREEN_H - BODY_Y - 20,
                                         "Caricamento", "percorso...");
        return;
    }

    if (!nav::TrackNavigator::instance().isActive()) {
        drawNoTrack(g);
        return;
    }

    if (view_ == View::Map) {
        drawMap(g);
        drawArrowPanel(g, BODY_Y + MAP_H + 2, ARROW_H);

        // Status strip at the very bottom.
        if (st.arrived) {
            display::widgets::drawCenteredTiny(g, SCREEN_H - 10, "ARRIVATO", p.success);
        } else if (!st.fixUsable) {
            display::widgets::drawCenteredTiny(g, SCREEN_H - 10, "attendo fix GPS",
                                               p.warning);
        } else if (st.offTrack) {
            display::widgets::drawCenteredTiny(g, SCREEN_H - 10, "RIENTRA SUL PERCORSO",
                                               p.danger);
        } else {
            char buf[24];
            if (st.distanceRemainingM >= 1000.0f) {
                std::snprintf(buf, sizeof(buf), "%.2f km al rientro",
                              static_cast<double>(st.distanceRemainingM) / 1000.0);
            } else {
                std::snprintf(buf, sizeof(buf), "%.0f m al rientro",
                              static_cast<double>(st.distanceRemainingM));
            }
            display::widgets::drawCenteredTiny(g, SCREEN_H - 10, buf, p.textSecondary);
        }
    } else {
        drawData(g);
    }

    if (confirmStop_) {
        const bool alsoRecording = nav::TrackRecorder::instance().isActive();
        display::widgets::drawConfirmDialog(
            g, "TERMINARE?", "Interrompe la",
            alsoRecording ? "navigaz. e salva percorso" : "navigazione", "TERMINA",
            "ANNULLA", confirmSelected_, false);
    }
}

}  // namespace ui
}  // namespace ts
