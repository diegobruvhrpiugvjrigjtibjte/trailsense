#include "ui/WiFiScreen.h"

#include <Arduino.h>

#include <cstdio>
#include <cstring>

#include "Config.h"
#include "core/SystemState.h"
#include "display/Fonts.h"
#include "display/Icons.h"
#include "display/Theme.h"
#include "display/Widgets.h"
#include "storage/SettingsStorage.h"
#include "ui/KeyboardScreen.h"
#include "ui/ScreenManager.h"
#include "utils/TimeUtils.h"
#include "wifi/TimeSyncManager.h"
#include "wifi/WiFiManager.h"

namespace ts {
namespace ui {
namespace {

using display::layout::BODY_Y;
using display::layout::SCREEN_H;
using display::layout::SCREEN_W;

constexpr int16_t ROW_H    = 10;
constexpr int16_t LIST_ROW = 14;

const char* actionLabel(uint8_t index, bool radioOn) {
    switch (index) {
        case 0:  return radioOn ? "Spegni Wi-Fi" : "Accendi Wi-Fi";
        case 1:  return "Cerca reti";
        case 2:  return "Sincronizza ora";
        case 3:  return "Disconnetti";
        case 4:  return "Dimentica rete";
        case 5:  return "Dimentica tutte";
        default: return "-";
    }
}

}  // namespace

const char* WiFiScreen::title() const {
    switch (view_) {
        case View::Networks: return "RETI";
        case View::Actions:  return "AZIONI";
        case View::Status:
        default:             return "WI-FI";
    }
}

uint16_t WiFiScreen::accentColor() const {
    return display::theme().accent;
}

void WiFiScreen::onEnter(void* arg) {
    (void)arg;
    refreshScan();
    confirmForgetAll_ = false;
    markDirty();
}

void WiFiScreen::refreshScan() {
    networkCount_ = net::WiFiManager::instance().scanResults(
        networks_, config::WIFI_MAX_SCAN_RESULTS);
    if (networkIndex_ >= networkCount_) {
        networkIndex_ = (networkCount_ > 0) ? static_cast<uint8_t>(networkCount_ - 1) : 0;
    }
    if (networkIndex_ < firstVisible_) {
        firstVisible_ = networkIndex_;
    } else if (networkCount_ > VISIBLE_ROWS &&
               networkIndex_ >= firstVisible_ + VISIBLE_ROWS) {
        firstVisible_ = static_cast<uint8_t>(networkIndex_ - VISIBLE_ROWS + 1);
    }
}

void WiFiScreen::update(uint32_t nowMs, float dtSeconds) {
    (void)dtSeconds;
    auto& wifi = net::WiFiManager::instance();

    // A scan finishing is asynchronous, so pick the results up here.
    if (!wifi.isScanning() && networkCount_ == 0) {
        refreshScan();
    }
    if (nowMs - lastPaintMs_ >= tickIntervalMs()) {
        lastPaintMs_ = nowMs;
        if (wifi.isScanning() || wifi.status().state == net::WiFiState::Connecting) {
            refreshScan();
        }
        markDirty();
    }
}

// -----------------------------------------------------------------------------
// Connecting
// -----------------------------------------------------------------------------

void WiFiScreen::onPasswordEntered(void* context, const char* text, bool accepted) {
    auto* self = static_cast<WiFiScreen*>(context);
    if (self == nullptr || !accepted) {
        return;
    }
    // The password goes straight into WiFiManager and is never retained here.
    net::WiFiManager::instance().connect(self->pendingSsid_, text, true);
    ScreenManager::instance().showToast("Connessione...", display::theme().info, 2000);
    self->markDirty();
}

void WiFiScreen::connectSelected() {
    if (networkIndex_ >= networkCount_) {
        return;
    }
    const net::WiFiNetwork& net = networks_[networkIndex_];
    auto& wifi = net::WiFiManager::instance();

    std::strncpy(pendingSsid_, net.ssid, sizeof(pendingSsid_) - 1);
    pendingSsid_[sizeof(pendingSsid_) - 1] = '\0';

    if (!net.secured) {
        wifi.connect(pendingSsid_, nullptr, true);
        ScreenManager::instance().showToast("Connessione...", display::theme().info);
        return;
    }
    if (net.saved) {
        // Already known: reuse the stored password rather than asking again.
        wifi.connectSaved(pendingSsid_);
        ScreenManager::instance().showToast("Connessione...", display::theme().info);
        return;
    }

    KeyboardRequest request;
    request.title     = "PASSWORD";
    request.initial   = "";
    request.maxLength = 63;
    request.password  = true;   // masked on screen
    request.callback  = &WiFiScreen::onPasswordEntered;
    request.context   = this;

    KeyboardScreen::configure(request);
    ScreenManager::instance().push(ScreenId::Keyboard);
}

void WiFiScreen::runAction(Action action) {
    auto& wifi = net::WiFiManager::instance();
    auto& screens = ScreenManager::instance();
    const display::Palette& p = display::theme();
    auto& settings = storage::SettingsStorage::instance();

    switch (action) {
        case Action::ToggleRadio:
            if (wifi.isEnabled()) {
                wifi.requestDisable();
                settings.mutableSettings().wifiEnabled = 0;
                screens.showToast("Wi-Fi spento", p.textSecondary);
            } else {
                wifi.requestEnable();
                settings.mutableSettings().wifiEnabled = 1;
                screens.showToast("Wi-Fi acceso", p.success);
            }
            settings.markDirty();
            break;

        case Action::Scan:
            if (wifi.startScan()) {
                networkCount_ = 0;
                view_ = View::Networks;
                screens.showToast("Scansione...", p.info);
            } else {
                screens.showToast("Scansione fallita", p.danger, 2500);
            }
            break;

        case Action::SyncTime:
            if (!wifi.isConnected()) {
                screens.showToast("Serve una connessione", p.warning, 2500);
            } else if (net::TimeSyncManager::instance().requestSync()) {
                screens.showToast("Sincronizzo...", p.info);
            } else {
                screens.showToast("Sync non avviata", p.danger, 2500);
            }
            break;

        case Action::Disconnect:
            wifi.disconnect();
            screens.showToast("Disconnesso", p.textSecondary);
            break;

        case Action::ForgetCurrent: {
            const net::WiFiStatus st = wifi.status();
            if (st.ssid[0] == '\0') {
                screens.showToast("Nessuna rete", p.warning);
            } else if (wifi.forgetNetwork(st.ssid)) {
                screens.showToast("Rete dimenticata", p.warning);
                refreshScan();
            } else {
                screens.showToast("Non era salvata", p.textSecondary);
            }
            break;
        }

        case Action::ForgetAll:
            confirmForgetAll_ = true;
            confirmSelected_  = false;
            break;

        default:
            break;
    }
    markDirty();
}

// -----------------------------------------------------------------------------
// Input
// -----------------------------------------------------------------------------

bool WiFiScreen::handleInput(const input::InputEvent& event) {
    if (!input::isActionable(event.type)) {
        return false;
    }

    if (confirmForgetAll_) {
        switch (event.button) {
            case input::Button::Up:
            case input::Button::Down:
                confirmSelected_ = !confirmSelected_;
                break;
            case input::Button::Ok:
                if (confirmSelected_) {
                    net::WiFiManager::instance().forgetAllNetworks();
                    ScreenManager::instance().showToast("Tutte dimenticate",
                                                        display::theme().warning);
                    refreshScan();
                }
                confirmForgetAll_ = false;
                break;
            case input::Button::Left:
                confirmForgetAll_ = false;
                break;
            default:
                break;
        }
        markDirty();
        return true;
    }

    switch (event.button) {
        case input::Button::Right:
            view_ = static_cast<View>((static_cast<uint8_t>(view_) + 1) %
                                      static_cast<uint8_t>(View::Count));
            markDirty();
            return true;

        case input::Button::Up:
            if (view_ == View::Networks && networkCount_ > 0) {
                networkIndex_ =
                    static_cast<uint8_t>((networkIndex_ + networkCount_ - 1) % networkCount_);
            } else if (view_ == View::Actions) {
                actionIndex_ = static_cast<uint8_t>(
                    (actionIndex_ + static_cast<uint8_t>(Action::Count) - 1) %
                    static_cast<uint8_t>(Action::Count));
            }
            break;

        case input::Button::Down:
            if (view_ == View::Networks && networkCount_ > 0) {
                networkIndex_ = static_cast<uint8_t>((networkIndex_ + 1) % networkCount_);
            } else if (view_ == View::Actions) {
                actionIndex_ = static_cast<uint8_t>(
                    (actionIndex_ + 1) % static_cast<uint8_t>(Action::Count));
            }
            break;

        case input::Button::Ok:
            if (view_ == View::Networks) {
                connectSelected();
            } else if (view_ == View::Actions) {
                runAction(static_cast<Action>(actionIndex_));
            } else {
                view_ = View::Actions;
            }
            markDirty();
            return true;

        default:
            return false;
    }

    if (view_ == View::Networks) {
        if (networkIndex_ < firstVisible_) {
            firstVisible_ = networkIndex_;
        } else if (networkIndex_ >= firstVisible_ + VISIBLE_ROWS) {
            firstVisible_ = static_cast<uint8_t>(networkIndex_ - VISIBLE_ROWS + 1);
        }
    }
    markDirty();
    return true;
}

// -----------------------------------------------------------------------------
// Drawing
// -----------------------------------------------------------------------------

void WiFiScreen::drawStatus(LGFX_Sprite& g) {
    const display::Palette& p = display::theme();
    const net::WiFiStatus st = net::WiFiManager::instance().status();
    auto& sync = net::TimeSyncManager::instance();

    int16_t y = BODY_Y + 2;
    char buf[24];

    uint16_t stateColor = p.textSecondary;
    if (st.state == net::WiFiState::Connected) {
        stateColor = p.success;
    } else if (st.state == net::WiFiState::Failed) {
        stateColor = p.danger;
    } else if (st.state == net::WiFiState::Connecting ||
               st.state == net::WiFiState::Scanning) {
        stateColor = p.warning;
    }
    display::widgets::drawKeyValueColored(g, y, "Stato",
                                          net::wifiStateName(st.state), stateColor);
    y += ROW_H;

    if (st.ssid[0] != '\0') {
        char ssidBuf[14];
        display::widgets::fitText(ssidBuf, sizeof(ssidBuf), st.ssid, 12);
        display::widgets::drawCenteredTiny(g, y, ssidBuf, p.textPrimary);
        y += ROW_H;
    }

    if (st.isConnected()) {
        display::widgets::drawCenteredTiny(g, y, st.ip, p.info);
        y += ROW_H;

        std::snprintf(buf, sizeof(buf), "%d dBm", static_cast<int>(st.rssi));
        display::widgets::drawKeyValue(g, y, "Segnale", buf);
        y += ROW_H;

        // Signal bars, drawn rather than described.
        display::icons::wifi(g, SCREEN_W / 2 - 4, y, p.success, st.bars());
        y += 12;
    }

    std::snprintf(buf, sizeof(buf), "%u", st.savedNetworks);
    display::widgets::drawKeyValue(g, y, "Salvate", buf);
    y += ROW_H;

    std::snprintf(buf, sizeof(buf), "%u", networkCount_);
    display::widgets::drawKeyValue(g, y, "Trovate", buf);
    y += ROW_H + 2;

    // --- Time ----------------------------------------------------------------
    display::widgets::drawSectionHeader(g, y, "ORA");
    y += 11;

    display::widgets::drawKeyValue(g, y, "Sorgente",
                                   timeutil::sourceName(timeutil::status().source));
    y += ROW_H;

    char clock[12];
    timeutil::formatClockSeconds(clock, sizeof(clock), true, true);
    display::widgets::drawKeyValue(g, y, "Locale", clock);
    y += ROW_H;

    const char* syncText = "mai";
    uint16_t syncColor = p.textDisabled;
    switch (sync.state()) {
        case net::TimeSyncManager::State::Synced:
            syncText  = "OK";
            syncColor = p.success;
            break;
        case net::TimeSyncManager::State::Waiting:
            syncText  = "in corso";
            syncColor = p.warning;
            break;
        case net::TimeSyncManager::State::Failed:
            syncText  = "fallita";
            syncColor = p.danger;
            break;
        default:
            break;
    }
    display::widgets::drawKeyValueColored(g, y, "NTP", syncText, syncColor);
    y += ROW_H;

    if (st.lastError[0] != '\0') {
        display::widgets::drawCenteredTiny(g, SCREEN_H - 10, st.lastError, p.danger);
    } else {
        display::widgets::drawCenteredTiny(g, SCREEN_H - 10, "DESTRA per le reti",
                                           p.textDisabled);
    }
}

void WiFiScreen::drawNetworks(LGFX_Sprite& g) {
    const display::Palette& p = display::theme();
    auto& wifi = net::WiFiManager::instance();

    if (!wifi.isEnabled()) {
        display::widgets::drawEmptyState(g, BODY_Y, SCREEN_H - BODY_Y - 12,
                                         "Wi-Fi spento", "accendilo in Azioni");
        return;
    }
    if (wifi.isScanning()) {
        display::widgets::drawSpinner(g, SCREEN_W / 2, BODY_Y + 40, 10,
                                      millis() / 4U, p.accent);
        display::widgets::drawCenteredTiny(g, BODY_Y + 58, "scansione...",
                                           p.textSecondary);
        return;
    }
    if (networkCount_ == 0) {
        display::widgets::drawEmptyState(g, BODY_Y, SCREEN_H - BODY_Y - 12,
                                         "Nessuna rete", "avvia una scansione");
        return;
    }

    int16_t y = BODY_Y + 1;
    char secondary[8];

    for (uint8_t slot = 0; slot < VISIBLE_ROWS; ++slot) {
        const uint8_t index = static_cast<uint8_t>(firstVisible_ + slot);
        if (index >= networkCount_) {
            break;
        }
        const int16_t rowY = static_cast<int16_t>(y + slot * LIST_ROW);
        if (rowY + LIST_ROW > SCREEN_H - 12) {
            break;
        }

        const net::WiFiNetwork& net = networks_[index];
        std::snprintf(secondary, sizeof(secondary), "%u", net.bars());
        display::widgets::drawListRow(g, rowY, LIST_ROW - 1, net.ssid, secondary,
                                      index == networkIndex_,
                                      net.saved ? p.success : accentColor());

        // Padlock on secured networks, so the user knows a password is coming.
        if (net.secured) {
            display::icons::lock(g, SCREEN_W - 22, rowY + 2,
                                 (index == networkIndex_) ? p.textPrimary
                                                          : p.textDisabled);
        }
    }

    display::widgets::drawScrollbar(g, SCREEN_W - display::layout::SCROLLBAR_W - 1, y,
                                    SCREEN_H - y - 12, networkCount_, VISIBLE_ROWS,
                                    firstVisible_);

    display::widgets::drawCenteredTiny(g, SCREEN_H - 10, "OK per connettere",
                                       p.textDisabled);
}

void WiFiScreen::drawActions(LGFX_Sprite& g) {
    const display::Palette& p = display::theme();
    const bool radioOn = net::WiFiManager::instance().isEnabled();

    int16_t y = BODY_Y + 3;
    for (uint8_t i = 0; i < static_cast<uint8_t>(Action::Count); ++i) {
        const bool destructive = (i >= static_cast<uint8_t>(Action::ForgetCurrent));
        display::widgets::drawListRow(g, y, LIST_ROW + 1, actionLabel(i, radioOn),
                                      nullptr, i == actionIndex_,
                                      destructive ? p.danger : accentColor());
        y += LIST_ROW + 2;
    }

    display::widgets::drawCenteredTiny(g, SCREEN_H - 10, "OK per eseguire",
                                       p.textDisabled);
}

void WiFiScreen::draw(LGFX_Sprite& g) {
    display::widgets::drawTitle(g, title(), accentColor());

    switch (view_) {
        case View::Networks: drawNetworks(g); break;
        case View::Actions:  drawActions(g);  break;
        case View::Status:
        default:             drawStatus(g);   break;
    }

    if (confirmForgetAll_) {
        display::widgets::drawConfirmDialog(g, "DIMENTICARE?", "Cancella tutte",
                                            "le password salvate", "CANCELLA",
                                            "ANNULLA", confirmSelected_, true);
    }
}

}  // namespace ui
}  // namespace ts
