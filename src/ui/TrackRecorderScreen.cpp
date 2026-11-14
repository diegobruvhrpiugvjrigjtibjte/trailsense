#include "ui/TrackRecorderScreen.h"

#include <Arduino.h>

#include <cstdio>
#include <cstring>

#include "Config.h"
#include "core/SystemState.h"
#include "display/Fonts.h"
#include "display/Theme.h"
#include "display/Widgets.h"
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

constexpr int16_t ROW_H = 10;

/// Map occupies the upper part of the body; the numbers sit under it.
constexpr int16_t MAP_H = 86;

/// Minimum movement before a point is added to the display trace. Coarser
/// than the recorder's own threshold: the map cannot resolve finer than this.
constexpr float TRACE_MIN_STEP_M = 2.0f;

/// Fixed zoom for the live map: 1 px = 1 m, so the viewport shows roughly the
/// last 70x80 m around the walker. The map follows the current position
/// (like a turn-by-turn app) instead of re-fitting the whole walk so far,
/// which would keep shrinking the recent, relevant detail on a long hike.
constexpr float LIVE_MAP_SCALE_PX_PER_M = 1.0f;

}  // namespace

const char* TrackRecorderScreen::title() const {
    return "REGISTRA";
}

uint16_t TrackRecorderScreen::accentColor() const {
    return display::theme().danger;
}

void TrackRecorderScreen::onEnter(void* arg) {
    (void)arg;

    nav::Viewport vp;
    vp.x = 2;
    vp.y = BODY_Y + 1;
    vp.w = SCREEN_W - 4;
    vp.h = MAP_H;
    vp.padding = 4;
    mapView_.setViewport(vp);
    // North-up while recording: it needs no heading and is always correct.
    mapView_.setRotation(0.0f);
    // Fixed zoom, not fit-to-track: see LIVE_MAP_SCALE_PX_PER_M.
    mapView_.setScale(LIVE_MAP_SCALE_PX_PER_M);

    modal_ = Modal::None;
    markDirty();
}

void TrackRecorderScreen::onExit() {
    // The trace is a display artefact; dropping it here keeps 1.6 KB free for
    // whatever screen comes next. The file on flash is untouched.
    if (!nav::TrackRecorder::instance().isActive()) {
        resetTrace();
    }
}

void TrackRecorderScreen::resetTrace() {
    traceCount_ = 0;
    projection_.reset();
}

// -----------------------------------------------------------------------------
// Naming and starting
// -----------------------------------------------------------------------------

void TrackRecorderScreen::onNameEntered(void* context, const char* text,
                                        bool accepted) {
    auto* self = static_cast<TrackRecorderScreen*>(context);
    if (self == nullptr || !accepted) {
        return;
    }
    self->beginRecording((text != nullptr && text[0] != '\0') ? text : "Percorso");
}

void TrackRecorderScreen::startNaming() {
    // Default name is the local date and time, which is almost always what the
    // user would have typed anyway.
    char suggestion[32];
    if (timeutil::isValid()) {
        timeutil::formatShortLocal(suggestion, sizeof(suggestion),
                                   timeutil::nowUtc());
    } else {
        std::snprintf(suggestion, sizeof(suggestion), "Percorso");
    }

    KeyboardRequest request;
    request.title     = "NOME PERCORSO";
    request.initial   = suggestion;
    request.maxLength = storage::TRACK_NAME_MAX_CHARS;
    request.password  = false;
    request.callback  = &TrackRecorderScreen::onNameEntered;
    request.context   = this;

    KeyboardScreen::configure(request);
    ScreenManager::instance().push(ScreenId::Keyboard);
}

void TrackRecorderScreen::beginRecording(const char* name) {
    std::strncpy(pendingName_, name, sizeof(pendingName_) - 1);
    pendingName_[sizeof(pendingName_) - 1] = '\0';

    resetTrace();
    lastPointCount_ = 0;

    if (nav::TrackRecorder::instance().start(pendingName_)) {
        ScreenManager::instance().showToast("Attendo fix GPS",
                                            display::theme().warning, 2500);
    } else {
        const nav::RecordingStatus status = nav::TrackRecorder::instance().status();
        ScreenManager::instance().showToast(
            (status.lastError[0] != '\0') ? status.lastError : "Avvio fallito",
            display::theme().danger, 3000);
    }
    markDirty();
}

