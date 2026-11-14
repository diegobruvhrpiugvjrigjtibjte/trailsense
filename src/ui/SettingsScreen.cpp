#include "ui/SettingsScreen.h"

#include <Arduino.h>

#include <cstdio>
#include <cstring>

#include "Config.h"
#include "core/SystemState.h"
#include "display/DisplayManager.h"
#include "display/Fonts.h"
#include "display/Theme.h"
#include "display/Widgets.h"
#include "navigation/NavigationTypes.h"
#include "sensors/Barometry.h"
#include "storage/SettingsStorage.h"
#include "ui/KeyboardScreen.h"
#include "ui/ScreenManager.h"
#include "ui/StatusBar.h"
#include "utils/Logger.h"
#include "utils/MathUtils.h"
#include "utils/TimeUtils.h"
#include "wifi/TimeSyncManager.h"

namespace ts {
namespace ui {
namespace {

using display::layout::BODY_Y;
using display::layout::SCREEN_H;
using display::layout::SCREEN_W;

constexpr int16_t ROW_H     = 13;
constexpr int16_t SECTION_H = 11;

storage::Settings& settings() {
    return storage::SettingsStorage::instance().mutableSettings();
}

const char* themeName(uint8_t mode) {
    return display::themeModeName(static_cast<display::ThemeMode>(mode));
}

}  // namespace

uint16_t SettingsScreen::accentColor() const {
    return display::theme().graphLine;
}

bool SettingsScreen::isSection(Item item) {
    switch (item) {
        case Item::SectionDisplay:
        case Item::SectionTime:
        case Item::SectionSensors:
        case Item::SectionGps:
        case Item::SectionRecording:
        case Item::SectionNavigation:
        case Item::SectionSystem:
        case Item::SectionWeb:
            return true;
        default:
            return false;
    }
}

const char* SettingsScreen::label(Item item) {
    switch (item) {
        case Item::SectionDisplay:    return "SCHERMO";
        case Item::Brightness:        return "Luminosita";
        case Item::Theme:             return "Tema";
        case Item::Rotation:          return "Rotazione";
        case Item::DimTimeout:        return "Attenua dopo";
        case Item::OffTimeout:        return "Spegni dopo";

        case Item::SectionTime:       return "ORA";
        case Item::ClockFormat:       return "Formato ora";
        case Item::DateFormat:        return "Formato data";
        case Item::Timezone:          return "Fuso orario";

        case Item::SectionSensors:    return "SENSORI";
        case Item::EnvEnabled:        return "Ambiente";
        case Item::TempOffset:        return "Offset temp";
        case Item::SeaLevel:          return "QNH";
        case Item::ImuEnabled:        return "IMU";
        case Item::BatteryEnabled:    return "Batteria";

        case Item::SectionGps:        return "GPS";
        case Item::MinSatellites:     return "Sat minimi";
        case Item::MaxHdop:           return "HDOP max";
        case Item::GpsRate:           return "Frequenza";

        case Item::SectionRecording:  return "REGISTRAZIONE";
        case Item::TrackMinDistance:  return "Dist minima";
        case Item::TrackMinInterval:  return "Interv min";

        case Item::SectionNavigation: return "NAVIGAZIONE";
        case Item::MapOrientation:    return "Mappa";
        case Item::HeadingMinSpeed:   return "Vel. min direz.";

        case Item::SectionSystem:     return "SISTEMA";
        case Item::WifiEnabled:       return "Wi-Fi";
        case Item::WifiOffRecording:  return "Off in reg.";
        case Item::LogLevel:          return "Log";
        case Item::ResetDefaults:     return "Ripristina";

        case Item::SectionWeb:        return "TASTIERA/VEL. WEB";
        case Item::WebSsid:           return "Rete";
        case Item::WebPassword:       return "Password";
        case Item::WebUrl:            return "Indirizzo";

        default:                      return "-";
    }
}

void SettingsScreen::valueText(Item item, char* out, size_t outSize) const {
    if (out == nullptr || outSize == 0) {
        return;
    }
    out[0] = '\0';
    const storage::Settings& s = storage::SettingsStorage::instance().settings();

    switch (item) {
        case Item::Brightness:
            std::snprintf(out, outSize, "%u%%", s.brightness);
            break;
        case Item::Theme:
            std::snprintf(out, outSize, "%s", themeName(s.themeMode));
            break;
        case Item::Rotation:
            std::snprintf(out, outSize, "%u", s.rotation);
            break;
        case Item::DimTimeout:
            if (s.dimAfterMs == 0) {
                std::snprintf(out, outSize, "mai");
            } else {
                std::snprintf(out, outSize, "%lus",
                              static_cast<unsigned long>(s.dimAfterMs / 1000U));
            }
            break;
        case Item::OffTimeout:
            if (s.offAfterMs == 0) {
                std::snprintf(out, outSize, "mai");
            } else {
                std::snprintf(out, outSize, "%lus",
                              static_cast<unsigned long>(s.offAfterMs / 1000U));
            }
            break;

        case Item::ClockFormat:
            std::snprintf(out, outSize, "%s", s.use24h ? "24h" : "12h");
            break;
        case Item::DateFormat:
            switch (static_cast<timeutil::DateFormat>(s.dateFormat)) {
                case timeutil::DateFormat::MDY: std::snprintf(out, outSize, "MM/GG"); break;
                case timeutil::DateFormat::YMD: std::snprintf(out, outSize, "AAAA-MM"); break;
                default:                        std::snprintf(out, outSize, "GG/MM"); break;
            }
            break;
        case Item::Timezone: {
            // Only the first token fits; the whole POSIX string is far too long.
            char zone[10];
            size_t i = 0;
            while (i < sizeof(zone) - 1 && s.timezone[i] != '\0' &&
                   s.timezone[i] != ',' && i < 8) {
                zone[i] = s.timezone[i];
                ++i;
            }
            zone[i] = '\0';
            std::snprintf(out, outSize, "%s", zone);
            break;
        }

        case Item::EnvEnabled:
            std::snprintf(out, outSize, "%s", s.envEnabled ? "ON" : "OFF");
            break;
        case Item::TempOffset:
            std::snprintf(out, outSize, "%+.1fC",
                          static_cast<double>(s.temperatureOffsetC));
            break;
        case Item::SeaLevel:
            if (s.seaLevelPa > 0.0f) {
                std::snprintf(out, outSize, "%.0f", static_cast<double>(
                                                        baro::paToHpa(s.seaLevelPa)));
            } else {
                std::snprintf(out, outSize, "auto");
            }
            break;
        case Item::ImuEnabled:
            std::snprintf(out, outSize, "%s", s.imuEnabled ? "ON" : "OFF");
            break;
        case Item::BatteryEnabled:
            std::snprintf(out, outSize, "%s", s.batteryEnabled ? "ON" : "OFF");
            break;

        case Item::MinSatellites:
            std::snprintf(out, outSize, "%u", s.gpsMinSatellites);
            break;
        case Item::MaxHdop:
            std::snprintf(out, outSize, "%.1f", static_cast<double>(s.gpsMaxHdop));
            break;
        case Item::GpsRate:
            std::snprintf(out, outSize, "%uHz", s.gpsUpdateRateHz);
            break;

        case Item::TrackMinDistance:
            std::snprintf(out, outSize, "%.0fm", static_cast<double>(s.trackMinDistanceM));
            break;
        case Item::TrackMinInterval:
            std::snprintf(out, outSize, "%.1fs",
                          static_cast<double>(s.trackMinIntervalMs) / 1000.0);
            break;

        case Item::MapOrientation:
            std::snprintf(out, outSize, "%s",
                          (s.mapOrientation == 0) ? "Nord" : "Direz.");
            break;
        case Item::HeadingMinSpeed:
            std::snprintf(out, outSize, "%.1f m/s",
                          static_cast<double>(s.headingMinSpeedMs));
            break;

        case Item::WifiEnabled:
            std::snprintf(out, outSize, "%s", s.wifiEnabled ? "ON" : "OFF");
            break;
        case Item::WifiOffRecording:
            std::snprintf(out, outSize, "%s", s.wifiOffWhileRecording ? "SI" : "NO");
            break;
        case Item::LogLevel:
            std::snprintf(out, outSize, "%u", s.logLevel);
            break;
        case Item::ResetDefaults:
            std::snprintf(out, outSize, "OK");
            break;

        // The actual values do not fit this column - drawListRow() does not
        // truncate the value side, only the label - so these show a prompt
        // instead; activate() (OK) reveals the real value as a toast, which
        // has room for it.
        case Item::WebSsid:
        case Item::WebPassword:
        case Item::WebUrl:
            std::snprintf(out, outSize, "OK>");
            break;

        default:
            break;
    }
}

// -----------------------------------------------------------------------------
// Editing
// -----------------------------------------------------------------------------

void SettingsScreen::adjust(Item item, int8_t direction) {
    storage::Settings& s = settings();
    auto& store = storage::SettingsStorage::instance();
    const int step = direction;

    switch (item) {
        case Item::Brightness:
            s.brightness = static_cast<uint8_t>(
                math::clamp<int>(static_cast<int>(s.brightness) + step * 5, 5, 100));
            // Applied immediately: a brightness slider you cannot see the
            // effect of is not a slider.
            display::DisplayManager::instance().setUserBrightness(s.brightness);
            break;

        case Item::Theme:
            s.themeMode = static_cast<uint8_t>(
                (s.themeMode + static_cast<uint8_t>(direction > 0 ? 1 : 2)) % 3);
            display::setThemeMode(static_cast<display::ThemeMode>(s.themeMode));
            StatusBar::invalidate();
            break;

        case Item::Rotation:
            s.rotation = static_cast<uint8_t>((s.rotation + (direction > 0 ? 1 : 3)) % 4);
            display::DisplayManager::instance().setRotation(s.rotation);
            ScreenManager::instance().requestRedraw();
            break;

        case Item::DimTimeout: {
            int32_t seconds = static_cast<int32_t>(s.dimAfterMs / 1000U) + step * 15;
            seconds = math::clamp<int32_t>(seconds, 0, 600);
            s.dimAfterMs = static_cast<uint32_t>(seconds) * 1000U;
            break;
        }
        case Item::OffTimeout: {
            int32_t seconds = static_cast<int32_t>(s.offAfterMs / 1000U) + step * 30;
            seconds = math::clamp<int32_t>(seconds, 0, 1800);
            s.offAfterMs = static_cast<uint32_t>(seconds) * 1000U;
            break;
        }

        case Item::ClockFormat:
            s.use24h = s.use24h ? 0 : 1;
            break;
        case Item::DateFormat:
            s.dateFormat = static_cast<uint8_t>((s.dateFormat + 1) % 3);
            break;

        case Item::EnvEnabled:
            // Takes effect at the next boot, like every other item in this
            // section: initSensors() only reads Settings once, at startup.
            s.envEnabled = s.envEnabled ? 0 : 1;
            break;
        case Item::TempOffset: {
            float offset = s.temperatureOffsetC + static_cast<float>(step) * 0.1f;
            s.temperatureOffsetC = math::clamp(offset, -15.0f, 15.0f);
            break;
        }
        case Item::SeaLevel: {
            if (s.seaLevelPa <= 0.0f) {
                s.seaLevelPa = baro::ISA_SEA_LEVEL_PA;
            }
            float pa = s.seaLevelPa + static_cast<float>(step) * 10.0f;
            s.seaLevelPa = math::clamp(pa, 90000.0f, 110000.0f);
            break;
        }
        case Item::ImuEnabled:
            s.imuEnabled = s.imuEnabled ? 0 : 1;
            break;
        case Item::BatteryEnabled:
            s.batteryEnabled = s.batteryEnabled ? 0 : 1;
            break;

        case Item::MinSatellites:
            s.gpsMinSatellites = static_cast<uint8_t>(
                math::clamp<int>(static_cast<int>(s.gpsMinSatellites) + step, 3, 12));
            break;
        case Item::MaxHdop:
            s.gpsMaxHdop = math::clamp(s.gpsMaxHdop + static_cast<float>(step) * 0.5f,
                                       1.0f, 20.0f);
            break;
        case Item::GpsRate: {
            // Only 1, 2 and 5 Hz; the driver refuses anything else, and the
            // module may refuse even these - the value shown reflects what was
            // actually acknowledged.
            const uint8_t rates[3] = {1, 2, 5};
            uint8_t index = 0;
            for (uint8_t i = 0; i < 3; ++i) {
                if (rates[i] == s.gpsUpdateRateHz) {
                    index = i;
                    break;
                }
            }
            index = static_cast<uint8_t>((index + (direction > 0 ? 1 : 2)) % 3);
            s.gpsUpdateRateHz = rates[index];
            break;
        }

        case Item::TrackMinDistance:
            s.trackMinDistanceM = math::clamp(
                s.trackMinDistanceM + static_cast<float>(step), 1.0f, 50.0f);
            break;
        case Item::TrackMinInterval: {
            int32_t ms = static_cast<int32_t>(s.trackMinIntervalMs) + step * 500;
            s.trackMinIntervalMs = static_cast<uint32_t>(
                math::clamp<int32_t>(ms, 500, 30000));
            break;
        }

        case Item::MapOrientation:
            s.mapOrientation = s.mapOrientation ? 0 : 1;
            break;
        case Item::HeadingMinSpeed:
            // 0.3 m/s (a very slow, deliberate step) up to 3.0 m/s (a jog).
            // Applied at the next boot, like the other GPS/sensor thresholds
            // on this screen - see AppController::initGps()/initSensors().
            s.headingMinSpeedMs = math::clamp(
                s.headingMinSpeedMs + static_cast<float>(step) * 0.1f, 0.3f, 3.0f);
            break;

        case Item::WifiEnabled:
            s.wifiEnabled = s.wifiEnabled ? 0 : 1;
            break;
        case Item::WifiOffRecording:
            s.wifiOffWhileRecording = s.wifiOffWhileRecording ? 0 : 1;
            break;
        case Item::LogLevel:
            s.logLevel = static_cast<uint8_t>(
                math::clamp<int>(static_cast<int>(s.logLevel) + step, 0, 5));
            log::setRuntimeLevel(static_cast<log::Level>(s.logLevel));
            break;

        default:
            return;
    }

    store.markDirty();
    markDirty();
}

void SettingsScreen::onTimezoneEntered(void* context, const char* text, bool accepted) {
    auto* self = static_cast<SettingsScreen*>(context);
    if (self == nullptr || !accepted || text == nullptr || text[0] == '\0') {
        return;
    }
    storage::Settings& s = settings();
    std::strncpy(s.timezone, text, sizeof(s.timezone) - 1);
    s.timezone[sizeof(s.timezone) - 1] = '\0';

    net::TimeSyncManager::instance().applyTimezone(s.timezone);
    storage::SettingsStorage::instance().markDirty();
    ScreenManager::instance().showToast("Fuso applicato", display::theme().success);
    self->markDirty();
}

void SettingsScreen::activate(Item item) {
    switch (item) {
        case Item::Timezone: {
            KeyboardRequest request;
            request.title     = "TZ POSIX";
            request.initial   = storage::SettingsStorage::instance().settings().timezone;
            request.maxLength = 40;
            request.callback  = &SettingsScreen::onTimezoneEntered;
            request.context   = this;
            KeyboardScreen::configure(request);
            ScreenManager::instance().push(ScreenId::Keyboard);
            break;
        }
        case Item::ResetDefaults:
            confirmReset_    = true;
            confirmSelected_ = false;
            break;
        // Fixed values, nothing to adjust: the row itself has no room for
        // them (see valueText()), so OK reveals the real value as a toast.
        case Item::WebSsid: {
            char msg[28];
            std::snprintf(msg, sizeof(msg), "Rete: %s", config::WEB_AP_SSID);
            ScreenManager::instance().showToast(msg, display::theme().info, 3000);
            break;
        }
        case Item::WebPassword: {
            char msg[28];
            std::snprintf(msg, sizeof(msg), "Password: %s", config::WEB_AP_PASSWORD);
            ScreenManager::instance().showToast(msg, display::theme().info, 3000);
            break;
        }
        case Item::WebUrl: {
            char msg[28];
            std::snprintf(msg, sizeof(msg), "Apri: %s", config::WEB_AP_URL);
            ScreenManager::instance().showToast(msg, display::theme().info, 3000);
            break;
        }
        default:
            editing_ = true;   // numeric or enum: enter edit mode
            break;
    }
    markDirty();
}

// -----------------------------------------------------------------------------
// Navigation
// -----------------------------------------------------------------------------

void SettingsScreen::moveSelection(int8_t direction) {
    const uint8_t total = static_cast<uint8_t>(Item::Count);
    uint8_t index = selected_;

    // Skip section headers: they are labels, not choices.
    for (uint8_t guard = 0; guard < total; ++guard) {
        index = static_cast<uint8_t>((index + (direction > 0 ? 1 : total - 1)) % total);
        if (!isSection(static_cast<Item>(index))) {
            break;
        }
    }
    selected_ = index;

    // Keep the highlighted row, and its section header where possible, visible.
    if (selected_ < firstVisible_ + 1) {
        firstVisible_ = (selected_ > 0) ? static_cast<uint8_t>(selected_ - 1) : 0;
    } else if (selected_ >= firstVisible_ + VISIBLE_ROWS - 1) {
        firstVisible_ = static_cast<uint8_t>(selected_ - VISIBLE_ROWS + 2);
    }
    if (firstVisible_ + VISIBLE_ROWS > total) {
        firstVisible_ = static_cast<uint8_t>(total - VISIBLE_ROWS);
    }
}

void SettingsScreen::onEnter(void* arg) {
    (void)arg;
    editing_      = false;
    confirmReset_ = false;
    markDirty();
}

void SettingsScreen::onExit() {
    // Commit immediately rather than waiting out the debounce: the user has
    // finished, and a reboot before the timer fires would lose the change.
    storage::SettingsStorage::instance().save();
}

bool SettingsScreen::handleInput(const input::InputEvent& event) {
    if (!input::isActionable(event.type)) {
        return false;
    }

    if (confirmReset_) {
        switch (event.button) {
            case input::Button::Up:
            case input::Button::Down:
                confirmSelected_ = !confirmSelected_;
                break;
            case input::Button::Ok:
                if (confirmSelected_) {
                    storage::SettingsStorage::instance().resetToDefaults();
                    const storage::Settings& s =
                        storage::SettingsStorage::instance().settings();
                    display::setThemeMode(static_cast<display::ThemeMode>(s.themeMode));
                    display::DisplayManager::instance().setUserBrightness(s.brightness);
                    StatusBar::invalidate();
                    ScreenManager::instance().showToast("Ripristinate",
                                                        display::theme().warning);
                }
                confirmReset_ = false;
                break;
            case input::Button::Left:
                confirmReset_ = false;
                break;
            default:
                break;
        }
        markDirty();
        return true;
    }

    const Item item = static_cast<Item>(selected_);

    if (editing_) {
        switch (event.button) {
            case input::Button::Up:
                adjust(item, +1);
                break;
            case input::Button::Down:
                adjust(item, -1);
                break;
            case input::Button::Ok:
            case input::Button::Left:
            case input::Button::Right:
                editing_ = false;
                storage::SettingsStorage::instance().save();
                break;
            default:
                break;
        }
        markDirty();
        return true;
    }

    switch (event.button) {
        case input::Button::Up:
            moveSelection(-1);
            break;
        case input::Button::Down:
            moveSelection(+1);
            break;
        case input::Button::Ok:
        case input::Button::Right:
            activate(item);
            return true;
        default:
            return false;
    }

    markDirty();
    return true;
}

// -----------------------------------------------------------------------------
// Drawing
// -----------------------------------------------------------------------------

void SettingsScreen::draw(LGFX_Sprite& g) {
    const display::Palette& p = display::theme();
    display::widgets::drawTitle(g, title(), accentColor());

    int16_t y = BODY_Y + 1;
    char value[16];

    for (uint8_t slot = 0; slot < VISIBLE_ROWS; ++slot) {
        const uint8_t index = static_cast<uint8_t>(firstVisible_ + slot);
        if (index >= static_cast<uint8_t>(Item::Count)) {
            break;
        }
        const Item item = static_cast<Item>(index);

        if (isSection(item)) {
            if (y + SECTION_H > SCREEN_H - 10) {
                break;
            }
            display::widgets::drawSectionHeader(g, y + 2, label(item));
            y += SECTION_H;
            continue;
        }

        if (y + ROW_H > SCREEN_H - 10) {
            break;
        }

        valueText(item, value, sizeof(value));
        const bool selected = (index == selected_);
        const bool destructive = (item == Item::ResetDefaults);

        display::widgets::drawListRow(g, y, ROW_H - 1, label(item), value, selected,
                                      destructive ? p.danger
                                                  : (editing_ && selected ? p.warning
                                                                          : accentColor()));
        y += ROW_H;
    }

    display::widgets::drawScrollbar(g, SCREEN_W - display::layout::SCROLLBAR_W - 1,
                                    BODY_Y + 1, SCREEN_H - BODY_Y - 12,
                                    static_cast<uint8_t>(Item::Count), VISIBLE_ROWS,
                                    firstVisible_);

    display::widgets::drawCenteredTiny(
        g, SCREEN_H - 9, editing_ ? "SU/GIU modifica, OK ok" : "OK per modificare",
        editing_ ? p.warning : p.textDisabled);

    if (confirmReset_) {
        display::widgets::drawConfirmDialog(g, "RIPRISTINO", "Tutte le impostazioni",
                                            "tornano ai default", "RIPRISTINA",
                                            "ANNULLA", confirmSelected_, true);
    }
}

}  // namespace ui
}  // namespace ts
