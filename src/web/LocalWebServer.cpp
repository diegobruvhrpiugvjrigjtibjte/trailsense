#include "web/LocalWebServer.h"

#include <WiFi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

#include <cstdio>
#include <cstring>

#include "Config.h"
#include "storage/SettingsStorage.h"
#include "utils/Logger.h"
#include "wifi/WiFiManager.h"

namespace ts {
namespace web {
namespace {

constexpr const char* kTag = "WEB";

/// Every critical section here is a handful of struct fields; if a lock
/// cannot be taken this fast something else is very wrong, and the caller
/// treating it as "nothing new this round" is always a safe fallback.
constexpr uint32_t kLockTimeoutMs = 50;

SemaphoreHandle_t asSem(void* p) {
    return static_cast<SemaphoreHandle_t>(p);
}

/// Escape '"' and '\' so a user-typed value cannot break the tiny JSON
/// bodies below. The on-screen keyboard's symbol page includes both.
void jsonEscape(const char* in, char* out, size_t outSize) {
    if (outSize == 0) {
        return;
    }
    size_t o = 0;
    for (size_t i = 0; in != nullptr && in[i] != '\0' && o + 2 < outSize; ++i) {
        const char c = in[i];
        if (c == '"' || c == '\\') {
            out[o++] = '\\';
        }
        out[o++] = c;
    }
    out[o] = '\0';
}

const char kKeyboardPage[] = R"HTML(<!doctype html><html><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>TrailSense</title>
<style>
body{font-family:sans-serif;background:#111;color:#eee;margin:0;padding:24px 16px;
     display:flex;flex-direction:column;gap:14px;align-items:center}
h1{font-size:1.1em;color:#7fd7ff;margin:0;text-align:center}
input{width:100%;max-width:400px;font-size:1.3em;padding:12px;border-radius:8px;
      border:1px solid #444;background:#1c1c1c;color:#fff;box-sizing:border-box}
.row{display:flex;gap:10px;width:100%;max-width:400px}
button{flex:1;font-size:1.05em;padding:14px;border-radius:8px;border:none;color:#fff}
.accept{background:#3fae5c}
.cancel{background:#c0453f}
.hint{color:#888;font-size:0.85em;text-align:center}
</style></head><body>
<h1 id="title">TrailSense</h1>
<input id="text" autocomplete="off" autocapitalize="off" spellcheck="false">
<div class="row">
<button class="accept" onclick="act('accept')">Conferma</button>
<button class="cancel" onclick="act('cancel')">Annulla</button>
</div>
<div class="hint" id="hint">Quello che scrivi qui appare anche sullo schermo del dispositivo.</div>
<script>
const inp = document.getElementById('text');
inp.addEventListener('input', () => {
  fetch('/api/text', {method:'POST', body: inp.value});
});
function act(a) { fetch('/api/' + a, {method:'POST'}); }
async function poll() {
  try {
    const r = await fetch('/api/state');
    const j = await r.json();
    document.getElementById('title').textContent = j.title;
    document.getElementById('hint').textContent = j.max + ' caratteri al massimo';
    inp.maxLength = j.max;
    inp.type = j.masked ? 'password' : 'text';
    if (document.activeElement !== inp && inp.value !== j.text) {
      inp.value = j.text;
    }
  } catch (e) { /* device busy this round; try again next tick */ }
}
setInterval(poll, 1000);
poll();
</script>
</body></html>
)HTML";

const char kSpeedPage[] = R"HTML(<!doctype html><html><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>TrailSense - Velocita</title>
<style>
body{font-family:sans-serif;background:#111;color:#eee;margin:0;padding:40px 16px;
     display:flex;flex-direction:column;gap:8px;align-items:center;text-align:center}
.big{font-size:4.5em;font-weight:bold;color:#7fd7ff;line-height:1}
.unit{font-size:1.2em;color:#888}
.dir{font-size:1.3em;margin-top:16px}
</style></head><body>
<div class="big" id="kmh">--</div>
<div class="unit">km/h</div>
<div class="dir" id="dir">--</div>
<script>
async function poll() {
  try {
    const r = await fetch('/api/speed');
    const j = await r.json();
    document.getElementById('kmh').textContent = j.fix ? j.kmh.toFixed(1) : '--';
    document.getElementById('dir').textContent =
        !j.fix ? 'GPS non pronto' : (j.course ? (Math.round(j.deg) + '°') : 'direzione N/D');
  } catch (e) { /* device busy this round; try again next tick */ }
}
setInterval(poll, 400);
poll();
</script>
</body></html>
)HTML";

}  // namespace

LocalWebServer& LocalWebServer::instance() {
    static LocalWebServer inst;
    return inst;
}

LocalWebServer::LocalWebServer() {
    mutex_ = xSemaphoreCreateRecursiveMutex();
    if (mutex_ == nullptr) {
        TS_LOGE(kTag, "mutex allocation failed");
    }
}

bool LocalWebServer::lock() const {
    if (mutex_ == nullptr) {
        return false;
    }
    return xSemaphoreTakeRecursive(asSem(mutex_), pdMS_TO_TICKS(kLockTimeoutMs)) == pdTRUE;
}

void LocalWebServer::unlock() const {
    if (mutex_ != nullptr) {
        xSemaphoreGiveRecursive(asSem(mutex_));
    }
}

bool LocalWebServer::activate(WebMode requestedMode) {
    // mode_ and server_ used to be touched here with no lock at all, despite
    // the file's own header comment describing this as shared between the UI
    // task (activate()/deactivate(), from a screen's onEnter()/onExit()) and
    // the web task (tick(), every PERIOD_WEB_MS): deactivate() tearing down
    // server_/the radio while tick() was mid server_.handleClient() on the
    // other task was a real, reachable race, not just a theoretical one.
    ScopedLock guard(this);

    if (requestedMode == WebMode::None) {
        deactivate();
        return true;
    }

    // A mode switch, or a fresh start: either way, restart the HTTP server
    // clean rather than trying to swap its registered routes in place.
    if (mode_ != WebMode::None) {
        server_.stop();
    } else {
        // Same radio as WiFiManager's station connection. Stand it down
        // cleanly first instead of stepping on it, so its own reconnect
        // logic does not fight this mode switch; deactivate() hands it back.
        net::WiFiManager::instance().disable();
    }

    WiFi.mode(WIFI_AP);
    if (!WiFi.softAP(config::WEB_AP_SSID, config::WEB_AP_PASSWORD)) {
        TS_LOGE(kTag, "access point failed to start");
        mode_ = WebMode::None;
        WiFi.mode(WIFI_OFF);
        return false;
    }

    mode_ = requestedMode;
    if (mode_ == WebMode::Keyboard) {
        setupKeyboardRoutes();
    } else {
        setupSpeedRoutes();
    }
    server_.begin();

    TS_LOGI(kTag, "access point up: %s", config::WEB_AP_SSID);
    return true;
}

void LocalWebServer::deactivate() {
    ScopedLock guard(this);
    if (mode_ == WebMode::None) {
        return;
    }
    server_.stop();
    WiFi.softAPdisconnect(true);
    WiFi.mode(WIFI_OFF);
    mode_ = WebMode::None;
    TS_LOGI(kTag, "access point down");

    // Hand the radio back to the normal station connection, if the user
    // wants one - mirrors how AppController::wifiTask restores WiFi once a
    // recording that suspended it has finished.
    const storage::Settings& s = storage::SettingsStorage::instance().settings();
    if (s.wifiEnabled) {
        net::WiFiManager::instance().enable();
        if (s.wifiAutoConnect) {
            net::WiFiManager::instance().autoConnect();
        }
    }
}

void LocalWebServer::tick() {
    ScopedLock guard(this);
    if (mode_ != WebMode::None) {
        server_.handleClient();
    }
}

bool LocalWebServer::isActive() const {
    ScopedLock guard(this);
    return mode_ != WebMode::None;
}

WebMode LocalWebServer::mode() const {
    ScopedLock guard(this);
    return mode_;
}

void LocalWebServer::setupKeyboardRoutes() {
    server_.onNotFound([this]() { server_.send(200, "text/html", kKeyboardPage); });

    server_.on("/", HTTP_GET, [this]() {
        server_.send(200, "text/html", kKeyboardPage);
    });

    server_.on("/api/state", HTTP_GET, [this]() {
        char title[sizeof(kbTitle_)];
        char text[sizeof(kbText_)];
        size_t maxLength;
        bool   masked;
        if (lock()) {
            std::strcpy(title, kbTitle_);
            std::strcpy(text, kbText_);
            maxLength = kbMaxLength_;
            masked    = kbMasked_;
            unlock();
        } else {
            title[0] = '\0';
            text[0]  = '\0';
            maxLength = 0;
            masked    = false;
        }

        char safeText[sizeof(kbText_) * 2];
        jsonEscape(text, safeText, sizeof(safeText));
        // Comfortable margin over the JSON template's own literal characters
        // (~40) plus title/text/max/masked at their absolute worst case.
        char json[sizeof(kbTitle_) + sizeof(safeText) + 64];
        std::snprintf(json, sizeof(json),
                      "{\"title\":\"%s\",\"text\":\"%s\",\"max\":%u,\"masked\":%s}",
                      title, safeText, static_cast<unsigned>(maxLength),
                      masked ? "true" : "false");
        server_.send(200, "application/json", json);
    });

    server_.on("/api/text", HTTP_POST, [this]() {
        const String body = server_.arg("plain");
        if (lock()) {
            std::strncpy(kbPendingEdit_, body.c_str(), sizeof(kbPendingEdit_) - 1);
            kbPendingEdit_[sizeof(kbPendingEdit_) - 1] = '\0';
            kbEditPending_ = true;
            unlock();
        }
        server_.send(200, "text/plain", "ok");
    });

    server_.on("/api/accept", HTTP_POST, [this]() {
        if (lock()) {
            kbAcceptPending_ = true;
            unlock();
        }
        server_.send(200, "text/plain", "ok");
    });

    server_.on("/api/cancel", HTTP_POST, [this]() {
        if (lock()) {
            kbCancelPending_ = true;
            unlock();
        }
        server_.send(200, "text/plain", "ok");
    });
}

void LocalWebServer::setupSpeedRoutes() {
    server_.onNotFound([this]() { server_.send(200, "text/html", kSpeedPage); });

    server_.on("/", HTTP_GET, [this]() {
        server_.send(200, "text/html", kSpeedPage);
    });

    server_.on("/api/speed", HTTP_GET, [this]() {
        float speedMs = 0.0f;
        float courseDeg = 0.0f;
        bool  courseValid = false;
        bool  fixValid = false;
        if (lock()) {
            speedMs     = speedMs_;
            courseDeg   = courseDeg_;
            courseValid = courseValid_;
            fixValid    = fixValid_;
            unlock();
        }

        char json[96];
        std::snprintf(json, sizeof(json),
                      "{\"fix\":%s,\"kmh\":%.1f,\"course\":%s,\"deg\":%.0f}",
                      fixValid ? "true" : "false",
                      static_cast<double>(speedMs * 3.6f),
                      courseValid ? "true" : "false",
                      static_cast<double>(courseDeg));
        server_.send(200, "application/json", json);
    });
}

void LocalWebServer::publishKeyboardState(const char* title, const char* text,
                                          size_t maxLength, bool masked) {
    if (!lock()) {
        return;   // stale until the next tick publishes again; never blocked on
    }
    std::strncpy(kbTitle_, title != nullptr ? title : "", sizeof(kbTitle_) - 1);
    kbTitle_[sizeof(kbTitle_) - 1] = '\0';
    std::strncpy(kbText_, text != nullptr ? text : "", sizeof(kbText_) - 1);
    kbText_[sizeof(kbText_) - 1] = '\0';
    kbMaxLength_ = maxLength;
    kbMasked_    = masked;
    unlock();
}

bool LocalWebServer::takeKeyboardEdit(char* outText, size_t outSize) {
    if (!lock()) {
        return false;
    }
    const bool pending = kbEditPending_;
    if (pending) {
        kbEditPending_ = false;
        if (outText != nullptr && outSize > 0) {
            std::strncpy(outText, kbPendingEdit_, outSize - 1);
            outText[outSize - 1] = '\0';
        }
    }
    unlock();
    return pending;
}

bool LocalWebServer::takeKeyboardAccept() {
    if (!lock()) {
        return false;
    }
    const bool pending = kbAcceptPending_;
    kbAcceptPending_   = false;
    unlock();
    return pending;
}

bool LocalWebServer::takeKeyboardCancel() {
    if (!lock()) {
        return false;
    }
    const bool pending = kbCancelPending_;
    kbCancelPending_   = false;
    unlock();
    return pending;
}

void LocalWebServer::publishSpeed(float speedMs, float courseDeg, bool courseValid,
                                  bool fixValid) {
    if (!lock()) {
        return;
    }
    speedMs_     = speedMs;
    courseDeg_   = courseDeg;
    courseValid_ = courseValid;
    fixValid_    = fixValid;
    unlock();
}

}  // namespace web
}  // namespace ts