// -----------------------------------------------------------------------------
// Input
// -----------------------------------------------------------------------------

bool TrackRecorderScreen::handleInput(const input::InputEvent& event) {
    if (!input::isActionable(event.type)) {
        return false;
    }

    auto& recorder = nav::TrackRecorder::instance();

    // --- Modal dialogs take every button -------------------------------------
    if (modal_ != Modal::None) {
        switch (event.button) {
            case input::Button::Up:
            case input::Button::Down:
                modalConfirmSelected_ = !modalConfirmSelected_;
                break;
            case input::Button::Ok:
                if (modalConfirmSelected_) {
                    if (modal_ == Modal::ConfirmStop) {
                        if (recorder.stop()) {
                            ScreenManager::instance().showToast(
                                "Percorso salvato", display::theme().success);
                        } else {
                            ScreenManager::instance().showToast(
                                "Salvataggio fallito", display::theme().danger, 3000);
                        }
                    } else {
                        recorder.cancel();
                        resetTrace();
                        ScreenManager::instance().showToast("Registrazione annullata",
                                                            display::theme().warning);
                    }
                }
                modal_ = Modal::None;
                break;
            case input::Button::Left:
                modal_ = Modal::None;
                break;
            default:
                break;
        }
        markDirty();
        return true;
    }

    const nav::RecordingStatus status = recorder.status();

    switch (event.button) {
        case input::Button::Ok:
            if (event.type == input::EventType::LongPress) {
                if (status.isActive()) {
                    modal_ = Modal::ConfirmStop;
                    modalConfirmSelected_ = true;
                }
            } else if (!status.isActive()) {
                startNaming();
            } else if (status.state == nav::RecordingState::Recording) {
                recorder.pause();
            } else if (status.state == nav::RecordingState::Paused) {
                recorder.resume();
            }
            markDirty();
            return true;

        case input::Button::Right:
            if (status.state == nav::RecordingState::Recording) {
                if (recorder.markWaypoint()) {
                    ScreenManager::instance().showToast("Waypoint",
                                                        display::theme().marker, 1200);
                }
            }
            markDirty();
            return true;

        case input::Button::Up:
        case input::Button::Down:
            view_ = static_cast<View>((static_cast<uint8_t>(view_) + 1) %
                                      static_cast<uint8_t>(View::Count));
            markDirty();
            return true;

        case input::Button::Left:
            if (status.isActive()) {
                if (event.type == input::EventType::LongPress) {
                    // Leaving while recording is legitimate - the recording
                    // continues in the background - but say so, because it is
                    // not obvious.
                    ScreenManager::instance().showToast("Registrazione continua",
                                                        display::theme().info, 2000);
                    return false;   // let the global handler go Home
                }
                // A short LEFT during recording is very likely a mis-press.
                ScreenManager::instance().showToast("OK lungo per fermare",
                                                    display::theme().warning, 1500);
                return true;
            }
            return false;

        default:
            return false;
    }
}

// -----------------------------------------------------------------------------
// Trace accumulation
// -----------------------------------------------------------------------------

void TrackRecorderScreen::appendTrace(double latitude, double longitude) {
    if (!projection_.hasReference()) {
        projection_.setReference(latitude, longitude);
    }

    const nav::Vec2 point = projection_.project(latitude, longitude);

    if (traceCount_ > 0) {
        // Skip movements too small to be visible; they would only consume the
        // ring without changing the drawn shape.
        if (nav::distance(trace_[traceCount_ - 1], point) < TRACE_MIN_STEP_M) {
            return;
        }
    }

    if (traceCount_ < TRACE_CAPACITY) {
        trace_[traceCount_++] = point;
        return;
    }

    // Full: halve the resolution in place, keeping every second point. That
    // preserves the whole shape of the walk instead of dropping its beginning,
    // which is what a plain ring buffer would do.
    for (uint16_t i = 0; i < TRACE_CAPACITY / 2; ++i) {
        trace_[i] = trace_[i * 2];
    }
    traceCount_ = TRACE_CAPACITY / 2;
    trace_[traceCount_++] = point;
}

