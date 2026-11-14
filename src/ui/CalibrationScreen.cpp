#include "ui/CalibrationScreen.h"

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
#include "sensors/BME280Manager.h"
#include "sensors/Barometry.h"
#include "sensors/MPU6050Manager.h"
#include "storage/SettingsStorage.h"
#include "ui/ScreenManager.h"
#include "utils/MathUtils.h"

namespace ts {
namespace ui {
namespace {

using display::layout::BODY_Y;
using display::layout::SCREEN_H;
using display::layout::SCREEN_W;

constexpr int16_t ROW_H = 10;

const char* actionLabel(uint8_t index) {
    switch (index) {
        case 0:  return "Calibra giroscopio";
        case 1:  return "Calibra gyro + accel";
        case 2:  return "Orientamento modulo";
        case 3:  return "Azzera calibrazione";
        default: return "-";
    }
}

}  // namespace

const char* CalibrationScreen::title() const {
    switch (view_) {
        case View::Actions:   return "CALIBRA";
        case View::Barometer: return "BAROMETRO";
        case View::Axes:
        default:              return "ASSI IMU";
    }
}

uint16_t CalibrationScreen::accentColor() const {
    return display::theme().warning;
}

void CalibrationScreen::onEnter(void* arg) {
    (void)arg;
    confirmClear_ = false;
    markDirty();
}

void CalibrationScreen::update(uint32_t nowMs, float dtSeconds) {
    (void)dtSeconds;
    if (nowMs - lastPaintMs_ >= tickIntervalMs()) {
        lastPaintMs_ = nowMs;
        markDirty();
    }
}

// -----------------------------------------------------------------------------
// Actions
// -----------------------------------------------------------------------------

void CalibrationScreen::runAction(Action action) {
    auto& imu = sensors::MPU6050Manager::instance();
    auto& screens = ScreenManager::instance();
    const display::Palette& p = display::theme();

    switch (action) {
        case Action::CalibrateGyro:
        case Action::CalibrateGyroAndAccel: {
            const bool includeAccel = (action == Action::CalibrateGyroAndAccel);
            if (!imu.detected()) {
                screens.showToast("IMU assente", p.danger, 2500);
                break;
            }
            if (imu.startCalibration(includeAccel)) {
                screens.showToast(includeAccel ? "Appoggia in piano"
                                               : "Tieni fermo",
                                  p.info, 3000);
            }
            break;
        }

        case Action::AxisPreset: {
            auto& settings = storage::SettingsStorage::instance();
            const uint8_t next = static_cast<uint8_t>(
                (settings.settings().imuAxisPreset + 1) %
                static_cast<uint8_t>(sensors::AxisPreset::Count));
            settings.mutableSettings().imuAxisPreset = next;
            settings.markDirty();
            imu.setAxisPreset(static_cast<sensors::AxisPreset>(next));
            screens.showToast(sensors::axisPresetName(
                                  static_cast<sensors::AxisPreset>(next)),
                              p.accent, 2000);
            // Send the user to the axis view so the change can be verified
            // straight away, which is the only way to know it is right.
            view_ = View::Axes;
            break;
        }

        case Action::ClearCalibration:
            confirmClear_    = true;
            confirmSelected_ = false;
            break;

        default:
            break;
    }
    markDirty();
}

// -----------------------------------------------------------------------------
// Input
// -----------------------------------------------------------------------------

bool CalibrationScreen::handleInput(const input::InputEvent& event) {
    if (!input::isActionable(event.type)) {
        return false;
    }
    auto& imu = sensors::MPU6050Manager::instance();

    if (confirmClear_) {
        switch (event.button) {
            case input::Button::Up:
            case input::Button::Down:
                confirmSelected_ = !confirmSelected_;
                break;
            case input::Button::Ok:
                if (confirmSelected_) {
                    imu.clearCalibration();
                    ScreenManager::instance().showToast("Calibrazione azzerata",
                                                        display::theme().warning);
                }
                confirmClear_ = false;
                break;
            case input::Button::Left:
                confirmClear_ = false;
                break;
            default:
                break;
        }
        markDirty();
        return true;
    }

    // A running calibration owns the buttons: only cancelling is possible.
    const auto phase = imu.calibrationPhase();
    if (phase == sensors::MPU6050Manager::CalPhase::Settling ||
        phase == sensors::MPU6050Manager::CalPhase::Sampling) {
        if (event.button == input::Button::Left || event.button == input::Button::Ok) {
            imu.abortCalibration();
            ScreenManager::instance().showToast("Annullata",
                                                display::theme().warning);
            markDirty();
        }
        return true;
    }

    switch (event.button) {
        case input::Button::Right:
            view_ = static_cast<View>((static_cast<uint8_t>(view_) + 1) %
                                      static_cast<uint8_t>(View::Count));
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
            if (view_ == View::Actions) {
                runAction(static_cast<Action>(actionIndex_));
            } else if (view_ == View::Barometer) {
                // Calibrate the barometer against the current GPS altitude.
                const gps::GPSFix fix = core::SystemState::instance().gpsFix();
                if (fix.valid && fix.hasAltitude) {
                    if (sensors::BME280Manager::instance().calibrateFromAltitude(
                            fix.altitudeM)) {
                        auto& settings = storage::SettingsStorage::instance();
                        settings.mutableSettings().seaLevelPa =
                            sensors::BME280Manager::instance().seaLevelPressure();
                        settings.mutableSettings().seaLevelManual = 0;
                        settings.markDirty();
                        ScreenManager::instance().showToast("Barometro calibrato",
                                                            display::theme().success);
                    } else {
                        ScreenManager::instance().showToast("Calibrazione fallita",
                                                            display::theme().danger,
                                                            2500);
                    }
                } else {
                    ScreenManager::instance().showToast("Serve un fix GPS",
                                                        display::theme().warning, 2500);
                }
            } else {
                view_ = View::Actions;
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

void CalibrationScreen::drawAxisBar(LGFX_Sprite& g, int16_t y, const char* label,
                                    float value, float fullScale, uint16_t color) {
    const display::Palette& p = display::theme();

    const int16_t barX = 16;
    const int16_t barW = SCREEN_W - barX - 20;
    const int16_t centre = static_cast<int16_t>(barX + barW / 2);

    g.setFont(display::fonts::tiny());
    g.setTextDatum(lgfx::textdatum_t::middle_left);
    g.setTextColor(p.textSecondary);
    g.drawString(label, 2, y + 3);

    g.drawFastHLine(barX, y + 3, barW, p.graphGrid);
    g.drawFastVLine(centre, y, 7, p.border);

    const float clamped = math::clamp(value / fullScale, -1.0f, 1.0f);
    const int16_t length = static_cast<int16_t>(clamped * (barW / 2 - 1));
    if (length >= 0) {
        g.fillRect(centre, y + 1, (length > 0) ? length : 1, 5, color);
    } else {
        g.fillRect(centre + length, y + 1, -length, 5, color);
    }

    char buf[10];
    std::snprintf(buf, sizeof(buf), "%+.2f", static_cast<double>(value));
    g.setTextDatum(lgfx::textdatum_t::middle_right);
    g.setTextColor(p.textPrimary);
    g.drawString(buf, SCREEN_W - 2, y + 3);
}

void CalibrationScreen::drawAxes(LGFX_Sprite& g) {
    const display::Palette& p = display::theme();
    auto& state = core::SystemState::instance();
    const sensors::ImuSample imu = state.imu();
    const sensors::AttitudeData att = state.attitude();

    if (!state.capabilities().imu) {
        display::widgets::drawEmptyState(g, BODY_Y, SCREEN_H - BODY_Y, "MPU6050 assente",
                                         "niente da calibrare");
        return;
    }

    int16_t y = BODY_Y + 2;

    display::widgets::drawSectionHeader(g, y, "ACCEL g");
    y += 11;
    drawAxisBar(g, y, "X", imu.ax, 2.0f, p.danger);
    y += ROW_H;
    drawAxisBar(g, y, "Y", imu.ay, 2.0f, p.success);
    y += ROW_H;
    drawAxisBar(g, y, "Z", imu.az, 2.0f, p.info);
    y += ROW_H + 2;

    display::widgets::drawSectionHeader(g, y, "GYRO deg/s");
    y += 11;
    drawAxisBar(g, y, "X", imu.gx, 250.0f, p.danger);
    y += ROW_H;
    drawAxisBar(g, y, "Y", imu.gy, 250.0f, p.success);
    y += ROW_H;
    drawAxisBar(g, y, "Z", imu.gz, 250.0f, p.info);
    y += ROW_H + 2;

    // Artificial horizon: the quickest way to confirm roll and pitch respond
    // to the right physical movement.
    const int16_t hx = 20;
    const int16_t hy = static_cast<int16_t>(y + 14);
    g.drawCircle(hx, hy, 13, p.border);
    {
        const float rollRad = static_cast<float>(nav::degToRad(att.rollDeg));
        const float pitchOffset =
            math::clamp(att.pitchDeg / 90.0f, -1.0f, 1.0f) * 10.0f;
        const float dx = 12.0f * std::cos(rollRad);
        const float dy = 12.0f * std::sin(rollRad);
        g.drawLine(static_cast<int16_t>(hx - dx),
                   static_cast<int16_t>(hy - dy + pitchOffset),
                   static_cast<int16_t>(hx + dx),
                   static_cast<int16_t>(hy + dy + pitchOffset), p.accent);
        g.drawFastHLine(hx - 3, hy, 6, p.textPrimary);
    }

    char buf[18];
    g.setFont(display::fonts::tiny());
    g.setTextDatum(lgfx::textdatum_t::top_left);
    g.setTextColor(p.textSecondary);
    std::snprintf(buf, sizeof(buf), "roll %+.0f", static_cast<double>(att.rollDeg));
    g.drawString(buf, 40, hy - 12);
    std::snprintf(buf, sizeof(buf), "pitch %+.0f", static_cast<double>(att.pitchDeg));
    g.drawString(buf, 40, hy - 3);
    std::snprintf(buf, sizeof(buf), "|a| %.2f",
                  static_cast<double>(att.accelMagnitudeG));
    g.drawString(buf, 40, hy + 6);

    display::widgets::drawCenteredTiny(g, SCREEN_H - 19,
                                       "in piano: Z=+1 X=Y=0", p.textDisabled);
    display::widgets::drawCenteredTiny(
        g, SCREEN_H - 10,
        sensors::axisPresetName(sensors::MPU6050Manager::instance().axisPreset()),
        p.accent);
}

void CalibrationScreen::drawActions(LGFX_Sprite& g) {
    const display::Palette& p = display::theme();
    auto& imu = sensors::MPU6050Manager::instance();

    const auto phase = imu.calibrationPhase();
    if (phase == sensors::MPU6050Manager::CalPhase::Settling ||
        phase == sensors::MPU6050Manager::CalPhase::Sampling) {
        const char* line =
            (phase == sensors::MPU6050Manager::CalPhase::Settling)
                ? "attendo immobilita"
                : "campionamento...";
        display::widgets::drawMessageBox(g, "CALIBRAZIONE", line, "non muovere");
        display::widgets::drawProgressBar(g, 10, SCREEN_H / 2 + 22, SCREEN_W - 20, 6,
                                          imu.calibrationProgress(), p.accent);
        return;
    }

    int16_t y = BODY_Y + 3;
    for (uint8_t i = 0; i < static_cast<uint8_t>(Action::Count); ++i) {
        const bool destructive = (i == static_cast<uint8_t>(Action::ClearCalibration));
        display::widgets::drawListRow(g, y, 15, actionLabel(i), nullptr,
                                      i == actionIndex_,
                                      destructive ? p.danger : accentColor());
        y += 16;
    }

    y += 4;
    char buf[20];
    float gx = 0.0f, gy = 0.0f, gz = 0.0f;
    imu.gyroBias(gx, gy, gz);

    display::widgets::drawKeyValueColored(g, y, "Stato",
                                          imu.calibrated() ? "calibrato" : "grezzo",
                                          imu.calibrated() ? p.success : p.warning);
    y += ROW_H;
    std::snprintf(buf, sizeof(buf), "%+.2f %+.2f", static_cast<double>(gx),
                  static_cast<double>(gy));
    display::widgets::drawKeyValue(g, y, "Bias XY", buf);
    y += ROW_H;
    std::snprintf(buf, sizeof(buf), "%+.2f", static_cast<double>(gz));
    display::widgets::drawKeyValue(g, y, "Bias Z", buf);

    if (phase == sensors::MPU6050Manager::CalPhase::Failed) {
        display::widgets::drawCenteredTiny(g, SCREEN_H - 10, "calibrazione fallita",
                                           p.danger);
    } else {
        display::widgets::drawCenteredTiny(g, SCREEN_H - 10, "OK per eseguire",
                                           p.textDisabled);
    }
}

void CalibrationScreen::drawBarometer(LGFX_Sprite& g) {
    const display::Palette& p = display::theme();
    auto& state = core::SystemState::instance();
    const sensors::EnvironmentData env = state.environment();
    const gps::GPSFix fix = state.gpsFix();

    int16_t y = BODY_Y + 3;
    char buf[20];

    if (!env.valid) {
        display::widgets::drawEmptyState(g, BODY_Y, SCREEN_H - BODY_Y,
                                         "Sensore assente", nullptr);
        return;
    }

    std::snprintf(buf, sizeof(buf), "%.2f", static_cast<double>(
                                                baro::paToHpa(env.pressurePa)));
    display::widgets::drawKeyValue(g, y, "Pressione", buf);
    y += ROW_H;

    if (env.baroCalibrated) {
        std::snprintf(buf, sizeof(buf), "%.2f", static_cast<double>(
                                                    baro::paToHpa(env.seaLevelPa)));
        display::widgets::drawKeyValueColored(g, y, "QNH", buf, p.success);
        y += ROW_H;
        std::snprintf(buf, sizeof(buf), "%.1f m", static_cast<double>(env.altitudeBaroM));
        display::widgets::drawKeyValueColored(g, y, "Quota bar", buf, p.success);
        y += ROW_H;
    } else {
        display::widgets::drawKeyValueColored(g, y, "QNH", "non impostato", p.warning);
        y += ROW_H;
        display::widgets::drawKeyValueColored(g, y, "Quota bar", "n.d.", p.textDisabled);
        y += ROW_H;
    }

    if (fix.valid && fix.hasAltitude) {
        std::snprintf(buf, sizeof(buf), "%.0f m", static_cast<double>(fix.altitudeM));
        display::widgets::drawKeyValueColored(g, y, "Quota GPS", buf, p.success);
    } else {
        display::widgets::drawKeyValueColored(g, y, "Quota GPS", "n.d.", p.warning);
    }
    y += ROW_H + 6;

    // The explanation the specification asks for, in the words that fit.
    g.setFont(display::fonts::tiny());
    g.setTextDatum(lgfx::textdatum_t::top_left);
    g.setTextColor(p.textSecondary);
    g.drawString("Il GPS da la quota", 3, y);
    y += 9;
    g.drawString("assoluta ma rumorosa.", 3, y);
    y += 9;
    g.drawString("Il barometro segue", 3, y);
    y += 9;
    g.drawString("benissimo le variazioni", 3, y);
    y += 9;
    g.drawString("ma va calibrato.", 3, y);
    y += 9;
    g.setTextColor(p.textDisabled);
    g.drawString("Il meteo sposta il QNH.", 3, y);

    display::widgets::drawCenteredTiny(g, SCREEN_H - 10, "OK calibra da GPS", p.accent);
}

void CalibrationScreen::draw(LGFX_Sprite& g) {
    display::widgets::drawTitle(g, title(), accentColor());

    switch (view_) {
        case View::Actions:   drawActions(g);   break;
        case View::Barometer: drawBarometer(g); break;
        case View::Axes:
        default:              drawAxes(g);      break;
    }

    if (confirmClear_) {
        display::widgets::drawConfirmDialog(g, "AZZERARE?", "Elimina i bias",
                                            "salvati in NVS", "AZZERA", "ANNULLA",
                                            confirmSelected_, true);
    }
}

}  // namespace ui
}  // namespace ts
