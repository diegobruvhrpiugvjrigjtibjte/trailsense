/**
 * @file WiFiScreen.h
 * @brief Radio control, network scanning, connection and time sync.
 *
 * Three views, cycled with RIGHT:
 *   Status   - on/off, current connection, IP, saved networks, NTP
 *   Networks - scan results, strongest first, with a padlock on secured ones
 *              and a dot on ones already saved
 *   Actions  - sync the clock, disconnect, forget this network, forget all
 *
 * Passwords are typed on the shared keyboard in masked mode and handed
 * straight to WiFiManager. Nothing on this screen can ever display a stored
 * password, because nothing here can read one.
 */

#pragma once

#include <cstdint>

#include "Config.h"
#include "ui/Screen.h"
#include "wifi/WiFiTypes.h"

namespace ts {
namespace ui {

class WiFiScreen : public Screen {
public:
    ScreenId    id() const override { return ScreenId::WiFi; }
    const char* title() const override;

    void onEnter(void* arg) override;
    bool handleInput(const input::InputEvent& event) override;
    void update(uint32_t nowMs, float dtSeconds) override;
    void draw(LGFX_Sprite& g) override;

    uint16_t accentColor() const override;
    uint32_t tickIntervalMs() const override { return 300; }

private:
    enum class View : uint8_t { Status = 0, Networks, Actions, Count };

    enum class Action : uint8_t {
        ToggleRadio = 0,
        Scan,
        SyncTime,
        Disconnect,
        ForgetCurrent,
        ForgetAll,
        Count,
    };

    static constexpr uint8_t VISIBLE_ROWS = 7;

    static void onPasswordEntered(void* context, const char* text, bool accepted);

    void refreshScan();
    void connectSelected();
    void runAction(Action action);

    void drawStatus(LGFX_Sprite& g);
    void drawNetworks(LGFX_Sprite& g);
    void drawActions(LGFX_Sprite& g);

    View    view_         = View::Status;
    uint8_t networkIndex_ = 0;
    uint8_t firstVisible_ = 0;
    uint8_t actionIndex_  = 0;

    net::WiFiNetwork networks_[config::WIFI_MAX_SCAN_RESULTS];
    uint8_t          networkCount_ = 0;

    /// SSID awaiting a password from the keyboard.
    char pendingSsid_[net::SSID_CAPACITY] = {0};

    bool     confirmForgetAll_ = false;
    bool     confirmSelected_  = false;
    uint32_t lastPaintMs_      = 0;
};

}  // namespace ui
}  // namespace ts
