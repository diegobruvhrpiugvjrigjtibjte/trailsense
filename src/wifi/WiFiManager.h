/**
 * @file WiFiManager.h
 * @brief Asynchronous WiFi scanning, connection and credential storage.
 *
 * ---------------------------------------------------------------------------
 *  CREDENTIALS
 * ---------------------------------------------------------------------------
 *  Passwords are stored in NVS under the ts_wifi namespace and are read into a
 *  local buffer only at the moment of connecting, which is wiped immediately
 *  afterwards. No password is ever copied into a status struct, a log line or
 *  anything the screen can render.
 *
 *  What this does NOT do, stated plainly because it matters: NVS on this build
 *  is NOT encrypted. Anyone with physical access and a flash reader can
 *  recover the stored passwords. Enabling NVS encryption needs flash
 *  encryption to be provisioned on the device, which is a deliberate,
 *  irreversible step and is out of scope for a prototype. The partition table
 *  leaves room for it; see README.md.
 *
 * ---------------------------------------------------------------------------
 *  POWER
 * ---------------------------------------------------------------------------
 *  The radio is off by default. Leaving it scanning during an outdoor
 *  recording would cost roughly 80 mA for nothing, so a recording turns it off
 *  unless the user has explicitly opted out in Settings.
 */

#pragma once

#include <cstddef>
#include <cstdint>

#include "Config.h"
#include "wifi/WiFiTypes.h"

namespace ts {
namespace net {

class WiFiManager {
public:
    static WiFiManager& instance();

    bool begin();

    /**
     * @brief Drive the internal state machine. Call from the WiFi task at
     *        roughly 10 Hz. Never blocks.
     */
    void tick();

    // --- Radio --------------------------------------------------------------

    bool enable();
    void disable();
    bool isEnabled() const { return enabled_; }

    /// Ask the radio to turn on. Returns immediately - enable() itself does
    /// WiFi.mode(), which can block, so a screen must call this instead of
    /// enable() directly. Same tick()-only-does-the-work contract as
    /// connect(); see performConnect() for the fuller reasoning.
    bool requestEnable();
    /// Same idea as requestEnable(), for turning the radio off.
    void requestDisable();

    // --- Scanning -----------------------------------------------------------

    /**
     * @brief Begin an asynchronous scan. Results arrive via scanResults().
     *        Returns immediately - the actual WiFi.scanNetworks() call (and
     *        the enable() it may need first, which can block inside
     *        WiFi.mode()) happens in tick(), on the WiFi task, never on
     *        whichever task called this. Same reasoning as connect().
     */
    bool startScan();
    bool isScanning() const;

    /**
     * @brief Copy the latest scan results, strongest first.
     * @return Number of entries written.
     */
    uint8_t scanResults(WiFiNetwork* out, uint8_t maxEntries) const;

    // --- Connection ---------------------------------------------------------

    /**
     * @brief Ask to connect to @p ssid. Returns immediately - the actual
     *        radio work (which can briefly block inside WiFi.mode()/
     *        WiFi.begin() on this chip) happens in tick(), on the WiFi
     *        task, never on whichever task called this. A screen that calls
     *        this from a button/keyboard handler - the normal case - used
     *        to stall its own task for however long that took.
     * @param password May be null or empty for an open network.
     * @param saveCredentials Store the password in NVS on success.
     */
    bool connect(const char* ssid, const char* password, bool saveCredentials);

    /// Connect using credentials already stored for @p ssid. Same
    /// returns-immediately contract as connect() above.
    bool connectSaved(const char* ssid);

    /// Try each saved network in turn until one connects. Same
    /// returns-immediately contract as connect() above.
    bool autoConnect();

    void disconnect();

    // --- Saved networks -----------------------------------------------------

    uint8_t savedNetworkCount() const;
    /// Copy the stored SSIDs (never the passwords) into @p out.
    uint8_t savedNetworks(char out[][SSID_CAPACITY], uint8_t maxEntries) const;
    bool    hasSavedCredentials(const char* ssid) const;
    bool    forgetNetwork(const char* ssid);
    bool    forgetAllNetworks();

