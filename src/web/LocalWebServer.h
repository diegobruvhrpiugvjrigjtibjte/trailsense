/**
 * @file LocalWebServer.h
 * @brief On-demand WiFi hotspot + tiny HTTP server for phone-side helpers.
 *
 * ---------------------------------------------------------------------------
 *  WHY A SEPARATE HOTSPOT, NOT THE HOME WIFI CONNECTION
 * ---------------------------------------------------------------------------
 *  WiFiManager only knows how to join a network that already exists. On a
 *  trail there usually is not one. This class instead makes the device its
 *  own access point (ESP32 soft-AP), so a phone connects directly to it -
 *  works anywhere, including with zero signal bars.
 *
 * ---------------------------------------------------------------------------
 *  ONE RADIO, ONE MODE AT A TIME
 * ---------------------------------------------------------------------------
 *  The chip has a single WiFi radio: it cannot run two different access
 *  points at once. So this is one shared server with a WebMode, not two
 *  independent ones - KeyboardScreen and SpeedScreen each activate() it in
 *  their own mode and deactivate() it in onExit(), and only one of those
 *  screens is ever on top at a time.
 *
 * ---------------------------------------------------------------------------
 *  COST AND COORDINATION WITH WiFiManager, STATED PLAINLY
 * ---------------------------------------------------------------------------
 *  Running the radio as an access point costs real current, which is why it
 *  is never started implicitly - only from an explicit long-press - and why
 *  both screens shut it down again on the way out. It shares the one radio
 *  with WiFiManager's own station connection: activate() stands that down
 *  first instead of fighting it, and deactivate() hands the radio back
 *  (re-enabling the station connection only if Settings says it should be
 *  on), mirroring how a recording already suspends and restores WiFi in
 *  AppController.
 *
 * ---------------------------------------------------------------------------
 *  SECURITY, STATED PLAINLY
 * ---------------------------------------------------------------------------
 *  WEB_AP_PASSWORD (Config.h) is a fixed string compiled into the firmware,
 *  the same honesty already applied to WiFi credentials in WiFiManager.h: it
 *  is enough to stop the access point from being wide open, not a secret
 *  worth protecting. Anyone who can read the firmware can read it.
 *
 * ---------------------------------------------------------------------------
 *  TWO CORES TOUCH THIS
 * ---------------------------------------------------------------------------
 *  The web task (core 0) writes the kb- and speed-prefixed fields below from
 *  HTTP handlers while the UI task (core 1) reads and writes the same fields
 *  from KeyboardScreen and SpeedScreen. Every public method here takes a
 *  short mutex around its own
 *  struct access, the same pattern SystemState uses for the same reason: a
 *  lock that cannot be taken within the timeout is treated as "try again next
 *  tick" rather than blocked on, since every caller already polls.
 */

#pragma once

#include <WebServer.h>

#include <cstddef>
#include <cstdint>

namespace ts {
namespace web {

enum class WebMode : uint8_t { None = 0, Keyboard, Speed };

class LocalWebServer {
public:
    static LocalWebServer& instance();

    /// Starts the access point and HTTP server in the given mode. Safe to
    /// call again with the same mode (no-op) or a different one (switches
    /// cleanly). WebMode::None is equivalent to deactivate().
    bool activate(WebMode mode);

    /// Stops the HTTP server and the access point, and hands the radio back
    /// to WiFiManager if Settings says the station connection should be on.
    void deactivate();

    bool    isActive() const;
    WebMode mode() const;

    /// Services one round of pending HTTP requests. Called from the web task
    /// every PERIOD_WEB_MS; a no-op whenever isActive() is false.
    void tick();

    // --- Keyboard mode: device state -> web page ----------------------------
    void publishKeyboardState(const char* title, const char* text, size_t maxLength,
                              bool masked);

    // --- Keyboard mode: web page -> device, one-shot flags -------------------
    // Each returns true at most once per edit/press; call once per tick from
    // KeyboardScreen::update() and act immediately on a true result.
    bool takeKeyboardEdit(char* outText, size_t outSize);
    bool takeKeyboardAccept();
    bool takeKeyboardCancel();

    // --- Speed mode: device state -> web page ---------------------------------
    void publishSpeed(float speedMs, float courseDeg, bool courseValid, bool fixValid);

private:
    LocalWebServer();

    void setupKeyboardRoutes();
    void setupSpeedRoutes();

    /// Recursive: activate() calls deactivate() internally for the
    /// WebMode::None case, so the same task needs to re-enter while it
    /// already holds the lock.
    bool lock() const;
    void unlock() const;

    class ScopedLock {
    public:
        explicit ScopedLock(const LocalWebServer* self)
            : self_(self), held_(self->lock()) {}
        ~ScopedLock() {
            if (held_) {
                self_->unlock();
            }
        }
        ScopedLock(const ScopedLock&)            = delete;
        ScopedLock& operator=(const ScopedLock&) = delete;
        bool held() const { return held_; }

    private:
        const LocalWebServer* self_;
        bool held_;
    };

    WebServer server_{80};
    WebMode   mode_ = WebMode::None;

    void* mutex_ = nullptr;   ///< SemaphoreHandle_t, kept opaque here.

    // Keyboard mode state, device -> web. The 65 here is
    // ui::KEYBOARD_BUFFER_SIZE's value duplicated by hand: this module
    // cannot include ui/KeyboardScreen.h without creating a web<->ui include
    // cycle (that header already includes this one). If that constant ever
    // changes, change this to match or text will be silently cut short here.
    char   kbTitle_[24] = {0};
    char   kbText_[65]  = {0};
    size_t kbMaxLength_ = 32;
    bool   kbMasked_    = false;

    // Keyboard mode state, web -> device. Same 65-byte note as kbText_.
    char kbPendingEdit_[65] = {0};
    bool kbEditPending_     = false;
    bool kbAcceptPending_   = false;
    bool kbCancelPending_   = false;

    // Speed mode state, device -> web.
    float speedMs_     = 0.0f;
    float courseDeg_   = 0.0f;
    bool  courseValid_ = false;
    bool  fixValid_    = false;
};

}  // namespace web
}  // namespace ts
