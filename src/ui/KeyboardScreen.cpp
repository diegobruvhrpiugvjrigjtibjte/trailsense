#include "ui/KeyboardScreen.h"

#include <Arduino.h>

#include <cstdio>
#include <cstring>

#include "Config.h"
#include "ble/BleInputServer.h"
#include "display/Fonts.h"
#include "display/Theme.h"
#include "display/Widgets.h"
#include "ui/ScreenManager.h"
#include "web/LocalWebServer.h"

namespace ts {
namespace ui {
namespace {

using display::layout::SCREEN_H;
using display::layout::SCREEN_W;

constexpr int16_t TEXT_Y   = 14;
constexpr int16_t TEXT_H   = 21;
constexpr int16_t INFO_Y   = 37;
constexpr int16_t GRID_Y   = 48;
constexpr int16_t CELL_W   = 13;
constexpr int16_t CELL_H   = 16;
constexpr int16_t GRID_X   = 1;
constexpr int16_t HINT_Y   = 147;

/// The pending request, set by configure() and consumed by onEnter().
/// A single static slot is enough: only one keyboard can be on screen.
KeyboardRequest g_pendingRequest;
bool            g_hasPendingRequest = false;

/// 36 characters per page, laid out 6 wide by 6 tall.
/// The last row is identical on every page so the controls never move.
const char kPageLower[37] =
    "abcdef"
    "ghijkl"
    "mnopqr"
    "stuvwx"
    "yz0123"
    " \x01\x02\x03\x04.";

const char kPageUpper[37] =
    "ABCDEF"
    "GHIJKL"
    "MNOPQR"
    "STUVWX"
    "YZ4567"
    " \x01\x02\x03\x04-";

const char kPageDigits[37] =
    "123456"
    "7890.,"
    "-+*/=%"
    "()[]<>"
    ":;!?#@"
    " \x01\x02\x03\x04_";

const char kPageSymbols[37] =
    "!\"#$%&"
    "'()*+,"
    "-./:;<"
    "=>?@[]"
    "^_`{|}"
    " \x01\x02\x03\x04~";

const char* pageTable(uint8_t page) {
    switch (page) {
        case 1:  return kPageUpper;
        case 2:  return kPageDigits;
        case 3:  return kPageSymbols;
        case 0:
        default: return kPageLower;
    }
}

const char* pageName(uint8_t page) {
    switch (page) {
        case 1:  return "ABC";
        case 2:  return "123";
        case 3:  return "#+=";
        case 0:
        default: return "abc";
    }
}

/// Two-character label for a control key, or the character itself.
void keyLabel(char key, char* out, size_t outSize) {
    switch (key) {
        case KeyboardScreen::KEY_PAGE:      std::snprintf(out, outSize, "AB"); break;
        case KeyboardScreen::KEY_BACKSPACE: std::snprintf(out, outSize, "<X"); break;
        case KeyboardScreen::KEY_ACCEPT:    std::snprintf(out, outSize, "OK"); break;
        case KeyboardScreen::KEY_CANCEL:    std::snprintf(out, outSize, "ES"); break;
        case ' ':                           std::snprintf(out, outSize, "__"); break;
        default:                            std::snprintf(out, outSize, "%c", key); break;
    }
}

}  // namespace

void KeyboardScreen::configure(const KeyboardRequest& request) {
    g_pendingRequest    = request;
    g_hasPendingRequest = true;
}

const char* KeyboardScreen::title() const {
    return request_.title;
}

uint32_t KeyboardScreen::tickIntervalMs() const {
    // The keyboard only changes on input, so the idle rate is plenty. The
    // cursor block does not blink, deliberately: a blinking cursor would force
    // a repaint twice a second for no information.
    return config::UI_IDLE_TICK_MS;
}

void KeyboardScreen::onEnter(void* arg) {
    (void)arg;

    if (g_hasPendingRequest) {
        request_            = g_pendingRequest;
        g_hasPendingRequest = false;
    }

    // Bound the caller's maxLength to what the buffer can hold; a caller
    // asking for 200 characters gets 64 rather than a buffer overrun.
    if (request_.maxLength == 0 || request_.maxLength > KEYBOARD_BUFFER_SIZE - 1) {
        request_.maxLength = KEYBOARD_BUFFER_SIZE - 1;
    }

    std::memset(buffer_, 0, sizeof(buffer_));
    length_ = 0;
    if (request_.initial != nullptr) {
        while (length_ < request_.maxLength && request_.initial[length_] != '\0') {
            buffer_[length_] = request_.initial[length_];
            ++length_;
        }
        buffer_[length_] = '\0';
    }

    cursorRow_ = 0;
    cursorCol_ = 0;
    page_      = Page::Lower;
    finished_  = false;
    markDirty();
}

void KeyboardScreen::onExit() {
    // Only tear down a hotspot this screen actually owns: harmless either
    // way, but this stays correct even if that assumption ever changes.
    if (web::LocalWebServer::instance().mode() == web::WebMode::Keyboard) {
        web::LocalWebServer::instance().deactivate();
    }
}

char KeyboardScreen::keyAt(uint8_t row, uint8_t col) const {
    if (row >= ROWS || col >= COLS) {
        return '\0';
    }
    return pageTable(static_cast<uint8_t>(page_))[row * COLS + col];
}

// -----------------------------------------------------------------------------
// Input
// -----------------------------------------------------------------------------

bool KeyboardScreen::handleInput(const input::InputEvent& event) {
    if (!input::isActionable(event.type)) {
        // Consume Press and Release too: this screen owns every button while
        // it is on top, so nothing leaks to the global back handler.
        return true;
    }

    switch (event.button) {
        case input::Button::Up:
            cursorRow_ = static_cast<uint8_t>((cursorRow_ + ROWS - 1) % ROWS);
            break;
        case input::Button::Down:
            cursorRow_ = static_cast<uint8_t>((cursorRow_ + 1) % ROWS);
            break;
        case input::Button::Left:
            cursorCol_ = static_cast<uint8_t>((cursorCol_ + COLS - 1) % COLS);
            break;
        case input::Button::Right:
            // RIGHT, not UP/DOWN: those two auto-repeat while held (see
            // ButtonManager::repeatsWhenHeld) and never reach the long-press
            // threshold at all, so they cannot host a long-press gesture.
            if (event.type == input::EventType::LongPress) {
                toggleWebKeyboard();
            } else {
                cursorCol_ = static_cast<uint8_t>((cursorCol_ + 1) % COLS);
            }
            break;
        case input::Button::Ok:
            if (event.type == input::EventType::LongPress) {
                finish(true);   // accept from anywhere
            } else {
                pressSelected();
            }
            break;
        default:
            break;
    }

    markDirty();
    return true;
}

void KeyboardScreen::pressSelected() {
    const char key = keyAt(cursorRow_, cursorCol_);
    switch (key) {
        case KEY_PAGE:      nextPage();     break;
        case KEY_BACKSPACE: backspace();    break;
        case KEY_ACCEPT:    finish(true);   break;
        case KEY_CANCEL:    finish(false);  break;
        case '\0':                          break;
        default:            insert(key);    break;
    }
}

void KeyboardScreen::nextPage() {
    page_ = static_cast<Page>((static_cast<uint8_t>(page_) + 1) %
                              static_cast<uint8_t>(Page::Count));
}

void KeyboardScreen::toggleWebKeyboard() {
    auto& webServer = web::LocalWebServer::instance();
    if (webServer.mode() == web::WebMode::Keyboard) {
        webServer.deactivate();
        ScreenManager::instance().showToast("Tastiera web disattivata",
                                            display::theme().info, 1500);
    } else if (webServer.activate(web::WebMode::Keyboard)) {
        webServer.publishKeyboardState(request_.title, buffer_, request_.maxLength,
                                       request_.password);
        char msg[48];
        std::snprintf(msg, sizeof(msg), "%s / %s", config::WEB_AP_SSID,
                      config::WEB_AP_URL);
        ScreenManager::instance().showToast(msg, display::theme().accent, 3500);
    } else {
        ScreenManager::instance().showToast("Hotspot non avviato",
                                            display::theme().danger, 2000);
    }
    markDirty();
}

// -----------------------------------------------------------------------------
// Update
// -----------------------------------------------------------------------------

void KeyboardScreen::update(uint32_t nowMs, float dtSeconds) {
    (void)nowMs;
    (void)dtSeconds;

    // Two independent remote-input sources, polled every tick regardless of
    // which (if either) is actually in use: web is opt-in per RIGHT-long,
    // BLE is always on (see ble/BleInputServer.h - this build has no
    // physical buttons to press to turn it on). Both are read unconditionally
    // rather than short-circuited, so a pending flag on the one not "in use"
    // this tick still gets consumed instead of going stale.
    auto& webServer = web::LocalWebServer::instance();
    auto& bleServer = ble::BleInputServer::instance();
    const bool webActive = (webServer.mode() == web::WebMode::Keyboard);

    char webEdited[KEYBOARD_BUFFER_SIZE];
    char bleEdited[KEYBOARD_BUFFER_SIZE];
    const bool haveWebEdit = webActive && webServer.takeKeyboardEdit(webEdited, sizeof(webEdited));
    const bool haveBleEdit = bleServer.takeTextEdit(bleEdited, sizeof(bleEdited));

    if (haveWebEdit || haveBleEdit) {
        // Both landing the same tick is rare; BLE wins arbitrarily, not
        // because it matters, just because the pick must be consistent.
        const char* edited = haveBleEdit ? bleEdited : webEdited;
        std::strncpy(buffer_, edited, sizeof(buffer_) - 1);
        buffer_[sizeof(buffer_) - 1] = '\0';
        length_ = std::strlen(buffer_);
        if (length_ > request_.maxLength) {
            length_          = request_.maxLength;
            buffer_[length_] = '\0';
        }
        markDirty();
    }

    const bool webAccept = webActive && webServer.takeKeyboardAccept();
    const bool bleAccept = bleServer.takeAccept();
    if (webAccept || bleAccept) {
        finish(true);
        return;   // this screen is on its way out; nothing left to publish
    }

    const bool webCancel = webActive && webServer.takeKeyboardCancel();
    const bool bleCancel = bleServer.takeCancel();
    if (webCancel || bleCancel) {
        finish(false);
        return;
    }

    if (webActive) {
        webServer.publishKeyboardState(request_.title, buffer_, request_.maxLength,
                                       request_.password);
    }
    bleServer.publishText(buffer_);
}

void KeyboardScreen::insert(char c) {
    if (length_ >= request_.maxLength) {
        ScreenManager::instance().showToast("Lunghezza massima",
                                            display::theme().warning, 1200);
        return;
    }
    buffer_[length_++] = c;
    buffer_[length_]   = '\0';
}

void KeyboardScreen::backspace() {
    if (length_ == 0) {
        return;
    }
    --length_;
    buffer_[length_] = '\0';
}

void KeyboardScreen::finish(bool accepted) {
    if (finished_) {
        return;   // a long OK can arrive right after the accept key
    }
    finished_ = true;

    // Copy the callback out before popping: the screen may be re-entered by
    // the handler, which would overwrite request_ underneath us.
    KeyboardCallback callback = request_.callback;
    void*            context  = request_.context;

    ScreenManager::instance().pop();

    if (callback != nullptr) {
        callback(context, accepted ? buffer_ : (request_.initial ? request_.initial : ""),
                 accepted);
    }
}

// -----------------------------------------------------------------------------
// Drawing
// -----------------------------------------------------------------------------

void KeyboardScreen::draw(LGFX_Sprite& g) {
    const display::Palette& p = display::theme();

    // --- Title ---------------------------------------------------------------
    g.setFont(display::fonts::tiny());
    g.setTextDatum(lgfx::textdatum_t::top_center);
    g.setTextColor(p.accent);
    char titleBuf[16];
    display::widgets::fitText(titleBuf, sizeof(titleBuf), request_.title, 13);
    g.drawString(titleBuf, SCREEN_W / 2, display::layout::STATUS_H + 1);

    // --- Text being edited ---------------------------------------------------
    g.fillRoundRect(1, TEXT_Y, SCREEN_W - 2, TEXT_H, 2, p.surface);
    g.drawRoundRect(1, TEXT_Y, SCREEN_W - 2, TEXT_H, 2, p.border);

    // Show the tail of the string: what the user just typed is what they want
    // to see. 12 characters fit at 6 px each inside the 76 px field.
    constexpr size_t kVisible = 12;
    char shown[kVisible + 1];
    const size_t start = (length_ > kVisible) ? (length_ - kVisible) : 0;
    size_t out = 0;
    for (size_t i = start; i < length_ && out < kVisible; ++i, ++out) {
        shown[out] = request_.password ? '*' : buffer_[i];
    }
    shown[out] = '\0';

    g.setTextDatum(lgfx::textdatum_t::middle_left);
    g.setTextColor(p.textPrimary);
    g.drawString(shown, 4, TEXT_Y + TEXT_H / 2);

    // Solid cursor block after the last character.
    const int16_t cursorX = static_cast<int16_t>(4 + out * display::fonts::TINY_W);
    if (cursorX < SCREEN_W - 4) {
        g.fillRect(cursorX, TEXT_Y + 5, 5, 10, p.accent);
    }
    if (start > 0) {
        // Marker showing that text scrolled off to the left.
        g.drawString("<", 1, TEXT_Y + TEXT_H / 2);
    }

    // --- Page and length -----------------------------------------------------
    char info[20];
    std::snprintf(info, sizeof(info), "%s  %u/%u", pageName(static_cast<uint8_t>(page_)),
                  static_cast<unsigned>(length_),
                  static_cast<unsigned>(request_.maxLength));
    g.setTextDatum(lgfx::textdatum_t::top_center);
    g.setTextColor(p.textSecondary);
    g.drawString(info, SCREEN_W / 2, INFO_Y);

    // --- Key grid ------------------------------------------------------------
    char label[4];
    for (uint8_t row = 0; row < ROWS; ++row) {
        for (uint8_t col = 0; col < COLS; ++col) {
            const int16_t x = static_cast<int16_t>(GRID_X + col * CELL_W);
            const int16_t y = static_cast<int16_t>(GRID_Y + row * CELL_H);
            const char key = keyAt(row, col);
            const bool selected = (row == cursorRow_ && col == cursorCol_);

            // Control keys get the accent colour so they read as different
            // from the characters they sit beside.
            const bool isControl = (key == KEY_PAGE || key == KEY_BACKSPACE ||
                                    key == KEY_ACCEPT || key == KEY_CANCEL);
            uint16_t fg = isControl ? p.accent : p.textPrimary;
            if (key == KEY_ACCEPT) {
                fg = p.success;
            } else if (key == KEY_CANCEL) {
                fg = p.danger;
            }

            if (selected) {
                g.fillRoundRect(x, y, CELL_W - 1, CELL_H - 1, 2, p.accent);
                fg = p.background;
            } else {
                g.drawRoundRect(x, y, CELL_W - 1, CELL_H - 1, 2, p.surfaceAlt);
            }

            keyLabel(key, label, sizeof(label));
            g.setTextDatum(lgfx::textdatum_t::middle_center);
            g.setTextColor(fg);
            g.drawString(label, x + (CELL_W - 1) / 2, y + (CELL_H - 1) / 2);
        }
    }

    // --- Hint ----------------------------------------------------------------
    g.setTextDatum(lgfx::textdatum_t::top_center);
    g.setTextColor(p.textDisabled);
    g.drawString("OK lungo = conferma", SCREEN_W / 2, HINT_Y);
}

}  // namespace ui
}  // namespace ts