void TrackRecorderScreen::update(uint32_t nowMs, float dtSeconds) {
    (void)dtSeconds;

    const gps::GPSFix fix = core::SystemState::instance().gpsFix();
    const nav::RecordingStatus status = nav::TrackRecorder::instance().status();

    if (fix.valid && fix.timestampMs != lastFixMs_) {
        lastFixMs_ = fix.timestampMs;
        if (status.isActive()) {
            appendTrace(fix.latitude, fix.longitude);
            if (traceCount_ > 0) {
                // Follow the walker at a constant zoom, like a turn-by-turn
                // app, rather than re-fitting the whole track (see onEnter).
                mapView_.setCenter(trace_[traceCount_ - 1]);
            }
        }
        markDirty();
    }

    if (status.pointsWritten != lastPointCount_) {
        lastPointCount_ = status.pointsWritten;
        markDirty();
    }

    // The elapsed time is on screen, so repaint once a second regardless.
    const uint32_t second = nowMs / 1000U;
    if (second != lastSecondPainted_) {
        lastSecondPainted_ = second;
        if (status.isActive()) {
            markDirty();
        }
    }
}

// -----------------------------------------------------------------------------
// Drawing
// -----------------------------------------------------------------------------

void TrackRecorderScreen::drawMap(LGFX_Sprite& g) {
    const display::Palette& p = display::theme();
    const nav::Viewport& vp = mapView_.viewport();

    g.drawRect(vp.x, vp.y, vp.w, vp.h, p.graphGrid);

    if (traceCount_ < 2) {
        display::widgets::drawEmptyState(g, vp.y, vp.h, "In attesa", "di movimento");
    } else {
        // Draw the walked line, clipping each segment to the map rectangle so
        // nothing spills over the statistics below.
        for (uint16_t i = 1; i < traceCount_; ++i) {
            nav::ScreenPoint a = mapView_.toScreen(trace_[i - 1]);
            nav::ScreenPoint b = mapView_.toScreen(trace_[i]);
            if (mapView_.clipLine(a, b)) {
                g.drawLine(a.x, a.y, b.x, b.y, p.track);
            }
        }

        // Start marker.
        const nav::ScreenPoint start = mapView_.toScreen(trace_[0]);
        if (mapView_.isVisible(start, 2)) {
            g.drawCircle(start.x, start.y, 3, p.marker);
        }

        // Current position, plus a stub showing the direction of travel when
        // the GPS course is trustworthy.
        const nav::ScreenPoint here = mapView_.toScreen(trace_[traceCount_ - 1]);
        if (mapView_.isVisible(here, 2)) {
            g.fillCircle(here.x, here.y, 2, p.cursor);
            const gps::GPSFix fix = core::SystemState::instance().gpsFix();
            if (fix.courseValid) {
                const float rad = static_cast<float>(nav::degToRad(fix.courseDeg));
                const int16_t tipX =
                    static_cast<int16_t>(here.x + 7.0f * sinf(rad));
                const int16_t tipY =
                    static_cast<int16_t>(here.y - 7.0f * cosf(rad));
                g.drawLine(here.x, here.y, tipX, tipY, p.accent);
            }
        }
    }

    // Compass reference: this map is always north-up. All four points are
    // marked, not just north, so the shape reads correctly at a glance
    // instead of requiring the viewer to first find and interpret one label.
    g.setFont(display::fonts::tiny());
    g.setTextColor(p.textDisabled);
    g.setTextDatum(lgfx::textdatum_t::top_center);
    g.drawString("N", vp.x + vp.w / 2, vp.y + 2);
    g.setTextDatum(lgfx::textdatum_t::bottom_center);
    g.drawString("S", vp.x + vp.w / 2, vp.y + vp.h - 2);
    g.setTextDatum(lgfx::textdatum_t::middle_right);
    g.drawString("E", vp.x + vp.w - 2, vp.y + vp.h / 2);
    g.setTextDatum(lgfx::textdatum_t::middle_left);
    g.drawString("O", vp.x + 2, vp.y + vp.h / 2);

    // Scale bar.
    float metres = 0.0f;
    int16_t pixels = 0;
    mapView_.scaleBar(28, metres, pixels);
    if (pixels > 2) {
        const int16_t barY = static_cast<int16_t>(vp.y + vp.h - 5);
        const int16_t barX = static_cast<int16_t>(vp.x + vp.w - pixels - 3);
        g.drawFastHLine(barX, barY, pixels, p.textSecondary);
        g.drawFastVLine(barX, barY - 2, 4, p.textSecondary);
        g.drawFastVLine(barX + pixels, barY - 2, 4, p.textSecondary);

        char label[10];
        if (metres >= 1000.0f) {
            std::snprintf(label, sizeof(label), "%.0fk", static_cast<double>(metres) / 1000.0);
        } else {
            std::snprintf(label, sizeof(label), "%.0fm", static_cast<double>(metres));
        }
        g.setTextDatum(lgfx::textdatum_t::bottom_right);
        g.setTextColor(p.textSecondary);
        g.drawString(label, vp.x + vp.w - 3, barY - 2);
    }
}

