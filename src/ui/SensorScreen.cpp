#include "ui/SensorScreen.h"

#include <Arduino.h>

#include <cstdio>

#include "Config.h"
#include "board/BoardDiagnostics.h"
#include "core/SystemState.h"
#include "display/Fonts.h"
#include "display/Theme.h"
#include "display/Widgets.h"
#include "sensors/Barometry.h"
#include "ui/ScreenManager.h"
#include "utils/MemoryUtils.h"

namespace ts {
namespace ui {
namespace {

using display::layout::BODY_Y;
using display::layout::SCREEN_H;
using display::layout::SCREEN_W;

constexpr int16_t ROW_H = 9;

}  // namespace

const char* SensorScreen::title() const {
    switch (page_) {
        case Page::Imu:    return "IMU";
        case Page::Gps:    return "GPS";
        case Page::System: return "SISTEMA";
        case Page::Environment:
        default:           return "AMBIENTE";
    }
}

uint16_t SensorScreen::accentColor() const {
    return display::theme().graphLine;
}

void SensorScreen::onEnter(void* arg) {
    (void)arg;
    markDirty();
}

bool SensorScreen::handleInput(const input::InputEvent& event) {
    if (!input::isActionable(event.type)) {
        return false;
    }
    const uint8_t count = static_cast<uint8_t>(Page::Count);
    switch (event.button) {
        case input::Button::Down:
        case input::Button::Right:
            page_ = static_cast<Page>((static_cast<uint8_t>(page_) + 1) % count);
            markDirty();
            return true;
        case input::Button::Up:
            page_ = static_cast<Page>((static_cast<uint8_t>(page_) + count - 1) % count);
            markDirty();
            return true;
        default:
            return false;
    }
}

void SensorScreen::update(uint32_t nowMs, float dtSeconds) {
    (void)dtSeconds;
    // This screen exists to watch values move, so it repaints on its own tick
    // rather than trying to detect change in a dozen fields.
    if (nowMs - lastPaintMs_ >= tickIntervalMs()) {
        lastPaintMs_ = nowMs;
        markDirty();
    }
}

// -----------------------------------------------------------------------------
// Page 1: environment
// -----------------------------------------------------------------------------

void SensorScreen::drawEnvironment(LGFX_Sprite& g) {
    const display::Palette& p = display::theme();
    const sensors::EnvironmentData env = core::SystemState::instance().environment();

    int16_t y = BODY_Y + 2;
    char buf[18];

    const char* chipName = "assente";
    if (env.chip == sensors::EnvChip::BME280) {
        chipName = "BME280";
    } else if (env.chip == sensors::EnvChip::BMP280) {
        chipName = "BMP280";
    }
    display::widgets::drawKeyValue(g, y, "Chip", chipName);
    y += ROW_H;

    if (env.i2cAddress != 0) {
        std::snprintf(buf, sizeof(buf), "0x%02X", env.i2cAddress);
    } else {
        std::snprintf(buf, sizeof(buf), "--");
    }
    display::widgets::drawKeyValue(g, y, "Indirizzo", buf);
    y += ROW_H;

    display::widgets::drawKeyValueColored(
        g, y, "Stato", sensors::sensorStatusName(env.status),
        (env.status == sensors::SensorStatus::Ok) ? p.success : p.warning);
    y += ROW_H + 2;

    if (!env.valid) {
        display::widgets::drawEmptyState(g, y, 40, "Nessuna lettura", nullptr);
        return;
    }

    std::snprintf(buf, sizeof(buf), "%.2f C", static_cast<double>(env.temperatureC));
    display::widgets::drawKeyValue(g, y, "Temp", buf);
    y += ROW_H;

    std::snprintf(buf, sizeof(buf), "%.2f C", static_cast<double>(env.temperatureRawC));
    display::widgets::drawKeyValue(g, y, "Temp raw", buf);
    y += ROW_H;

    if (env.hasHumidity) {
        std::snprintf(buf, sizeof(buf), "%.1f %%", static_cast<double>(env.humidityPct));
        display::widgets::drawKeyValue(g, y, "Umidita", buf);
    } else {
        // A BMP280 has no humidity channel. Never fabricate one.
        display::widgets::drawKeyValueColored(g, y, "Umidita", "n.d.", p.textDisabled);
    }
    y += ROW_H;

    std::snprintf(buf, sizeof(buf), "%.0f Pa", static_cast<double>(env.pressurePa));
    display::widgets::drawKeyValue(g, y, "Press", buf);
    y += ROW_H;

    std::snprintf(buf, sizeof(buf), "%.2f hPa",
                  static_cast<double>(baro::paToHpa(env.pressurePa)));
    display::widgets::drawKeyValue(g, y, "", buf);
    y += ROW_H + 2;

    if (env.baroCalibrated) {
        std::snprintf(buf, sizeof(buf), "%.1f m", static_cast<double>(env.altitudeBaroM));
        display::widgets::drawKeyValueColored(g, y, "Quota bar", buf, p.success);
        y += ROW_H;
        std::snprintf(buf, sizeof(buf), "%.2f",
                      static_cast<double>(baro::paToHpa(env.seaLevelPa)));
        display::widgets::drawKeyValue(g, y, "QNH hPa", buf);
        y += ROW_H;
    } else {
        display::widgets::drawKeyValueColored(g, y, "Quota bar", "non cal.", p.warning);
        y += ROW_H;
    }

    std::snprintf(buf, sizeof(buf), "%lu", static_cast<unsigned long>(env.errorCount));
    display::widgets::drawKeyValueColored(
        g, y, "Errori", buf, (env.errorCount > 0) ? p.warning : p.textPrimary);
}

// -----------------------------------------------------------------------------
// Page 2: IMU
// -----------------------------------------------------------------------------

void SensorScreen::drawImu(LGFX_Sprite& g) {
    const display::Palette& p = display::theme();
    auto& state = core::SystemState::instance();
    const sensors::ImuSample imu = state.imu();
    const sensors::AttitudeData att = state.attitude();

    int16_t y = BODY_Y + 2;
    char buf[20];

    if (!state.capabilities().imu) {
        display::widgets::drawEmptyState(g, BODY_Y, 50, "MPU6050 assente",
                                         "solo course GPS");
        return;
    }

    if (imu.i2cAddress != 0) {
        std::snprintf(buf, sizeof(buf), "0x%02X", imu.i2cAddress);
    } else {
        std::snprintf(buf, sizeof(buf), "--");
    }
    display::widgets::drawKeyValue(g, y, "Indirizzo", buf);
    y += ROW_H;

    display::widgets::drawKeyValueColored(
        g, y, "Stato", sensors::sensorStatusName(imu.status),
        (imu.status == sensors::SensorStatus::Ok) ? p.success : p.warning);
    y += ROW_H;

    display::widgets::drawKeyValueColored(g, y, "Calibrato", imu.calibrated ? "SI" : "NO",
                                          imu.calibrated ? p.success : p.warning);
    y += ROW_H + 2;

    std::snprintf(buf, sizeof(buf), "%+.2f %+.2f", static_cast<double>(imu.ax),
                  static_cast<double>(imu.ay));
    display::widgets::drawKeyValue(g, y, "AccXY g", buf);
    y += ROW_H;

    std::snprintf(buf, sizeof(buf), "%+.2f", static_cast<double>(imu.az));
    display::widgets::drawKeyValue(g, y, "AccZ g", buf);
    y += ROW_H;

    std::snprintf(buf, sizeof(buf), "%+.0f %+.0f", static_cast<double>(imu.gx),
                  static_cast<double>(imu.gy));
    display::widgets::drawKeyValue(g, y, "GyrXY", buf);
    y += ROW_H;

    std::snprintf(buf, sizeof(buf), "%+.0f", static_cast<double>(imu.gz));
    display::widgets::drawKeyValue(g, y, "GyrZ", buf);
    y += ROW_H + 2;

    std::snprintf(buf, sizeof(buf), "%+.1f", static_cast<double>(att.rollDeg));
    display::widgets::drawKeyValue(g, y, "Roll", buf);
    y += ROW_H;

    std::snprintf(buf, sizeof(buf), "%+.1f", static_cast<double>(att.pitchDeg));
    display::widgets::drawKeyValue(g, y, "Pitch", buf);
    y += ROW_H;

    // Yaw is relative and drifts; label it so nobody mistakes it for a bearing.
    std::snprintf(buf, sizeof(buf), "%.0f", static_cast<double>(att.yawRelativeDeg));
    display::widgets::drawKeyValueColored(g, y, "Yaw rel", buf, p.textSecondary);
    y += ROW_H;

    uint16_t headingColor = p.danger;
    if (att.quality == sensors::HeadingQuality::Good) {
        headingColor = p.success;
    } else if (att.quality == sensors::HeadingQuality::Coarse) {
        headingColor = p.warning;
    }
    std::snprintf(buf, sizeof(buf), "%.0f", static_cast<double>(att.headingDeg));
    display::widgets::drawKeyValueColored(g, y, "Heading", buf, headingColor);
    y += ROW_H;

    display::widgets::drawKeyValueColored(
        g, y, "Affid.", sensors::headingQualityName(att.quality), headingColor);
    y += ROW_H;

    std::snprintf(buf, sizeof(buf), "%.1f C", static_cast<double>(imu.temperatureC));
    display::widgets::drawKeyValue(g, y, "T chip", buf);
}

// -----------------------------------------------------------------------------
// Page 3: GPS
// -----------------------------------------------------------------------------

void SensorScreen::drawGps(LGFX_Sprite& g) {
    const display::Palette& p = display::theme();
    auto& state = core::SystemState::instance();
    const gps::GPSFix fix = state.gpsFix();
    const gps::GPSStats stats = state.gpsStats();

    int16_t y = BODY_Y + 2;
    char buf[20];

    display::widgets::drawKeyValueColored(
        g, y, "Stato", gps::gpsStatusName(fix.status),
        fix.valid ? p.success : p.warning);
    y += ROW_H;

    if (fix.hasPosition) {
        std::snprintf(buf, sizeof(buf), "%.5f", fix.latitude);
        display::widgets::drawKeyValue(g, y, "Lat", buf);
        y += ROW_H;
        std::snprintf(buf, sizeof(buf), "%.5f", fix.longitude);
        display::widgets::drawKeyValue(g, y, "Lon", buf);
        y += ROW_H;
    } else {
        display::widgets::drawKeyValueColored(g, y, "Posizione", "n.d.", p.textDisabled);
        y += ROW_H;
    }

    std::snprintf(buf, sizeof(buf), "%.0f m", static_cast<double>(fix.altitudeM));
    display::widgets::drawKeyValue(g, y, "Quota", buf);
    y += ROW_H;

    std::snprintf(buf, sizeof(buf), "%.2f m/s", static_cast<double>(fix.speedMs));
    display::widgets::drawKeyValue(g, y, "Velocita", buf);
    y += ROW_H;

    if (fix.courseValid) {
        std::snprintf(buf, sizeof(buf), "%.0f", static_cast<double>(fix.courseDeg));
        display::widgets::drawKeyValue(g, y, "Course", buf);
    } else {
        display::widgets::drawKeyValueColored(g, y, "Course", "n.d.", p.textDisabled);
    }
    y += ROW_H;

    std::snprintf(buf, sizeof(buf), "%u", fix.satellites);
    display::widgets::drawKeyValue(g, y, "Satelliti", buf);
    y += ROW_H;

    std::snprintf(buf, sizeof(buf), "%.1f", static_cast<double>(fix.hdop));
    display::widgets::drawKeyValue(g, y, "HDOP", buf);
    y += ROW_H;

    std::snprintf(buf, sizeof(buf), "%.1f s", static_cast<double>(fix.ageMs) / 1000.0);
    display::widgets::drawKeyValue(g, y, "Eta fix", buf);
    y += ROW_H;

    display::widgets::drawKeyValueColored(g, y, "Valido", fix.valid ? "SI" : "NO",
                                          fix.valid ? p.success : p.danger);
    y += ROW_H + 2;

    std::snprintf(buf, sizeof(buf), "%lu",
                  static_cast<unsigned long>(stats.charsProcessed));
    display::widgets::drawKeyValue(g, y, "Byte NMEA", buf);
    y += ROW_H;

    std::snprintf(buf, sizeof(buf), "%lu/%lu",
                  static_cast<unsigned long>(stats.fixesAccepted),
                  static_cast<unsigned long>(stats.fixesRejected));
    display::widgets::drawKeyValue(g, y, "Ok/scart", buf);
    y += ROW_H;

    std::snprintf(buf, sizeof(buf), "%lu",
                  static_cast<unsigned long>(stats.jumpsRejected));
    display::widgets::drawKeyValueColored(
        g, y, "Salti", buf, (stats.jumpsRejected > 0) ? p.warning : p.textPrimary);
}

// -----------------------------------------------------------------------------
// Page 4: system
// -----------------------------------------------------------------------------

void SensorScreen::drawSystem(LGFX_Sprite& g) {
    const display::Palette& p = display::theme();
    const core::SystemHealth h = core::SystemState::instance().health();
    const board::BootReport& boot = board::BoardDiagnostics::report();

    int16_t y = BODY_Y + 2;
    char buf[20];

    mem::formatBytes(buf, sizeof(buf), h.memory.heapFree);
    display::widgets::drawKeyValueColored(
        g, y, "RAM lib", buf,
        (h.memory.heapFree > 40000U) ? p.success : p.warning);
    y += ROW_H;

    mem::formatBytes(buf, sizeof(buf), h.memory.heapMinFree);
    display::widgets::drawKeyValue(g, y, "RAM min", buf);
    y += ROW_H;

    std::snprintf(buf, sizeof(buf), "%u %%",
                  mem::heapFragmentationPercent(h.memory));
    display::widgets::drawKeyValue(g, y, "Framm.", buf);
    y += ROW_H;

    if (h.memory.psramPresent) {
        mem::formatBytes(buf, sizeof(buf), h.memory.psramFree);
        display::widgets::drawKeyValue(g, y, "PSRAM lib", buf);
        y += ROW_H;
        mem::formatBytes(buf, sizeof(buf), h.memory.psramTotal);
        display::widgets::drawKeyValue(g, y, "PSRAM tot", buf);
    } else {
        display::widgets::drawKeyValueColored(g, y, "PSRAM", "assente", p.danger);
    }
    y += ROW_H;

    mem::formatBytes(buf, sizeof(buf), h.memory.flashSize);
    display::widgets::drawKeyValue(g, y, "Flash", buf);
    y += ROW_H;

    mem::formatBytes(buf, sizeof(buf), h.storageFreeBytes);
    display::widgets::drawKeyValueColored(
        g, y, "FS libero", buf,
        (h.storageUsedPct < 90) ? p.textPrimary : p.warning);
    y += ROW_H;

    std::snprintf(buf, sizeof(buf), "%u %%", h.storageUsedPct);
    display::widgets::drawKeyValue(g, y, "FS usato", buf);
    y += ROW_H + 2;

    std::snprintf(buf, sizeof(buf), "%lu MHz", static_cast<unsigned long>(h.cpuFreqMhz));
    display::widgets::drawKeyValue(g, y, "CPU", buf);
    y += ROW_H;

    std::snprintf(buf, sizeof(buf), "%lu s", static_cast<unsigned long>(h.uptimeSeconds));
    display::widgets::drawKeyValue(g, y, "Uptime", buf);
    y += ROW_H;

    std::snprintf(buf, sizeof(buf), "%.1f", static_cast<double>(h.fps));
    display::widgets::drawKeyValue(g, y, "FPS", buf);
    y += ROW_H;

    if (h.chipTemperatureValid) {
        // Explicitly labelled "chip": it is the die, not the air.
        std::snprintf(buf, sizeof(buf), "%.0f C",
                      static_cast<double>(h.chipTemperatureC));
        display::widgets::drawKeyValue(g, y, "T chip", buf);
        y += ROW_H;
    }

    display::widgets::drawKeyValueColored(
        g, y, "Reset", boot.resetReasonName,
        boot.resetWasAbnormal ? p.warning : p.textSecondary);
}

void SensorScreen::drawPageDots(LGFX_Sprite& g) {
    const display::Palette& p = display::theme();
    const uint8_t count = static_cast<uint8_t>(Page::Count);
    const int16_t cx = SCREEN_W / 2;
    for (uint8_t i = 0; i < count; ++i) {
        const int16_t x = static_cast<int16_t>(cx - (count - 1) * 4 + i * 8);
        g.fillCircle(x, SCREEN_H - 5, 2,
                     (i == static_cast<uint8_t>(page_)) ? p.accent : p.textDisabled);
    }
}

void SensorScreen::draw(LGFX_Sprite& g) {
    display::widgets::drawTitle(g, title(), accentColor());

    switch (page_) {
        case Page::Imu:    drawImu(g);    break;
        case Page::Gps:    drawGps(g);    break;
        case Page::System: drawSystem(g); break;
        case Page::Environment:
        default:           drawEnvironment(g); break;
    }

    drawPageDots(g);
}

}  // namespace ui
}  // namespace ts
