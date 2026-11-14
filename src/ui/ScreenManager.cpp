#include "ui/ScreenManager.h"

#include <Arduino.h>

#include <cstring>

#include "Config.h"
#include "display/DisplayManager.h"
#include "display/Fonts.h"
#include "display/Theme.h"
#include "display/Widgets.h"
#include "ui/StatusBar.h"
#include "utils/Logger.h"
#include "utils/MathUtils.h"

namespace ts {
namespace ui {
namespace {
constexpr const char* kTag = "UI";
}  // namespace

ScreenManager& ScreenManager::instance() {
    static ScreenManager inst;
    return inst;
}

bool ScreenManager::begin() {
    depth_  = 0;
    stack_[0] = ScreenId::None;
    redrawRequested_ = true;
    fpsWindowStartMs_ = millis();
    return true;
}

void ScreenManager::registerScreen(Screen* screen) {
    if (screen == nullptr) {
        return;
    }
    const size_t index = static_cast<size_t>(screen->id());
    if (index >= static_cast<size_t>(ScreenId::Count)) {
        return;
    }
    screens_[index] = screen;
}

Screen* ScreenManager::screenFor(ScreenId id) {
    const size_t index = static_cast<size_t>(id);
    if (index >= static_cast<size_t>(ScreenId::Count)) {
        return nullptr;
    }
    return screens_[index];
}

Screen* ScreenManager::current() {
    if (depth_ == 0) {
        return nullptr;
    }
    return screenFor(stack_[depth_ - 1]);
}

ScreenId ScreenManager::currentId() const {
    return (depth_ == 0) ? ScreenId::None : stack_[depth_ - 1];
}

// -----------------------------------------------------------------------------
// Navigation
// -----------------------------------------------------------------------------

bool ScreenManager::push(ScreenId id, void* arg) {
    Screen* target = screenFor(id);
    if (target == nullptr) {
        TS_LOGE(kTag, "screen %u is not registered", static_cast<unsigned>(id));
        return false;
    }
    if (depth_ >= NAV_STACK_DEPTH) {
        // Refuse rather than overflow. Hitting this means a screen is pushing
        // in a loop, which is a bug worth seeing in the log.
        TS_LOGE(kTag, "navigation stack full, refusing to push %s", screenName(id));
        return false;
    }

    Screen* previous = current();
    if (previous != nullptr) {
        previous->onExit();
        transitionFrom_ = previous->id();
    } else {
        transitionFrom_ = ScreenId::None;
    }

    stack_[depth_++] = id;
    target->onEnter(arg);
    target->markDirty();

    startTransition(true);
    TS_LOGD(kTag, "push %s (depth %u)", screenName(id), depth_);
    return true;
}

bool ScreenManager::replace(ScreenId id, void* arg) {
    Screen* target = screenFor(id);
    if (target == nullptr) {
        return false;
    }
    if (depth_ == 0) {
        return push(id, arg);
    }

    Screen* previous = current();
    if (previous != nullptr) {
        previous->onExit();
        transitionFrom_ = previous->id();
    }

    stack_[depth_ - 1] = id;
    target->onEnter(arg);
    target->markDirty();

    startTransition(true);
    return true;
}

bool ScreenManager::pop() {
    if (depth_ <= 1) {
        return false;   // never pop the Home screen off the bottom
    }

    Screen* leaving = current();
    if (leaving != nullptr) {
        leaving->onExit();
        transitionFrom_ = leaving->id();
    }

    --depth_;
    Screen* revealed = current();
    if (revealed != nullptr) {
        // onEnter runs again so the revealed screen re-reads anything that may
        // have changed while it was buried - a renamed track, a deleted file.
        revealed->onEnter(nullptr);
        revealed->markDirty();
    }

    startTransition(false);
    TS_LOGD(kTag, "pop to %s (depth %u)", screenName(currentId()), depth_);
    return true;
}

void ScreenManager::popToHome() {
    while (depth_ > 1) {
        Screen* leaving = current();
        if (leaving != nullptr) {
            leaving->onExit();
        }
        --depth_;
    }
    Screen* home = current();
    if (home != nullptr) {
        home->onEnter(nullptr);
        home->markDirty();
    }
    transitionFrom_ = ScreenId::None;
    startTransition(false);
}

void ScreenManager::startTransition(bool forward) {
    redrawRequested_ = true;
    if (!animationsEnabled_) {
        transitioning_ = false;
        return;
    }
    transitioning_     = true;
    transitionForward_ = forward;
    transitionStartMs_ = millis();
}

// -----------------------------------------------------------------------------
// Input
// -----------------------------------------------------------------------------

void ScreenManager::handleInput(const input::InputEvent& event) {
    Screen* screen = current();
    if (screen == nullptr) {
        return;
    }

    // The active screen gets first refusal on every event.
    if (screen->handleInput(event)) {
        screen->markDirty();
        redrawRequested_ = true;
        return;
    }

    // Global bindings, applied only to events nobody claimed.
    if (event.button == input::Button::Left) {
        if (event.type == input::EventType::LongPress) {
            popToHome();
            return;
        }
        if (event.type == input::EventType::ShortPress) {
            pop();
            return;
        }
    }
}

// -----------------------------------------------------------------------------
// Rendering
// -----------------------------------------------------------------------------

void ScreenManager::requestRedraw() {
    redrawRequested_ = true;
}

void ScreenManager::drawScreen(Screen* screen, LGFX_Sprite& canvas) {
    display::widgets::clearBackground(canvas);
    screen->draw(canvas);
    if (screen->wantsStatusBar()) {
        StatusBar::draw(canvas);
    }
}

void ScreenManager::drawToast(LGFX_Sprite& canvas) {
    if (!toast_.active) {
        return;
    }
    if (millis() >= toast_.expiresAtMs) {
        toast_.active = false;
        redrawRequested_ = true;
        return;
    }

    const display::Palette& p = display::theme();
    const int16_t h = display::fonts::TINY_H + 8;
    const int16_t y = display::layout::SCREEN_H - h - 3;

    canvas.fillRoundRect(3, y, display::layout::SCREEN_W - 6, h, 3, p.surface);
    canvas.drawRoundRect(3, y, display::layout::SCREEN_W - 6, h, 3, toast_.color);

    char buf[20];
    display::widgets::fitText(buf, sizeof(buf), toast_.text,
                              display::widgets::tinyCharsFor(
                                  display::layout::SCREEN_W - 12));
    canvas.setFont(display::fonts::tiny());
    canvas.setTextColor(toast_.color);
    canvas.setTextDatum(lgfx::textdatum_t::middle_center);
    canvas.drawString(buf, display::layout::SCREEN_W / 2, y + h / 2);
}

bool ScreenManager::tick() {
    auto& display = display::DisplayManager::instance();
    if (!display.isReady()) {
        return false;
    }

    Screen* screen = current();
    if (screen == nullptr) {
        return false;
    }

    const uint32_t now = millis();

    // tick() itself runs at the caller's fast, fixed rate (input latency and
    // transition/toast smoothness need that - see AppController::uiTask()).
    // update() is the part a screen asked to see less often via
    // tickIntervalMs(), e.g. HomeScreen's quick-value cards only change with
    // 1-2 Hz sensors, so recomputing them at ~30 Hz would just burn cycles.
    // A screen switch always updates immediately, matching what onEnter()
    // already assumes (it marks the screen dirty expecting fresh data).
    const bool screenChanged = screen != lastUpdatedScreen_;
    if (screenChanged || now >= nextUpdateMs_) {
        const float dt = (!screenChanged && lastUpdateMs_ != 0)
                             ? static_cast<float>(now - lastUpdateMs_) / 1000.0f
                             : 0.0f;
        screen->update(now, dt);
        lastUpdateMs_ = now;
        lastUpdatedScreen_ = screen;
        const uint32_t interval = screen->tickIntervalMs();
        nextUpdateMs_ = now + (interval > config::UI_TICK_MS ? interval : config::UI_TICK_MS);
    }

    // Expiring toast forces one more frame so it actually disappears.
    if (toast_.active && now >= toast_.expiresAtMs) {
        toast_.active = false;
        redrawRequested_ = true;
    }

    const bool needFrame = redrawRequested_ || screen->isDirty() || transitioning_ ||
                           toast_.active || StatusBar::isDirty();
    if (!needFrame) {
        return false;
    }

    const uint32_t frameStart = micros();
    LGFX_Sprite& canvas = display.canvas();

    // The incoming screen is always drawn normally into the canvas; the slide
    // is produced by pushing that canvas to the panel at an offset. That way
    // the animation costs one extra fill per frame rather than a second full
    // render of the outgoing screen.
    drawScreen(screen, canvas);
    drawToast(canvas);

    if (transitioning_) {
        const uint32_t elapsed = now - transitionStartMs_;
        if (elapsed >= config::UI_ANIMATION_MS) {
            transitioning_ = false;
            display.present();
        } else {
            const float progress =
                static_cast<float>(elapsed) / static_cast<float>(config::UI_ANIMATION_MS);
            // Ease-out: the motion decelerates into place, which reads as
            // deliberate rather than mechanical.
            const float eased = 1.0f - (1.0f - progress) * (1.0f - progress);
            const int16_t offset = static_cast<int16_t>(
                (transitionForward_ ? 1.0f : -1.0f) * (1.0f - eased) *
                static_cast<float>(display::layout::SCREEN_W));
            display.presentShifted(offset);
        }
    } else {
        display.present();
    }

    lastFrameMicros_ = micros() - frameStart;
    ++framesRendered_;
    ++fpsWindowFrames_;
    screen->clearDirty();
    StatusBar::clearDirty();
    redrawRequested_ = false;

    // Rolling one-second FPS window.
    if (now - fpsWindowStartMs_ >= 1000U) {
        fps_ = static_cast<float>(fpsWindowFrames_) * 1000.0f /
               static_cast<float>(now - fpsWindowStartMs_);
        fpsWindowFrames_  = 0;
        fpsWindowStartMs_ = now;
    }
    return true;
}

void ScreenManager::showToast(const char* text, uint16_t color, uint32_t durationMs) {
    if (text == nullptr) {
        return;
    }
    std::strncpy(toast_.text, text, sizeof(toast_.text) - 1);
    toast_.text[sizeof(toast_.text) - 1] = '\0';
    toast_.color       = color;
    toast_.expiresAtMs = millis() + durationMs;
    toast_.active      = true;
    redrawRequested_   = true;
}

}  // namespace ui
}  // namespace ts