    // --- Status -------------------------------------------------------------

    WiFiStatus status() const;

    /// True when connected and an IP address has been assigned.
    bool isConnected() const;

private:
    WiFiManager() = default;

    /**
     * @brief Recursive because, unlike SystemState/BleInputServer/
     *        LocalWebServer (whose public methods each touch their shared
     *        state directly and briefly), several public methods here call
     *        other public methods on the same object - connect() calls
     *        enable(), connectSaved() calls connect(), autoConnect() and
     *        tick()'s auto-reconnect retry call connectSaved(), startScan()
     *        calls enable(). A plain mutex would self-deadlock the instant
     *        one of those chains ran; a recursive one lets the same task
     *        re-enter while it already holds the lock, which is exactly
     *        what every one of those call chains does.
     */
    bool lock() const;
    void unlock() const;

    /// RAII guard for the pattern above - held() is not even checked at most
    /// call sites below because the mutex is only ever contended briefly by
    /// another method on this same object; a timeout here would mean the
    /// mutex itself failed to allocate, not real contention.
    class ScopedLock {
    public:
        explicit ScopedLock(const WiFiManager* self) : self_(self), held_(self->lock()) {}
        ~ScopedLock() {
            if (held_) {
                self_->unlock();
            }
        }
        ScopedLock(const ScopedLock&)            = delete;
        ScopedLock& operator=(const ScopedLock&) = delete;
        bool held() const { return held_; }

    private:
        const WiFiManager* self_;
        bool held_;
    };

    void refreshStatus();
    void handleScanResults();
    bool loadPassword(const char* ssid, char* out, size_t outSize) const;
    bool storeCredentials(const char* ssid, const char* password);
    int8_t savedSlotFor(const char* ssid) const;

    /// The actual radio work connect()/connectSaved() used to do inline -
    /// now only ever called from tick(), on the WiFi task. Consumes
    /// (wipes) connectRequestPassword_ itself.
    void performConnect();
    /// The actual radio work autoConnect() used to do inline - same
    /// tick()-only rule.
    void performAutoConnect();
    /// The actual radio work startScan() used to do inline - same
    /// tick()-only rule.
    void performStartScan();

    void* mutex_ = nullptr;   ///< SemaphoreHandle_t (recursive), opaque here.

    WiFiStatus status_{};

    bool     enabled_        = false;
    bool     connectPending_ = false;
    uint32_t connectStartMs_ = 0;
    uint32_t scanStartMs_    = 0;
    bool     scanRequested_  = false;

    /// Auto-connect walks the saved list one entry per attempt.
    bool    autoConnecting_ = false;
    uint8_t autoIndex_      = 0;

    WiFiNetwork scan_[config::WIFI_MAX_SCAN_RESULTS];
    uint8_t     scanCount_ = 0;

    char pendingSsid_[SSID_CAPACITY] = {0};
    bool pendingSave_ = false;

    /// A connect() request queued for tick() to actually perform. Set by
    /// whichever task called connect()/connectSaved(), consumed only by
    /// tick(). A fresh connect() request always wins over a still-pending
    /// autoConnectRequested_ (see performConnect() cancelling it).
    bool connectRequested_ = false;
    char connectRequestSsid_[SSID_CAPACITY]           = {0};
    char connectRequestPassword_[PASSWORD_CAPACITY]   = {0};
    bool connectRequestSave_                          = false;

    /// Same idea as connectRequested_, for autoConnect().
    bool autoConnectRequested_ = false;

    /// Same idea as connectRequested_, for requestEnable()/requestDisable()
    /// and startScan(). A fresh request of one kind cancels a still-pending
    /// request of the other, same "last request wins" rule as above.
    bool enableRequested_    = false;
    bool disableRequested_   = false;
    bool startScanRequested_ = false;
};

}  // namespace net
}  // namespace ts