void TrackRecorderScreen::drawStats(LGFX_Sprite& g) {
    const display::Palette& p = display::theme();
    const nav::RecordingStatus s = nav::TrackRecorder::instance().status();

    int16_t y = BODY_Y + 3;
    char buf[20];

    std::snprintf(buf, sizeof(buf), "%lu", static_cast<unsigned long>(s.pointsWritten));
    display::widgets::drawKeyValue(g, y, "Punti", buf);
    y += ROW_H;

    std::snprintf(buf, sizeof(buf), "%lu", static_cast<unsigned long>(s.pointsBuffered));
    display::widgets::drawKeyValue(g, y, "In buffer", buf);
    y += ROW_H;

    std::snprintf(buf, sizeof(buf), "%lu", static_cast<unsigned long>(s.waypointCount));
    display::widgets::drawKeyValue(g, y, "Waypoint", buf);
    y += ROW_H;

    std::snprintf(buf, sizeof(buf), "%.1f", static_cast<double>(s.speedAvgMs) * 3.6);
    display::widgets::drawKeyValue(g, y, "V media", buf);
    y += ROW_H;

    std::snprintf(buf, sizeof(buf), "%.1f", static_cast<double>(s.speedMaxMs) * 3.6);
    display::widgets::drawKeyValue(g, y, "V max", buf);
    y += ROW_H;

    if (s.hasAltitude) {
        std::snprintf(buf, sizeof(buf), "%.0f/%.0f", static_cast<double>(s.altMinM),
                      static_cast<double>(s.altMaxM));
        display::widgets::drawKeyValue(g, y, "Quota", buf);
        y += ROW_H;

        std::snprintf(buf, sizeof(buf), "+%.0f -%.0f", static_cast<double>(s.ascentM),
                      static_cast<double>(s.descentM));
        display::widgets::drawKeyValue(g, y, "Disliv.", buf);
        y += ROW_H;
    }

    char moving[12];
    timeutil::formatDurationClock(moving, sizeof(moving), s.movingSec);
    display::widgets::drawKeyValue(g, y, "In moto", moving);
    y += ROW_H;

    std::snprintf(buf, sizeof(buf), "%lu", static_cast<unsigned long>(s.pointsRejected));
    display::widgets::drawKeyValueColored(
        g, y, "Scartati", buf, (s.pointsRejected > 0) ? p.warning : p.textPrimary);
    y += ROW_H;

    const uint8_t used = storage::StorageManager::instance().usedPercent();
    std::snprintf(buf, sizeof(buf), "%u %%", used);
    display::widgets::drawKeyValueColored(g, y, "Memoria", buf,
                                          (used < 90) ? p.textPrimary : p.warning);
}

