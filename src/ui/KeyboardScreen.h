/**
 * @file KeyboardScreen.h
 * @brief Reusable on-screen keyboard driven by the five physical buttons.
 *
 * Used for WiFi passwords, track names, experiment names and notes. One
 * implementation, so the interaction is identical everywhere.
 *
 * ---------------------------------------------------------------------------
 *  LAYOUT - 6 columns by 6 rows, 36 keys per page
 * ---------------------------------------------------------------------------
 *      y 14..34   the text being edited, with a cursor
 *      y 36..46   page name and character count
 *      y 48..143  the 6x6 grid, cells 13 x 16 pixels
 *      y 145..159 a one-line hint
 *
 *  Four pages: lower case, upper case, digits and symbols. The last row of
 *  every page carries the same five controls in the same places - space, page,
 *  backspace, accept, cancel - so muscle memory survives a page change.
 *
 * ---------------------------------------------------------------------------
 *  CONTROLS
 * ---------------------------------------------------------------------------
 *      UP/DOWN/LEFT/RIGHT   move the cursor, wrapping at every edge
 *      OK                   type the selected key
 *      OK long              accept, wherever the cursor is
 *      RIGHT long           toggle the phone keyboard: the device becomes a
 *                           WiFi hotspot serving a page with a normal text
 *                           field, typed there mirrors here and vice versa.
 *                           See web/LocalWebServer.h. Not UP/DOWN: those two
 *                           auto-repeat while held instead of reaching a
 *                           long-press (ButtonManager::repeatsWhenHeld), so
 *                           they cannot host this gesture at all.
 *      (BLE)                A connected phone app mirrors this same text
 *                           field with no gesture needed to turn it on -
 *                           see ble/BleInputServer.h, always advertising
 *                           from boot rather than toggled by a button.
 *
 *  Note that this screen consumes LEFT itself, so the usual "LEFT goes back"
 *  does not fire; leaving is done with the accept or cancel keys, or a long
 *  OK. Otherwise moving the cursor left from the first column would drop the
 *  user out of the keyboard and lose what they had typed.
 */

#pragma once

#include <cstddef>
#include <cstdint>

#include "ui/Screen.h"

namespace ts {
namespace ui {

/// Longest text the keyboard will produce, including the terminator.
constexpr size_t KEYBOARD_BUFFER_SIZE = 65;

/**
 * @brief Called when the user finishes.
 * @param context  The pointer supplied in KeyboardRequest.
 * @param text     The edited string; valid only for the duration of the call.
 * @param accepted false if the user cancelled, in which case @p text is the
 *                 unchanged initial value and should be ignored.
 */
using KeyboardCallback = void (*)(void* context, const char* text, bool accepted);

struct KeyboardRequest {
    const char*      title     = "Testo";
    const char*      initial   = "";
    size_t           maxLength = 32;
    /// Mask the characters as they are typed. Used for WiFi passwords.
    bool             password  = false;
    KeyboardCallback callback  = nullptr;
    void*            context   = nullptr;
};

class KeyboardScreen : public Screen {
public:
    /// Configure the next invocation. Call immediately before pushing.
    static void configure(const KeyboardRequest& request);

    ScreenId    id() const override { return ScreenId::Keyboard; }
    const char* title() const override;

    void onEnter(void* arg) override;
    void onExit() override;
    bool handleInput(const input::InputEvent& event) override;
    void update(uint32_t nowMs, float dtSeconds) override;
    void draw(LGFX_Sprite& g) override;

    bool wantsTitleBar() const override { return false; }
    uint32_t tickIntervalMs() const override;

    /// Sentinel values stored in the key tables for the control keys. Public
    /// because the key-label helper in the implementation needs them.
    static constexpr char KEY_PAGE      = '\x01';
    static constexpr char KEY_BACKSPACE = '\x02';
    static constexpr char KEY_ACCEPT    = '\x03';
    static constexpr char KEY_CANCEL    = '\x04';

private:
    enum class Page : uint8_t { Lower = 0, Upper, Digits, Symbols, Count };

    static constexpr uint8_t COLS = 6;
    static constexpr uint8_t ROWS = 6;

    char keyAt(uint8_t row, uint8_t col) const;
    void pressSelected();
    void insert(char c);
    void backspace();
    void finish(bool accepted);
    void nextPage();
    void toggleWebKeyboard();

    char   buffer_[KEYBOARD_BUFFER_SIZE] = {0};
    size_t length_ = 0;

    uint8_t cursorRow_ = 0;
    uint8_t cursorCol_ = 0;
    Page    page_      = Page::Lower;

    KeyboardRequest request_{};
    bool            finished_ = false;
};

}  // namespace ui
}  // namespace ts
