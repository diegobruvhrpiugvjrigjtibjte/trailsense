/**
 * @file ScreenManager.h
 * @brief Screen registry, navigation stack, transitions and toasts.
 *
 * ---------------------------------------------------------------------------
 *  NAVIGATION MODEL
 * ---------------------------------------------------------------------------
 *  A stack, not a graph. push() goes deeper, pop() comes back, and the Home
 *  screen is always at the bottom. That keeps "where does BACK take me?"
 *  answerable from the code and, more usefully, from the user's memory.
 *
 *  Global bindings applied only when the active screen does not consume the
 *  event itself:
 *      LEFT  short  -> pop one level
 *      LEFT  long   -> straight back to Home
 *
 * ---------------------------------------------------------------------------
 *  TRANSITIONS
 * ---------------------------------------------------------------------------
 *  A short horizontal slide, 160 ms. It costs two full-canvas draws per frame
 *  for the duration, which on an 80x160 panel is affordable, and it makes the
 *  direction of travel through the menu obvious. Animations are skipped
 *  entirely while a recording is running, where responsiveness matters more.
 */

#pragma once

#include <cstddef>
#include <cstdint>

#include "display/LGFX_Config.h"
#include "input/InputEvent.h"
#include "ui/Screen.h"

namespace ts {
namespace ui {

/// Maximum depth of the navigation stack. Four is more than any path needs:
/// Home -> list -> detail -> keyboard.
constexpr uint8_t NAV_STACK_DEPTH = 6;

/// A transient message shown over the current screen.
struct Toast {
    char     text[28] = {0};
    uint16_t color    = 0;
    uint32_t expiresAtMs = 0;
    bool     active   = false;
};

class ScreenManager {
public:
    static ScreenManager& instance();

    bool begin();

    /// Register a screen instance. Ownership stays with the caller, which is
    /// always a static object in AppController, so nothing is ever freed.
    void registerScreen(Screen* screen);

    // --- Navigation ---------------------------------------------------------

    bool push(ScreenId id, void* arg = nullptr);
    /// Replace the top of the stack without growing it.
    bool replace(ScreenId id, void* arg = nullptr);
    bool pop();
    void popToHome();

    Screen*  current();
    ScreenId currentId() const;
    uint8_t  depth() const { return depth_; }

    // --- Frame loop ---------------------------------------------------------

    /// Feed one input event. Applies global bindings if unconsumed.
    void handleInput(const input::InputEvent& event);

    /**
     * @brief Advance and render if needed.
     * @return true if a frame was actually pushed to the panel.
     */
    bool tick();

    /// Force a repaint on the next tick.
    void requestRedraw();

    // --- Toasts -------------------------------------------------------------

    void showToast(const char* text, uint16_t color, uint32_t durationMs = 2000);
    bool toastActive() const { return toast_.active; }

    // --- Diagnostics --------------------------------------------------------

    float    fps() const { return fps_; }
    uint32_t framesRendered() const { return framesRendered_; }
    uint32_t lastFrameMicros() const { return lastFrameMicros_; }

    /// Suppress transition animations, e.g. while recording.
    void setAnimationsEnabled(bool enabled) { animationsEnabled_ = enabled; }

private:
    ScreenManager() = default;

    Screen* screenFor(ScreenId id);
    void    startTransition(bool forward);
    void    drawScreen(Screen* screen, LGFX_Sprite& canvas);
    void    drawToast(LGFX_Sprite& canvas);

    Screen*  screens_[static_cast<size_t>(ScreenId::Count)] = {nullptr};
    ScreenId stack_[NAV_STACK_DEPTH] = {ScreenId::None};
    uint8_t  depth_ = 0;

    bool     redrawRequested_ = true;

    // Screen::update() is throttled to each screen's own tickIntervalMs()
    // rather than to how often tick() itself gets called - see tick() for
    // why those two rates are no longer the same thing.
    Screen*  lastUpdatedScreen_ = nullptr;
    uint32_t lastUpdateMs_      = 0;
    uint32_t nextUpdateMs_      = 0;

    // Transition state
    bool     transitioning_   = false;
    bool     transitionForward_ = true;
    uint32_t transitionStartMs_ = 0;
    ScreenId transitionFrom_    = ScreenId::None;
    bool     animationsEnabled_ = true;

    Toast toast_{};

    // Frame statistics
    uint32_t framesRendered_  = 0;
    uint32_t lastFrameMicros_ = 0;
    uint32_t fpsWindowStartMs_ = 0;
    uint32_t fpsWindowFrames_  = 0;
    float    fps_ = 0.0f;
};

}  // namespace ui
}  // namespace ts