void TrackRecorderScreen::draw(LGFX_Sprite& g) {
    const display::Palette& p = display::theme();
    const nav::RecordingStatus s = nav::TrackRecorder::instance().status();
    const gps::GPSFix fix = core::SystemState::instance().gpsFix();

    display::widgets::drawTitle(g, title(), accentColor());

    // --- Idle ----------------------------------------------------------------
    if (!s.isActive()) {
        int16_t y = BODY_Y + 8;
        display::widgets::drawCenteredTiny(g, y, "Nessuna", p.textSecondary);
        y += 10;
        display::widgets::drawCenteredTiny(g, y, "registrazione", p.textSecondary);
        y += 18;

        if (!fix.valid) {
            display::widgets::drawWarningBanner(g, y, "GPS non pronto", p.warning);
            y += 20;
            display::widgets::drawCenteredTiny(g, y, gps::gpsStatusName(fix.status),
                                               p.textDisabled);
            y += 14;
        } else {
            char buf[20];
            std::snprintf(buf, sizeof(buf), "%u sat  HDOP %.1f", fix.satellites,
                          static_cast<double>(fix.hdop));
            display::widgets::drawCenteredTiny(g, y, buf, p.success);
            y += 14;
        }

        if (storage::StorageManager::instance().isLowOnSpace()) {
            display::widgets::drawWarningBanner(g, y, "Memoria quasi piena", p.danger);
            y += 20;
        }

        display::widgets::drawCenteredTiny(g, SCREEN_H - 30, "OK per iniziare", p.accent);
        display::widgets::drawCenteredTiny(g, SCREEN_H - 18,
                                           "il nome si sceglie dopo", p.textDisabled);
        // A modal cannot survive into the idle state; clearing it
        // unconditionally is both correct and cheaper than testing first.
        modal_ = Modal::None;
        return;
    }

    // --- Active --------------------------------------------------------------
    if (view_ == View::Map) {
        drawMap(g);
    } else {
        drawStats(g);
    }

    // Summary strip under the map, or under the stats.
    int16_t y = (view_ == View::Map) ? (BODY_Y + MAP_H + 3) : (SCREEN_H - 32);
    char buf[20];

    if (view_ == View::Map) {
        if (s.distanceM >= 1000.0f) {
            std::snprintf(buf, sizeof(buf), "%.2f km",
                          static_cast<double>(s.distanceM) / 1000.0);
        } else {
            std::snprintf(buf, sizeof(buf), "%.0f m", static_cast<double>(s.distanceM));
        }
        display::widgets::drawKeyValue(g, y, "Distanza", buf);
        y += ROW_H;

        char duration[12];
        timeutil::formatDurationClock(duration, sizeof(duration), s.durationSec);
        display::widgets::drawKeyValue(g, y, "Durata", duration);
        y += ROW_H;

        std::snprintf(buf, sizeof(buf), "%.1f km/h",
                      static_cast<double>(fix.speedMs) * 3.6);
        display::widgets::drawKeyValue(g, y, "Velocita", buf);
        y += ROW_H;

        std::snprintf(buf, sizeof(buf), "%lu pt  %u sat",
                      static_cast<unsigned long>(s.pointsWritten), fix.satellites);
        display::widgets::drawKeyValue(g, y, "", buf);
        y += ROW_H;
    }

    // --- State strip ---------------------------------------------------------
    uint16_t stateColor = p.textSecondary;
    if (s.state == nav::RecordingState::Recording) {
        stateColor = p.danger;
    } else if (s.state == nav::RecordingState::Paused) {
        stateColor = p.warning;
    } else if (s.state == nav::RecordingState::WaitingFix) {
        stateColor = p.info;
    }
    display::widgets::drawCenteredTiny(g, SCREEN_H - 10,
                                       nav::recordingStateName(s.state), stateColor);

    if (s.lastError[0] != '\0') {
        display::widgets::drawWarningBanner(g, SCREEN_H - 26, s.lastError, p.danger);
    }

    // --- Modal ---------------------------------------------------------------
    if (modal_ == Modal::ConfirmStop) {
        display::widgets::drawConfirmDialog(g, "FERMARE?", "Salva il percorso",
                                            "e chiude il file", "SALVA", "ANNULLA",
                                            modalConfirmSelected_, false);
    } else if (modal_ == Modal::ConfirmCancel) {
        display::widgets::drawConfirmDialog(g, "ELIMINARE?", "Il percorso viene",
                                            "perso per sempre", "ELIMINA", "ANNULLA",
                                            modalConfirmSelected_, true);
    }
}

}  // namespace ui
}  // namespace ts
