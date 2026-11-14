#include "wifi/WiFiManager.h"

#include <Arduino.h>
#include <Preferences.h>
#include <WiFi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

#include <cstdio>
#include <cstring>

#include "Config.h"
#include "core/EventBus.h"
#include "utils/Logger.h"

namespace ts {
namespace net {
namespace {

constexpr const char* kTag = "WIFI";

/// NVS key layout: ssid0..ssid7 and pw0..pw7 in the ts_wifi namespace.

void ssidKey(uint8_t slot, char* out, size_t outSize) {
    std::snprintf(out, outSize, "ssid%u", slot);
}

void passwordKey(uint8_t slot, char* out, size_t outSize) {
    std::snprintf(out, outSize, "pw%u", slot);
}

/// Overwrite a buffer that held a secret before it goes out of scope.
/// volatile so the compiler cannot decide the store is dead and remove it.
void wipe(char* buffer, size_t size) {
    volatile char* p = buffer;
    for (size_t i = 0; i < size; ++i) {
        p[i] = 0;
    }
}

}  // namespace

const char* wifiStateName(WiFiState state) {
    switch (state) {
        case WiFiState::Idle:       return "PRONTO";
        case WiFiState::Scanning:   return "SCANSIONE";
        case WiFiState::Connecting: return "CONNESSIONE";
        case WiFiState::Connected:  return "CONNESSO";
        case WiFiState::Failed:     return "FALLITO";
        case WiFiState::Off:
        default:                    return "SPENTO";
    }
}

uint8_t WiFiNetwork::bars() const {
    // Standard mapping from RSSI to a four-bar indicator.
    if (rssi >= -55) return 4;
    if (rssi >= -66) return 3;
    if (rssi >= -77) return 2;
    if (rssi >= -88) return 1;
    return 0;
}

uint8_t WiFiStatus::bars() const {
    if (state != WiFiState::Connected) {
        return 0;
    }
    if (rssi >= -55) return 4;
    if (rssi >= -66) return 3;
    if (rssi >= -77) return 2;
    if (rssi >= -88) return 1;
    return 0;
}

WiFiManager& WiFiManager::instance() {
    static WiFiManager inst;
    return inst;
}

bool WiFiManager::lock() const {
    if (mutex_ == nullptr) {
        return false;
    }
    return xSemaphoreTakeRecursive(static_cast<SemaphoreHandle_t>(mutex_),
                                   pdMS_TO_TICKS(200)) == pdTRUE;
}

void WiFiManager::unlock() const {
    if (mutex_ != nullptr) {
        xSemaphoreGiveRecursive(static_cast<SemaphoreHandle_t>(mutex_));
    }
}

bool WiFiManager::begin() {
    if (mutex_ == nullptr) {
        mutex_ = xSemaphoreCreateRecursiveMutex();
    }

    WiFi.persistent(false);   // we manage credentials ourselves, in NVS
    WiFi.mode(WIFI_OFF);
    enabled_ = false;

    status_ = WiFiStatus{};
    status_.state          = WiFiState::Off;
    status_.savedNetworks  = savedNetworkCount();

    TS_LOGI(kTag, "radio off, %u saved network(s)", status_.savedNetworks);
    return true;
}

// -----------------------------------------------------------------------------
// Radio
// -----------------------------------------------------------------------------

bool WiFiManager::enable() {
    ScopedLock guard(this);
    if (enabled_) {
        return true;
    }
    WiFi.mode(WIFI_STA);
    WiFi.setSleep(true);   // modem sleep between beacons: worth ~50 mA
    enabled_      = true;
    status_.state = WiFiState::Idle;
    status_.lastError[0] = '\0';
    TS_LOGI(kTag, "radio enabled");
    return true;
}

bool WiFiManager::requestEnable() {
    ScopedLock guard(this);
    if (enabled_) {
        return true;
    }
    enableRequested_  = true;
    disableRequested_ = false;   // a fresh request always wins
    return true;
}

void WiFiManager::requestDisable() {
    ScopedLock guard(this);
    disableRequested_ = true;
    enableRequested_  = false;   // a fresh request always wins
}

void WiFiManager::disable() {
    ScopedLock guard(this);
    if (!enabled_) {
        return;
    }
    WiFi.disconnect(true, false);
    WiFi.mode(WIFI_OFF);

    enabled_        = false;
    connectPending_ = false;
    autoConnecting_ = false;
    scanRequested_  = false;
    scanCount_      = 0;

    status_.state   = WiFiState::Off;
    status_.ssid[0] = '\0';
    status_.ip[0]   = '\0';
    status_.rssi    = -127;
    status_.scanInProgress = false;

    TS_LOGI(kTag, "radio disabled");
}

// -----------------------------------------------------------------------------
// Scanning
// -----------------------------------------------------------------------------

bool WiFiManager::startScan() {
    ScopedLock guard(this);
    if (status_.scanInProgress) {
        return true;
    }

    // Queue only - see performStartScan() for why the enable()/
    // WiFi.scanNetworks() pair itself must never run on whichever task
    // called this.
    startScanRequested_    = true;
    status_.scanInProgress = true;   // optimistic, mirrors connect()'s status_.state
    status_.state          = WiFiState::Scanning;
    return true;
}

void WiFiManager::performStartScan() {
    if (!enabled_ && !enable()) {
        status_.scanInProgress = false;
        status_.state = WiFiState::Failed;
        std::snprintf(status_.lastError, sizeof(status_.lastError), "Scansione fallita");
        return;
    }

    // Asynchronous scan: WiFi.scanNetworks(true, ...) itself returns
    // immediately, results collected in tick(). A blocking scan would
    // freeze the WiFi task for up to ten seconds.
    const int16_t result = WiFi.scanNetworks(true, true);
    if (result == WIFI_SCAN_FAILED) {
        status_.scanInProgress = false;
        std::snprintf(status_.lastError, sizeof(status_.lastError), "Scansione fallita");
        status_.state = WiFiState::Failed;
        return;
    }

    scanRequested_ = true;
    scanStartMs_   = millis();
    TS_LOGI(kTag, "scan started");
}

bool WiFiManager::isScanning() const {
    ScopedLock guard(this);
    return status_.scanInProgress;
}

void WiFiManager::handleScanResults() {
    const int16_t found = WiFi.scanComplete();

    if (found == WIFI_SCAN_RUNNING) {
        if (millis() - scanStartMs_ > config::WIFI_SCAN_TIMEOUT_MS) {
            WiFi.scanDelete();
            scanRequested_         = false;
            status_.scanInProgress = false;
            status_.state = isConnected() ? WiFiState::Connected : WiFiState::Idle;
            std::snprintf(status_.lastError, sizeof(status_.lastError), "Scansione scaduta");
            TS_LOGW(kTag, "scan timed out");
        }
        return;
    }

    if (found == WIFI_SCAN_FAILED) {
        scanRequested_         = false;
        status_.scanInProgress = false;
        status_.state = isConnected() ? WiFiState::Connected : WiFiState::Idle;
        return;
    }

    scanCount_ = 0;
    for (int16_t i = 0; i < found && scanCount_ < config::WIFI_MAX_SCAN_RESULTS; ++i) {
        WiFiNetwork& net = scan_[scanCount_];
        net = WiFiNetwork{};

        const String ssid = WiFi.SSID(i);
        if (ssid.length() == 0) {
            continue;   // hidden network: nothing the user could select
        }
        std::strncpy(net.ssid, ssid.c_str(), SSID_CAPACITY - 1);
        net.ssid[SSID_CAPACITY - 1] = '\0';
        net.rssi    = static_cast<int8_t>(WiFi.RSSI(i));
        net.channel = static_cast<uint8_t>(WiFi.channel(i));
        net.secured = (WiFi.encryptionType(i) != WIFI_AUTH_OPEN);
        net.saved   = hasSavedCredentials(net.ssid);
        ++scanCount_;
    }

    // Strongest first.
    for (uint8_t i = 1; i < scanCount_; ++i) {
        WiFiNetwork key = scan_[i];
        int8_t j = static_cast<int8_t>(i) - 1;
        while (j >= 0 && scan_[j].rssi < key.rssi) {
            scan_[j + 1] = scan_[j];
            --j;
        }
        scan_[j + 1] = key;
    }

    WiFi.scanDelete();
    scanRequested_         = false;
    status_.scanInProgress = false;
    status_.scanResults    = scanCount_;
    status_.state = isConnected() ? WiFiState::Connected : WiFiState::Idle;

    TS_LOGI(kTag, "scan finished: %u network(s)", scanCount_);
}

uint8_t WiFiManager::scanResults(WiFiNetwork* out, uint8_t maxEntries) const {
    ScopedLock guard(this);
    if (out == nullptr || maxEntries == 0) {
        return 0;
    }
    const uint8_t n = (scanCount_ < maxEntries) ? scanCount_ : maxEntries;
    for (uint8_t i = 0; i < n; ++i) {
        out[i] = scan_[i];
    }
    return n;
}

// -----------------------------------------------------------------------------
// Connection
// -----------------------------------------------------------------------------

bool WiFiManager::connect(const char* ssid, const char* password,
                          bool saveCredentials) {
    ScopedLock guard(this);
    if (ssid == nullptr || ssid[0] == '\0') {
        return false;
    }

    // Queue only - see performConnect() for why WiFi.begin() itself must
    // never run on whichever task called this.
    std::strncpy(connectRequestSsid_, ssid, SSID_CAPACITY - 1);
    connectRequestSsid_[SSID_CAPACITY - 1] = '\0';
    std::strncpy(connectRequestPassword_,
                (password != nullptr) ? password : "",
                sizeof(connectRequestPassword_) - 1);
    connectRequestPassword_[sizeof(connectRequestPassword_) - 1] = '\0';
    connectRequestSave_ = saveCredentials;
    connectRequested_   = true;
    autoConnectRequested_ = false;   // an explicit request always wins

    // Optimistic feedback: the screen that called this already shows its own
    // "Connessione..." toast right after, so status() should agree
    // immediately rather than still reading Idle until tick() next runs.
    status_.state = WiFiState::Connecting;
    std::strncpy(status_.ssid, connectRequestSsid_, SSID_CAPACITY - 1);
    status_.ssid[SSID_CAPACITY - 1] = '\0';
    status_.lastError[0] = '\0';
    return true;
}

bool WiFiManager::connectSaved(const char* ssid) {
    ScopedLock guard(this);
    char password[PASSWORD_CAPACITY] = {0};
    const bool have = loadPassword(ssid, password, sizeof(password));

    // Copy in, use, wipe. The plaintext exists for the duration of this call
    // and nowhere else (it is copied again into connectRequestPassword_ by
    // connect(), and that copy is what actually reaches WiFi.begin(), from
    // tick() - see performConnect()).
    const bool ok = connect(ssid, have ? password : nullptr, false);
    wipe(password, sizeof(password));
    return ok;
}

bool WiFiManager::autoConnect() {
    ScopedLock guard(this);
    // savedNetworkCount() only reads NVS (flash), not the radio - safe to
    // call synchronously from any task, unlike enable()/WiFi.begin().
    if (savedNetworkCount() == 0) {
        return false;
    }
    autoConnectRequested_ = true;
    connectRequested_     = false;   // a fresh auto-connect supersedes any stale explicit one
    return true;
}

void WiFiManager::performConnect() {
    char ssid[SSID_CAPACITY];
    char password[PASSWORD_CAPACITY];
    std::strncpy(ssid, connectRequestSsid_, sizeof(ssid) - 1);
    ssid[sizeof(ssid) - 1] = '\0';
    std::strncpy(password, connectRequestPassword_, sizeof(password) - 1);
    password[sizeof(password) - 1] = '\0';
    const bool save = connectRequestSave_;
    wipe(connectRequestPassword_, sizeof(connectRequestPassword_));

    if (!enabled_ && !enable()) {
        status_.state = WiFiState::Failed;
        std::snprintf(status_.lastError, sizeof(status_.lastError), "Radio non attiva");
        wipe(password, sizeof(password));
        return;
    }

    std::strncpy(pendingSsid_, ssid, SSID_CAPACITY - 1);
    pendingSsid_[SSID_CAPACITY - 1] = '\0';
    pendingSave_ = save;

    // The SSID is logged; the password never is.
    TS_LOGI(kTag, "connecting to '%s'", pendingSsid_);

    WiFi.disconnect(false, false);
    WiFi.begin(pendingSsid_, (password[0] != '\0') ? password : nullptr);
    wipe(password, sizeof(password));

    connectPending_ = true;
    connectStartMs_ = millis();
    status_.state   = WiFiState::Connecting;
    status_.lastError[0] = '\0';
    std::strncpy(status_.ssid, pendingSsid_, SSID_CAPACITY - 1);
    status_.ssid[SSID_CAPACITY - 1] = '\0';
}

void WiFiManager::performAutoConnect() {
    if (!enabled_ && !enable()) {
        return;
    }
    autoConnecting_ = true;
    autoIndex_      = 0;

    char names[config::WIFI_MAX_SAVED_NETWORKS][SSID_CAPACITY];
    const uint8_t n = savedNetworks(names, config::WIFI_MAX_SAVED_NETWORKS);
    if (n == 0) {
        autoConnecting_ = false;
        return;
    }

    char password[PASSWORD_CAPACITY] = {0};
    const bool have = loadPassword(names[0], password, sizeof(password));
    std::strncpy(connectRequestSsid_, names[0], SSID_CAPACITY - 1);
    connectRequestSsid_[SSID_CAPACITY - 1] = '\0';
    std::strncpy(connectRequestPassword_, have ? password : "",
                sizeof(connectRequestPassword_) - 1);
    connectRequestPassword_[sizeof(connectRequestPassword_) - 1] = '\0';
    connectRequestSave_ = false;
    wipe(password, sizeof(password));
    performConnect();
}

void WiFiManager::disconnect() {
    ScopedLock guard(this);
    WiFi.disconnect(false, false);
    connectPending_ = false;
    autoConnecting_ = false;
    status_.state   = enabled_ ? WiFiState::Idle : WiFiState::Off;
    status_.ip[0]   = '\0';
    status_.rssi    = -127;
    core::EventBus::instance().publish(core::EventType::WifiDisconnected);
    TS_LOGI(kTag, "disconnected");
}

bool WiFiManager::isConnected() const {
    ScopedLock guard(this);
    return enabled_ && WiFi.status() == WL_CONNECTED;
}

// -----------------------------------------------------------------------------
// State machine
// -----------------------------------------------------------------------------

void WiFiManager::tick() {
    ScopedLock guard(this);

    // Queued requests first, and before the !enabled_ early return below -
    // performConnect()/performAutoConnect() enable the radio themselves if
    // it is currently off, same as connect()/autoConnect() used to inline.
    if (connectRequested_) {
        connectRequested_ = false;
        performConnect();
    } else if (autoConnectRequested_) {
        autoConnectRequested_ = false;
        performAutoConnect();
    }

    if (enableRequested_) {
        enableRequested_ = false;
        enable();
    } else if (disableRequested_) {
        disableRequested_ = false;
        disable();
    }

    if (startScanRequested_) {
        startScanRequested_ = false;
        performStartScan();
    }

    if (!enabled_) {
        return;
    }

    if (scanRequested_) {
        handleScanResults();
    }

    if (connectPending_) {
        const wl_status_t wl = WiFi.status();

        if (wl == WL_CONNECTED) {
            connectPending_ = false;
            autoConnecting_ = false;

            if (pendingSave_) {
                char password[PASSWORD_CAPACITY] = {0};
                // WiFi.psk() returns the key the driver actually used; storing
                // it here means the user types it once, not once per boot.
                const String psk = WiFi.psk();
                std::strncpy(password, psk.c_str(), sizeof(password) - 1);
                storeCredentials(pendingSsid_, password);
                wipe(password, sizeof(password));
                pendingSave_ = false;
            }

            refreshStatus();
            TS_LOGI(kTag, "connected to '%s', IP %s", status_.ssid, status_.ip);
            core::EventBus::instance().publish(core::EventType::WifiConnected);
            return;
        }

        if (millis() - connectStartMs_ > config::WIFI_CONNECT_TIMEOUT_MS ||
            wl == WL_CONNECT_FAILED || wl == WL_NO_SSID_AVAIL) {
            connectPending_ = false;
            status_.state   = WiFiState::Failed;
            std::snprintf(status_.lastError, sizeof(status_.lastError),
                          (wl == WL_NO_SSID_AVAIL) ? "Rete non trovata"
                                                   : "Password o timeout");
            TS_LOGW(kTag, "connection to '%s' failed: %s", pendingSsid_,
                    status_.lastError);
            core::EventBus::instance().publish(core::EventType::WifiFailed);

            // Auto-connect: move on to the next saved network rather than
            // giving up on the first one that is out of range.
            if (autoConnecting_) {
                char names[config::WIFI_MAX_SAVED_NETWORKS][SSID_CAPACITY];
                const uint8_t n = savedNetworks(names, config::WIFI_MAX_SAVED_NETWORKS);
                ++autoIndex_;
                if (autoIndex_ < n) {
                    connectSaved(names[autoIndex_]);
                } else {
                    autoConnecting_ = false;
                    TS_LOGI(kTag, "auto-connect exhausted all saved networks");
                }
            }
            return;
        }
        return;
    }

    // Not connecting: keep the published status honest about drop-outs.
    if (status_.state == WiFiState::Connected && !isConnected()) {
        status_.state = WiFiState::Idle;
        status_.ip[0] = '\0';
        status_.rssi  = -127;
        TS_LOGW(kTag, "connection lost");
        core::EventBus::instance().publish(core::EventType::WifiDisconnected);
    } else if (status_.state == WiFiState::Connected) {
        refreshStatus();
    }
}

WiFiStatus WiFiManager::status() const {
    ScopedLock guard(this);
    return status_;
}

void WiFiManager::refreshStatus() {
    status_.state = WiFiState::Connected;
    status_.rssi  = static_cast<int8_t>(WiFi.RSSI());

    const String ssid = WiFi.SSID();
    std::strncpy(status_.ssid, ssid.c_str(), SSID_CAPACITY - 1);
    status_.ssid[SSID_CAPACITY - 1] = '\0';

    const String ip = WiFi.localIP().toString();
    std::strncpy(status_.ip, ip.c_str(), IP_CAPACITY - 1);
    status_.ip[IP_CAPACITY - 1] = '\0';

    status_.savedNetworks = savedNetworkCount();
}

// -----------------------------------------------------------------------------
// Credential storage
// -----------------------------------------------------------------------------

int8_t WiFiManager::savedSlotFor(const char* ssid) const {
    if (ssid == nullptr || ssid[0] == '\0') {
        return -1;
    }
    Preferences prefs;
    if (!prefs.begin(config::NVS_NAMESPACE_WIFI, true)) {
        return -1;
    }

    int8_t found = -1;
    char key[12];
    for (uint8_t slot = 0; slot < config::WIFI_MAX_SAVED_NETWORKS; ++slot) {
        ssidKey(slot, key, sizeof(key));
        const String stored = prefs.getString(key, "");
        if (stored.length() > 0 && stored.equals(ssid)) {
            found = static_cast<int8_t>(slot);
            break;
        }
    }
    prefs.end();
    return found;
}

bool WiFiManager::hasSavedCredentials(const char* ssid) const {
    ScopedLock guard(this);
    return savedSlotFor(ssid) >= 0;
}

bool WiFiManager::loadPassword(const char* ssid, char* out, size_t outSize) const {
    if (out == nullptr || outSize == 0) {
        return false;
    }
    out[0] = '\0';

    const int8_t slot = savedSlotFor(ssid);
    if (slot < 0) {
        return false;
    }

    Preferences prefs;
    if (!prefs.begin(config::NVS_NAMESPACE_WIFI, true)) {
        return false;
    }
    char key[12];
    passwordKey(static_cast<uint8_t>(slot), key, sizeof(key));
    const String stored = prefs.getString(key, "");
    prefs.end();

    if (stored.length() == 0) {
        return false;
    }
    std::strncpy(out, stored.c_str(), outSize - 1);
    out[outSize - 1] = '\0';
    return true;
}

bool WiFiManager::storeCredentials(const char* ssid, const char* password) {
    if (ssid == nullptr || ssid[0] == '\0') {
        return false;
    }

    Preferences prefs;
    if (!prefs.begin(config::NVS_NAMESPACE_WIFI, false)) {
        TS_LOGE(kTag, "NVS open failed");
        return false;
    }

    // Reuse the existing slot if this SSID is already known, so reconnecting
    // to a network with a changed password does not consume a second slot.
    int8_t slot = -1;
    char key[12];
    for (uint8_t i = 0; i < config::WIFI_MAX_SAVED_NETWORKS; ++i) {
        ssidKey(i, key, sizeof(key));
        const String stored = prefs.getString(key, "");
        if (stored.equals(ssid)) {
            slot = static_cast<int8_t>(i);
            break;
        }
        if (slot < 0 && stored.length() == 0) {
            slot = static_cast<int8_t>(i);   // remember the first free slot
        }
    }

    if (slot < 0) {
        // All slots full: overwrite the oldest, which is slot 0 by convention.
        slot = 0;
        TS_LOGW(kTag, "saved network list full, replacing slot 0");
    }

    ssidKey(static_cast<uint8_t>(slot), key, sizeof(key));
    prefs.putString(key, ssid);
    passwordKey(static_cast<uint8_t>(slot), key, sizeof(key));
    prefs.putString(key, (password != nullptr) ? password : "");
    prefs.end();

    TS_LOGI(kTag, "credentials saved for '%s' in slot %d", ssid, slot);
    return true;
}

uint8_t WiFiManager::savedNetworkCount() const {
    ScopedLock guard(this);
    char names[config::WIFI_MAX_SAVED_NETWORKS][SSID_CAPACITY];
    return savedNetworks(names, config::WIFI_MAX_SAVED_NETWORKS);
}

uint8_t WiFiManager::savedNetworks(char out[][SSID_CAPACITY],
                                   uint8_t maxEntries) const {
    ScopedLock guard(this);
    if (out == nullptr || maxEntries == 0) {
        return 0;
    }
    Preferences prefs;
    if (!prefs.begin(config::NVS_NAMESPACE_WIFI, true)) {
        return 0;
    }

    uint8_t count = 0;
    char key[12];
    for (uint8_t slot = 0;
         slot < config::WIFI_MAX_SAVED_NETWORKS && count < maxEntries; ++slot) {
        ssidKey(slot, key, sizeof(key));
        const String stored = prefs.getString(key, "");
        if (stored.length() > 0) {
            std::strncpy(out[count], stored.c_str(), SSID_CAPACITY - 1);
            out[count][SSID_CAPACITY - 1] = '\0';
            ++count;
        }
    }
    prefs.end();
    return count;
}

bool WiFiManager::forgetNetwork(const char* ssid) {
    ScopedLock guard(this);
    const int8_t slot = savedSlotFor(ssid);
    if (slot < 0) {
        return false;
    }

    Preferences prefs;
    if (!prefs.begin(config::NVS_NAMESPACE_WIFI, false)) {
        return false;
    }
    char key[12];
    ssidKey(static_cast<uint8_t>(slot), key, sizeof(key));
    prefs.remove(key);
    passwordKey(static_cast<uint8_t>(slot), key, sizeof(key));
    prefs.remove(key);
    prefs.end();

    status_.savedNetworks = savedNetworkCount();
    TS_LOGW(kTag, "forgot network '%s'", ssid);
    return true;
}

bool WiFiManager::forgetAllNetworks() {
    ScopedLock guard(this);
    Preferences prefs;
    if (!prefs.begin(config::NVS_NAMESPACE_WIFI, false)) {
        return false;
    }
    prefs.clear();
    prefs.end();
    status_.savedNetworks = 0;
    TS_LOGW(kTag, "all saved networks removed");
    return true;
}

}  // namespace net
}  // namespace ts
